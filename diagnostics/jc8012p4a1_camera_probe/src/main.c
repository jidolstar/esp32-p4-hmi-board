/*
 * SPDX-FileCopyrightText: 2026 HMI starter contributors
 * SPDX-License-Identifier: MIT
 */

#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <unistd.h>

#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "esp_video_ioctl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linux/videodev2.h"
#include "panel_probe.h"

static const char *TAG = "camera_probe";

enum {
    CAMERA_SCCB_PORT = 0,
    CAMERA_SCCB_SDA = 7,
    CAMERA_SCCB_SCL = 8,
    CAMERA_SCCB_FREQUENCY_HZ = 100000,
    CAMERA_WIDTH = 1288,
    CAMERA_HEIGHT = 728,
    CAMERA_BUFFER_COUNT = 2,
    CAMERA_FRAME_TARGET = 30,
    CAMERA_FRAME_TIMEOUT_SECONDS = 2,
    CAMERA_TOUCH_TIMEOUT_SECONDS = 15,
};

typedef struct {
    void *address;
    size_t length;
} mapped_buffer_t;

static void fourcc_to_text(uint32_t fourcc, char text[5])
{
    text[0] = (char)(fourcc & 0xffU);
    text[1] = (char)((fourcc >> 8U) & 0xffU);
    text[2] = (char)((fourcc >> 16U) & 0xffU);
    text[3] = (char)((fourcc >> 24U) & 0xffU);
    text[4] = '\0';
}

// 제조사 OV02C10 감지 코드는 상·하위 ID 레지스터를 각각 읽는다. 진단에서도
// 주소 응답과 센서 ID를 구분하고, 버스는 이후 esp_video가 같은 핸들을 빌려 쓴다.
// https://github.com/profi-max/JC8012P4A1_BSP_ESP32P4/tree/864d486942f45dc5c4858dcdb4acd5d36cdb49b1/Demos_and_Docs/1-Demo/idf-examples/common_components/esp_cam_sensor/sensors
static bool identify_sensor(i2c_master_bus_handle_t bus, uint16_t address,
                            uint16_t id_register, uint16_t expected)
{
    if (i2c_master_probe(bus, address, 50) != ESP_OK) return false;
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = CAMERA_SCCB_FREQUENCY_HZ,
    };
    i2c_master_dev_handle_t device = NULL;
    if (i2c_master_bus_add_device(bus, &config, &device) != ESP_OK) return false;
    uint16_t id = 0;
    esp_err_t result = ESP_OK;
    for (unsigned int index = 0; index < 2 && result == ESP_OK; ++index) {
        const uint16_t reg = id_register + index;
        const uint8_t command[] = {reg >> 8U, reg & 0xffU};
        uint8_t value = 0;
        result = i2c_master_transmit_receive(device, command, sizeof(command), &value, 1, 50);
        id = (id << 8U) | value;
    }
    i2c_master_bus_rm_device(device);
    ESP_LOGI(TAG, "sccb=0x%02x id=0x%04x expected=0x%04x status=%s",
             address, id, expected, esp_err_to_name(result));
    return result == ESP_OK && id == expected;
}

static esp_err_t initialize_camera(i2c_master_bus_handle_t bus)
{
    const esp_video_init_csi_config_t csi_config = {
        .sccb_config = {
            .init_sccb = false,
            .i2c_handle = bus,
            .freq = CAMERA_SCCB_FREQUENCY_HZ,
        },
        .reset_pin = -1,
        .pwdn_pin = -1,
        .dont_init_ldo = true,
    };
    const esp_video_init_config_t video_config = {
        .csi = &csi_config,
    };

    ESP_LOGI(TAG, "init sensor=OV02C10 sda=%d scl=%d freq=%d",
             CAMERA_SCCB_SDA, CAMERA_SCCB_SCL, CAMERA_SCCB_FREQUENCY_HZ);
    return esp_video_init(&video_config);
}

static esp_err_t capture_frames_and_check_touch(void)
{
    esp_err_t ret = ESP_FAIL;
    mapped_buffer_t buffers[CAMERA_BUFFER_COUNT] = {0};
    int fd = open(ESP_VIDEO_MIPI_CSI_DEVICE_NAME, O_RDONLY);
    ESP_RETURN_ON_FALSE(fd >= 0, ESP_FAIL, TAG, "open %s failed",
                        ESP_VIDEO_MIPI_CSI_DEVICE_NAME);

    struct v4l2_capability capability = {0};
    ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_QUERYCAP, &capability) == 0, ESP_FAIL,
                      cleanup, TAG, "VIDIOC_QUERYCAP failed");
    ESP_LOGI(TAG, "driver=%s card=%s bus=%s version=%" PRIu32,
             capability.driver, capability.card, capability.bus_info,
             capability.version);

    struct v4l2_format format = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .fmt.pix = {
            .width = CAMERA_WIDTH,
            .height = CAMERA_HEIGHT,
            .pixelformat = V4L2_PIX_FMT_RGB565,
        },
    };
    ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_S_FMT, &format) == 0, ESP_FAIL,
                      cleanup, TAG, "VIDIOC_S_FMT RGB565 1288x728 failed");

    char fourcc[5];
    fourcc_to_text(format.fmt.pix.pixelformat, fourcc);
    // esp_video 2.1.0의 CSI는 packed RGB565 행을 쓰며 bytesperline을 0으로 반환할 수 있다.
    const uint32_t stride = format.fmt.pix.bytesperline != 0
                          ? format.fmt.pix.bytesperline : format.fmt.pix.width * 2;
    ESP_LOGI(TAG, "format width=%" PRIu32 " height=%" PRIu32
                  " fourcc=%s stride=%" PRIu32 " sizeimage=%" PRIu32,
             format.fmt.pix.width, format.fmt.pix.height, fourcc,
             stride,
             format.fmt.pix.sizeimage);
    ESP_GOTO_ON_FALSE(format.fmt.pix.pixelformat == V4L2_PIX_FMT_RGB565 &&
                     format.fmt.pix.width == CAMERA_WIDTH && format.fmt.pix.height == CAMERA_HEIGHT &&
                     stride >= 2 * format.fmt.pix.width,
                     ESP_ERR_INVALID_RESPONSE, cleanup, TAG, "unexpected RGB565 format");

    // 센서 프레임을 기다리는 시간은 esp_video의 DQBUF에서 제한한다.
    // https://components.espressif.com/components/espressif/esp_video/versions/2.1.0
    struct timeval timeout = {.tv_sec = CAMERA_FRAME_TIMEOUT_SECONDS};
    ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_S_DQBUF_TIMEOUT, &timeout) == 0, ESP_FAIL,
                     cleanup, TAG, "set frame timeout failed");

    struct v4l2_requestbuffers request = {
        .count = CAMERA_BUFFER_COUNT,
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
        .memory = V4L2_MEMORY_MMAP,
    };
    ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_REQBUFS, &request) == 0, ESP_FAIL,
                      cleanup, TAG, "VIDIOC_REQBUFS failed");
    ESP_GOTO_ON_FALSE(request.count == CAMERA_BUFFER_COUNT, ESP_FAIL, cleanup,
                      TAG, "driver returned buffers=%" PRIu32 " expected=%d",
                      request.count, CAMERA_BUFFER_COUNT);

    for (uint32_t index = 0; index < CAMERA_BUFFER_COUNT; ++index) {
        struct v4l2_buffer buffer = {
            .index = index,
            .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
            .memory = V4L2_MEMORY_MMAP,
        };
        ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_QUERYBUF, &buffer) == 0, ESP_FAIL,
                          cleanup, TAG, "VIDIOC_QUERYBUF index=%" PRIu32 " failed", index);
        buffers[index].length = buffer.length;
        buffers[index].address = mmap(NULL, buffer.length, PROT_READ | PROT_WRITE,
                                      MAP_SHARED, fd, buffer.m.offset);
        ESP_GOTO_ON_FALSE(buffers[index].address != MAP_FAILED, ESP_FAIL,
                          cleanup, TAG, "mmap index=%" PRIu32 " failed", index);
        ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_QBUF, &buffer) == 0, ESP_FAIL,
                          cleanup, TAG, "initial QBUF index=%" PRIu32 " failed", index);
        ESP_LOGI(TAG, "buffer index=%" PRIu32 " length=%zu queued=1",
                 index, buffers[index].length);
    }

    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_STREAMON, &type) == 0, ESP_FAIL,
                      cleanup, TAG, "VIDIOC_STREAMON failed");

    uint32_t captured = 0U;
    uint32_t returned = 0U;
    bool touch_seen = false;
    const int64_t deadline = esp_timer_get_time() + (int64_t)CAMERA_TOUCH_TIMEOUT_SECONDS * 1000000;
    ESP_LOGI(TAG, "tap LCD while marker blinks (%d seconds)", CAMERA_TOUCH_TIMEOUT_SECONDS);
    while ((captured < CAMERA_FRAME_TARGET || !touch_seen) && esp_timer_get_time() < deadline) {
        struct v4l2_buffer buffer = {
            .type = V4L2_BUF_TYPE_VIDEO_CAPTURE,
            .memory = V4L2_MEMORY_MMAP,
        };
        ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_DQBUF, &buffer) == 0, ESP_FAIL,
                          cleanup_stream, TAG, "VIDIOC_DQBUF failed");
        ESP_GOTO_ON_FALSE(buffer.index < CAMERA_BUFFER_COUNT, ESP_FAIL,
                          cleanup_stream, TAG, "invalid buffer index=%" PRIu32,
                          buffer.index);
        ESP_GOTO_ON_FALSE(buffer.bytesused >= stride * format.fmt.pix.height &&
                          buffer.bytesused <= buffers[buffer.index].length,
                          ESP_ERR_INVALID_SIZE, cleanup_stream, TAG, "invalid frame length");

        ++captured;
        if (captured == 1U || captured % CAMERA_FRAME_TARGET == 0U) {
            ESP_LOGI(TAG, "frame=%" PRIu32 " index=%" PRIu32 " bytes=%" PRIu32,
                     captured, buffer.index, buffer.bytesused);
        }

        ESP_GOTO_ON_FALSE(ioctl(fd, VIDIOC_QBUF, &buffer) == 0, ESP_FAIL,
                          cleanup_stream, TAG, "return QBUF index=%" PRIu32 " failed",
                          buffer.index);
        ++returned;
        ESP_GOTO_ON_ERROR(panel_probe_frame(&touch_seen), cleanup_stream, TAG, "LCD or touch test");
    }
    ret = captured >= CAMERA_FRAME_TARGET && touch_seen ? ESP_OK : ESP_ERR_TIMEOUT;

cleanup_stream:
    if (ioctl(fd, VIDIOC_STREAMOFF, &type) != 0) {
        ESP_LOGE(TAG, "VIDIOC_STREAMOFF failed");
        ret = ESP_FAIL;
    }
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "PASS captured=%" PRIu32 " returned=%" PRIu32
                      " outstanding=%" PRIu32,
                 captured, returned, captured - returned);
    } else {
        ESP_LOGE(TAG, "capture or touch failed captured=%" PRIu32 " returned=%" PRIu32 " touch=%d",
                 captured, returned, touch_seen);
    }
cleanup:
    for (uint32_t index = 0; index < CAMERA_BUFFER_COUNT; ++index) {
        if (buffers[index].address != NULL && buffers[index].address != MAP_FAILED) {
            munmap(buffers[index].address, buffers[index].length);
        }
    }
    close(fd);
    return ret;
}

void app_main(void)
{
    ESP_LOGI(TAG, "JC8012P4A1 V3 C0 camera probe start");
    const i2c_master_bus_config_t config = {
        .i2c_port = CAMERA_SCCB_PORT,
        .sda_io_num = CAMERA_SCCB_SDA,
        .scl_io_num = CAMERA_SCCB_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t result = i2c_new_master_bus(&config, &bus);
    if (result == ESP_OK) {
        if (identify_sensor(bus, 0x36, 0x300a, 0x5602)) {
            result = panel_probe_start(bus);
            if (result == ESP_OK) result = initialize_camera(bus);
            if (result == ESP_OK) {
                result = capture_frames_and_check_touch();
                const esp_err_t stop = esp_video_deinit();
                if (result == ESP_OK) result = stop;
                if (result == ESP_OK) vTaskDelay(pdMS_TO_TICKS(500));
            }
            panel_probe_stop();
        } else {
            result = ESP_ERR_NOT_FOUND;
        }
        i2c_del_master_bus(bus);
    }
    if (result == ESP_OK) {
        ESP_LOGI(TAG, "C0_CAMERA_PROBE_PASS");
    } else {
        ESP_LOGE(TAG, "C0_CAMERA_PROBE_FAIL error=%s", esp_err_to_name(result));
    }
}

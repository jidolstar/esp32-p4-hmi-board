# JC8012P4A1 V3 카메라 진단

ESP32-P4 v3.x, 16 MiB 플래시와 ESP-IDF 5.5.4를 대상으로 한다. V3 실기기에서 확인한 OV02C10의 센서 ID `0x5602`를 FPC5의 SCCB(GPIO7/8)로 읽는다. 7인치 진단과 같은 MIPI 1레인 RAW10 1288×728·30 fps 모드를 사용해 ISP의 RGB565 출력을 검사한다. Guition의 센서 코드와 모드 테이블은 7인치 진단과 동일한 커밋과 SHA-256으로 고정한다. [카메라 이식 계획](../../_plan/2026-12/20261211_002_CameraGalleryPort.md)

ESP-IDF 5.5.4 환경에서 이 디렉터리를 작업 폴더로 두고 컴파일한다.

```powershell
idf.py -B .pio/idf-build -D IDF_TARGET=esp32p4 -D SDKCONFIG=.pio/sdkconfig.ov02c10 build
```

## 실기기 확인

1. V3 보드에 진단 이미지를 적용하고 CH340 로그를 115200 bps로 본다. 저장소의 `build/camera-probe-v3-ov02c10.bin` 병합 이미지는 `0x0`에서 사용한다. 개별 이미지의 주소는 `.pio/idf-build/flash_args`에 있다. [실기기 실행 절차](../../README.md#실기기에서-실행)
2. `tap LCD while marker blinks`가 나오면 15초 이내에 화면을 한 번 터치한다. LCD 표시가 파랑·노랑으로 번갈아 바뀌다가 터치하면 초록으로 바뀌어야 한다.
3. `sccb=0x36 id=0x5602`, `fourcc=RGBP`와 `width=1288 height=728 stride=2576`, `touch during capture`, 30개 이상의 반환 프레임과 `outstanding=0`, `C0_CAMERA_PROBE_PASS`를 확인한다. 실패 시 시작부터 종료까지 로그를 남긴다.

진단은 기존 JD9365와 GSL3680 드라이버를 호출한다. LCD가 보유한 PHY 전원과 터치가 연결된 I²C를 CSI 진단에 공유하고, 종료 시 카메라를 정리한 뒤 디스플레이·터치·버스를 해제한다.

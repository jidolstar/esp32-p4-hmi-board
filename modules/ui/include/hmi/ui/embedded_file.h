#pragma once

/*
 * firmware에 상수 배열로 들어간 자산 파일 한 개를 가리키는 C 호환 항목이다.
 *
 * tools/assets/embed/embed_manifest_files.py가 만든 C 파일이 이 형식의 표를 정의한다.
 * 경로와 바이트는 정적 저장 기간을 가지며(Flash rodata) 프로그램 수명 동안 바뀌지 않는다.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct hmi_ui_embedded_file_t {
  /* manifest와 같은 profile 기준 POSIX 상대 경로다(예: "assets/fonts/user_24_common.bin"). */
  const char* relative_path;
  const uint8_t* bytes;
  uint32_t size_bytes;
} hmi_ui_embedded_file_t;

#ifdef __cplusplus
}
#endif

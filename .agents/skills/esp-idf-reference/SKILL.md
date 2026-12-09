---
name: esp-idf-reference
description: Use version-matched Espressif ESP-IDF examples, API docs, and driver sources when implementing, porting, or debugging ESP32-P4 board and peripheral code. Apply to initialization, DMA, interrupts, buffers, and power management, and document the exact upstream reference beside the code.
---

# ESP-IDF 공식 예제와 드라이버 활용

1. 이식 대상의 기존 7인치 코드에서 공개 API, 정상 동작, 실패 복구, 자원 수명과 검증 방법을 확인한다. 소스 배치와 재사용 경계를 살피고 해당 기능에서 유지할 기준과 개선할 항목을 정한다. 10인치 핀, 타이밍, 전원, 주변장치 구성은 [하드웨어 참고자료](../../../_doc/README.md)의 회로도, 사양서, 제조사 BSP와 대조한다.
2. PlatformIO 빌드 로그의 Arduino·ESP-IDF 패키지와 타깃, 설치된 헤더의 선언을 확인한다. 같은 타깃과 릴리스 태그 또는 커밋의 공식 예제 README, 구현과 설정을 함께 읽는다. SDK가 별도 포크를 쓰거나 버전이 다르면 실제 빌드에 포함된 API, 옵션, 의존성을 대조한다.
3. 초기화·정리 순서는 예제를, 공개 API 계약은 프로그래밍 가이드를, 인터럽트 시점·DMA 완료·캐시 반영처럼 정확한 의미가 필요한 동작은 드라이버의 구현을 확인한다. 메모리 위치, 버퍼 소유권, 중간 실패와 재시도에서도 동작을 유지하도록 적용한다. 보드별 조건은 각 Board 또는 플랫폼 구현에 두고 기존 Windows/HMI 공통 계약을 유지한다.
4. 참고한 릴리스 태그나 커밋의 GitHub 파일 링크를 해당 구현 옆 한국어 주석에 남긴다. 참고한 함수·설정·규칙과 프로젝트에서 조정한 부분을 짧게 적는다. 예제나 드라이버 코드를 가져오거나 수정해 포함하면 해당 파일의 라이선스와 저작권 고지를 유지한다. 주석의 상세 기준은 [C/C++ 주석 스킬](../c-cpp-korean-comments/SKILL.md)을 따른다.
5. 영향을 받은 빌드와 회귀 검증 결과를 기록한다. 화면, 터치, 실제 타이밍 등 장치에 의존하는 검증에는 확인한 보드 리비전을 남긴다. 빌드와 실기기 작업의 범위는 [변경 범위 검증](../change-scoped-verification/SKILL.md)과 [장치 작업 지침](../no-direct-upload/SKILL.md)을 따른다.

## 공식 자료 찾기

아래 링크는 ESP32-P4의 v5.5.4 사용 사례다. 다른 SDK를 쓰는 작업에서는 링크의 버전을 실제 패키지에 맞춘다.

- [ESP-IDF 예제 색인](https://github.com/espressif/esp-idf/blob/v5.5.4/examples/README.md)에서 기능별 예제를 찾는다. 화면은 [ESP32-P4 MIPI DSI 예제](https://github.com/espressif/esp-idf/tree/v5.5.4/examples/peripherals/lcd/mipi_dsi), 저장소는 [스토리지 예제](https://github.com/espressif/esp-idf/tree/v5.5.4/examples/storage)를 먼저 확인한다.
- [ESP32-P4 API 가이드](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/api-reference/index.html)에서 인자, 오류 코드, 호출 환경을 확인한다.
- [ESP-IDF 컴포넌트 소스](https://github.com/espressif/esp-idf/tree/v5.5.4/components)에서 헤더, 구현, Kconfig를 함께 살핀다. LCD는 [DPI 드라이버](https://github.com/espressif/esp-idf/blob/v5.5.4/components/esp_lcd/dsi/esp_lcd_panel_dpi.c)의 `dpi_panel_draw_bitmap()` 및 DMA·갱신 콜백이 화면 버퍼 수명과 관련된다.

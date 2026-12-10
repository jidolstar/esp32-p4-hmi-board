# 10.1인치 SD 저장소 이식

작성일 2026-12-09 · 상태 `blocked` · 10.1인치 V3 실기기 확인 대기

## S1 · TF 카드 확인과 파일 읽기·쓰기

상태 `blocked` · 구현과 로컬 검증을 완료했다.

- 선행 조건은 Dashboard와 Wi-Fi 실기기 인수다. 7인치 `boards/jc1060p470c/storage.*`의 상태·파일 접근 계약과 `samples/suite/pages/sd_storage/`의 용량 표시·재시도 흐름을 기준으로 삼는다.
- 10.1인치 TF 슬롯은 4비트 SDMMC 슬롯 0 고정 핀 GPIO39~44와 내부 LDO4를 사용한다. 제조사 BSP와 ESP-IDF 5.5.4 기준으로 FAT 마운트, 용량 조회, 파일 접근을 Board에 둔다. C6는 슬롯 1을 사용하므로 슬롯 0만 해제한다.
- `modules/storage/`가 샘플의 요청과 상태 계약을 제공한다. `platform/hmi/storage/` 작업 태스크가 마운트·파일 검사를 직렬 처리하고 `platform/windows/storage/`는 카드 상태를 모의한다. 한·영 공통 화면은 `samples/suite/pages/sd_storage/`에 둔다.
- SD 카드 감지 핀이 없으므로 확인 요청마다 다시 마운트한다. 검사 작업이 끝나면 파일과 마운트를 해제한다. 읽기·쓰기 검사는 배타적으로 생성한 작은 임시 파일을 읽어 비교한 뒤 삭제한다. 마운트 실패 시 자동 포맷을 사용하지 않는다.
- 두 슬롯이 공유하는 컨트롤러는 ESP-IDF 5.5.4에서 초기화·해제·클럭 변경과 진행 중인 전송 사이의 동기화를 요구한다. SD와 Hosted를 함께 빌드할 때 SDK 호출을 같은 잠금으로 보호한다. 펌웨어 ELF에서 Hosted의 저수준 초기화가 잠금 래퍼를 호출하는 것을 확인했다. [ESP-IDF SDMMC 호출 계약](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/api-reference/peripherals/sdmmc_host.html)
- 완료 기준은 아래 자동 검증과 V3 실기기 확인이 모두 통과하는 것이다.

## S2 · USB MSC 소유권 전환

상태 `pending` · S1 실기기 확인 이후 B4에서 진행한다. [Board 패키지 이식 계획](20261208_003_Jc8012p4a1BoardPackagePort.md)

## 자동 검증 체크리스트

- [x] `./samples_generate_fonts.bat --check`에서 한·영 카탈로그 148개, 고정 글꼴, 내장 글꼴 176블록을 확인했다.
- [x] `./tools/project.bat build --host windows --profile sample-suite` 후 `./tools/project.bat check --host windows --profile sample-suite`에서 테스트 10개가 통과했다. 1280×800과 1024×600에서 모의 카드 없음, 재시도, 용량 조회, 읽기·쓰기 검사 흐름, 돌아가기와 번역을 확인했다. 두 해상도 캡처와 용량 숫자 글리프를 확인했다.
- [x] `./tools/project.bat build --host hmi --profile sample-suite`가 Arduino 3.3.9 및 ESP-IDF 5.5.4에서 통과했다. 정적 RAM 42,804바이트, 플래시 2,398,978바이트다. 저장소 작업 태스크는 런타임에 6,144바이트 스택을 할당한다.
- [x] `./tools/project.bat check --scope isolation`에서 Windows와 HMI의 `sample-suite` 입력을 확인했다.

## 수동 검증 체크리스트

V3에 올리는 절차는 [README의 실기기 실행](../../README.md#실기기에서-실행)을 따른다. Dashboard에서 **SD 저장소**를 열고 아래 순서대로 확인한다.

- [ ] V3에서 카드 없이 열 때 오류가 표시되고, FAT 카드를 삽입한 뒤 다시 확인하면 전체·남은 용량이 표시된다.
- [ ] 읽기·쓰기 검사가 성공하고 임시 파일이 정리된다. 검사 완료 후 카드를 제거하면 다시 확인 시 오류가 표시되고, 재삽입하면 복구된다.
- [ ] Wi-Fi 연결 중 같은 검사를 반복한다. Wi-Fi 연결과 화면 터치가 유지되고 UART에 슬롯 초기화 오류나 리셋이 없다.

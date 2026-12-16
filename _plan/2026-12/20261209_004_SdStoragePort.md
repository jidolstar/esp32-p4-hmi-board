# 10.1인치 SD 저장소 이식

작성일 2026-12-09 · 상태 `blocked` · 10.1인치 V3 실기기 확인 대기

## S1 · TF 카드 확인과 파일 읽기·쓰기

상태 `complete` · 2026-12-10 사용자 확인으로 V3의 카드 제거·재삽입 복구와 Wi-Fi 연결 중 저장소 검증을 포함한 S1 인수를 마쳤다.

- 선행 조건은 Dashboard와 Wi-Fi 실기기 인수다. 7인치 `boards/jc1060p470c/storage.*`의 상태·파일 접근 계약과 `samples/suite/pages/sd_storage/`의 용량 표시·재시도 흐름을 기준으로 삼는다.
- 10.1인치 TF 슬롯은 4비트 SDMMC 슬롯 0 고정 핀 GPIO39~44와 내부 LDO4를 사용한다. 제조사 BSP와 ESP-IDF 5.5.4 기준으로 FAT 마운트, 용량 조회, 파일 접근을 Board에 둔다. C6는 슬롯 1을 사용하므로 슬롯 0만 해제한다.
- `modules/storage/`가 샘플의 요청과 상태 계약을 제공한다. `platform/hmi/storage/` 작업 태스크가 마운트·파일 검사를 직렬 처리하고 `platform/windows/storage/`는 카드 상태를 모의한다. 한·영 공통 화면은 `samples/suite/pages/sd_storage/`에 둔다.
- SD 카드 감지 핀이 없으므로 확인 요청마다 다시 마운트한다. 검사 작업이 끝나면 파일과 마운트를 해제한다. 읽기·쓰기 검사는 배타적으로 생성한 작은 임시 파일을 읽어 비교한 뒤 삭제한다. 마운트 실패 시 자동 포맷을 사용하지 않는다.
- 두 슬롯이 공유하는 컨트롤러는 ESP-IDF 5.5.4에서 초기화·해제·클럭 변경과 진행 중인 전송 사이의 동기화를 요구한다. SD와 Hosted를 함께 빌드할 때 SDK 호출을 같은 잠금으로 보호한다. 펌웨어 ELF에서 Hosted의 저수준 초기화가 잠금 래퍼를 호출하는 것을 확인했다. [ESP-IDF SDMMC 호출 계약](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32p4/api-reference/peripherals/sdmmc_host.html)
- 완료 기준은 아래 자동 검증과 V3 실기기 확인이 모두 통과하는 것이다.

## S2 · USB MSC 소유권 전환

상태 `blocked` · 2026-12-10 사용자 요청에 따라 구현과 로컬 검증을 마쳤다. USB 공유와 HMI 반환의 실기기 인수 항목이 남았다. [Board 패키지 이식 계획](20261208_003_Jc8012p4a1BoardPackagePort.md)

- 7인치판의 파일·USB 배타 접근, 섹터 변환과 콜백 종료 계약을 기준으로 삼는다. 10.1인치에서는 FAT를 해제한 상태에서 SDMMC 슬롯 0을 raw 모드로 구동한다. PC는 보드의 **USB P4** 고속 OTG 포트를 사용한다.
- USB가 SD를 소유하는 동안 HMI 용량 조회와 파일 검사를 막는다. PC 안전 제거 또는 USB 연결 해제 후 새 I/O를 차단하고 진행 중인 콜백이 끝나면 HMI의 FAT 접근을 복구한다.
- USB 공유를 시작하면 PC 연결을 기다린다. 5초 동안 이번 MSC 세션의 PC 요청이 확인되지 않으면 고속 **USB P4** 포트와 데이터 케이블을 확인하라는 메시지를 표시한다. 공유 세션을 유지하므로 이후 PC가 응답하면 상태가 갱신된다. PC 연결을 기다리는 동안에도 **HMI로 SD 반환**을 사용할 수 있다.
- Windows에서 USB 소유권 전환과 차단을 확인하고, HMI만 TinyUSB 구현을 포함하는지 검사한다. 두 호스트 빌드, 글꼴 검사 및 V3에서 파일 복사·안전 제거·재연결이 완료 기준이다.

### MSC 포트 결정

2026-12-10 V3에서 고속 Type-C **USB P4**를 통해 Windows 기본 대용량 저장장치 드라이버가 `HMI SD Storage`를 인식했다. 이 포트를 MSC용으로 유지하고, **USB UART0 P4**는 CH340 시리얼 업로드와 로그에 사용한다. [제조사 포트 배치](../../_doc/JC8012P4A1_BSP_ESP32P4/README.md) · [Arduino 3.3.9 ESP32-P4 USB 초기화](https://github.com/espressif/arduino-esp32/blob/3.3.9/cores/esp32/esp32-hal-tinyusb.c)

**USB1 P4**의 Full Speed 경로는 고속 포트가 케이스에 가려지거나 다른 용도로 필요한 요구가 생기면 검토한다. 두 포트를 지원하더라도 SD의 USB 소유자는 한 번에 하나다.

### V3 SD·Wi-Fi 비교 진단

`Check card`에서 FAT 여유 클러스터를 조회하는 중 SD 섹터 읽기가 `0x107`로 반복 실패했다. 같은 카드로 Wi-Fi 시작 전후와 슬롯 0 설정을 비교한다. 진단은 용량 조회를 실행하며 임시 파일 쓰기나 USB 공유를 시작하지 않는다.

진단용 업로드는 사용자가 실행한다. COM13 대신 실제 P4 UART 포트를 사용한다.

```powershell
$env:PLATFORMIO_BUILD_SRC_FLAGS = '-DHMI_SD_WIFI_PROBE=1'
.\samples_run_hmi.bat --board jc8012p4a1 --port COM13
Remove-Item Env:PLATFORMIO_BUILD_SRC_FLAGS
```

1. FAT 카드를 꽂고 UART0을 **115200**으로 연 다음 RESET을 누른다. Dashboard 시작 전에 기본 4비트·20 MHz 검사를 3회 실행한다. `stage=before-wifi`에서 `hosted_slot=0`과 `hosted_cmds=0`을 확인한다.
2. 같은 카드와 밝기를 유지하고 Wi-Fi가 IPv4를 받은 뒤 UART에 `d`를 보내 기본 조건을 3회 반복한다. 이어서 `m`을 보내 아래 조건을 두 번씩 교차 실행한다.
3. `[sd-probe]`의 `result`, `real_khz`, `hosted_cmds`, `switches`, 첫 실패 명령과 `finished wifi_ip`를 비교한다. 연결 후 `hosted_cmds=0`이면 해당 회차에 슬롯 1 트래픽이 관찰되지 않은 것이다. 필요하면 PC에서 HMI로 ping을 보내는 동안 같은 행렬을 한 번 더 실행한다.

| 로그의 case | TF 슬롯 설정 | 비교 대상 |
| --- | --- | --- |
| `normal` | 4비트, 최대 20 MHz | 현재 제품과 같은 설정 |
| `fat-guard` | 4비트, 최대 20 MHz | 여유 공간 조회 동안 슬롯 1 명령을 대기시킨 경우 |
| `slow` | 4비트, 최대 10 MHz | SD 클럭을 낮춘 경우 |
| `one-bit` | 1비트, 최대 10 MHz | 속도를 유지하고 데이터선을 줄인 경우 |

`guard-budget`은 슬롯 1을 오래 막지 않도록 FAT 조회의 다음 SD 명령에서 500 ms 한도를 적용한 결과다. 해당 회차를 카드 오류 횟수에 포함하지 않는다. 진단 플래그를 뺀 빌드는 비교 명령이나 진단용 설정을 포함하지 않는다.

2026-12-10 ESP32-P4 V3 진단·일반 펌웨어 컴파일과 빌드 입력 격리 검사가 통과했다. 진단 ELF에서 UART 비교 작업과 SDMMC 명령 계측을 확인했고 일반 ELF에서는 진단 심볼이 없음을 확인했다. 비교 로그 수집은 V3 실기기 확인으로 남아 있다.

- 2026-12-10 사용자 UART 로그에서 기본 4비트·20 MHz가 Wi-Fi 초기화 전 3/3회, IPv4 획득 후 3/3회 통과했다. 행렬도 네 조건 모두 2/2회 통과했다. 14회 중 C6 명령이 겹친 경우는 `fat-guard` 2회차 한 번으로, C6 명령 3개와 슬롯 전환 2회가 기록됐다. 기본 설정의 동시 접근 실패는 재현되지 않았다.
- 같은 펌웨어와 FAT 카드를 유지한다. Wi-Fi 설정에 표시된 HMI IPv4로 같은 LAN의 PC에서 25 ms 간격으로 ping을 보내면서 UART에서 `m`을 실행한다. 먼저 ping 응답이 돌아오는지 확인한다. 비교할 회차에서 `hosted_cmds`와 `switches`가 0보다 큰지 확인하고, 기본 조건에 타임아웃이 재현되면 같은 부하에서 `fat-guard`, `slow`, `one-bit` 결과와 비교한다.
- 2026-12-10 사용자 ping 부하 로그의 마지막 행렬(`requested=m time_ms=515245`)에서 8회 모두 슬롯 전환을 확인했다. C6 명령 총 46개와 슬롯 전환 총 22회가 기록됐다. `normal`, `fat-guard`, `one-bit`은 각각 2/2회 통과했고 `slow`는 1/2회 통과했다. 4비트·10 MHz 첫 회차는 전환 2회와 C6 명령 4개를 기록했고, `CMD17`에서 100,035 µs 후 `0x107`이 발생했다. 마운트는 성공했으나 여유 클러스터 조회가 실패했다. 기본 4비트·20 MHz에서는 이번 행렬에서 오류가 재현되지 않았다. 종료 시 `wifi_ip=1`이었다.
- 이어진 ping 부하 행렬 5회의 `normal`은 9/10회, `fat-guard`, `slow`, `one-bit`은 각각 10/10회 통과했다. `fat-guard` 10회 중 9회에서 C6 슬롯 전환이 기록됐다. 기본 설정의 실패 회차는 슬롯 전환 2회, C6 명령 4개, `CMD17`의 `0x107` 2개를 기록했다. 첫 오류가 마운트 성공 로그 앞에 있어 용량 조회만 보호하는 방식으로 초기 실패까지 막는다고 볼 수 없다.
- 일반 카드 확인은 기본 4비트·20 MHz를 사용한다. 마운트 뒤 용량 읽기가 실패하면 슬롯 0을 해제하고 한 번 다시 마운트한 뒤 FAT 조회를 500 ms 명령 경계 안에서 직렬화한다. 그 한도가 걸리면 슬롯 1을 계속 막지 않고 용량 조회를 실행한다. 파일 쓰기 검사는 용량을 확인한 뒤 한 번만 실행하며, 진단 행렬에서는 복구 경로를 우회한다.
- 복구 추가 후 V3 일반 펌웨어와 진단 경로의 컴파일, Windows/HMI 생성 입력 격리 검사를 통과했다. 일반 펌웨어 ELF에 복구 로그가 포함되고 UART 진단 명령이 빠진 것을 확인했다. 실기기에서는 일반 펌웨어로 ping 부하를 유지한 상태에서 **Check card**를 10회 반복한다. 오류가 발생한 회차에 `[sd] guarded capacity retry: ok`가 출력되고 용량 표시와 Wi-Fi 연결이 복구되면 자동 복구를 확인할 수 있다.
- 2026-12-10 사용자 확인에서 V3 일반 펌웨어로 ping 부하 중 **Check card**가 10/10회 성공했다. UART에서는 IPv4 획득 뒤 Wi-Fi 연결 해제·리셋과 `0x107`이 관찰되지 않았다. 초기 `reason=8`은 IPv4 획득 전에 발생했고 재시도가 성공했다. 시험 중 ping 수신 통계는 제공되지 않았으며, 타임아웃 후 자동 복구 경로는 이번 시험에서 실행된 근거가 없다.

## 자동 검증 체크리스트

- [x] `./samples_generate_fonts.bat --check`에서 한·영 카탈로그 148개, 고정 글꼴, 내장 글꼴 176블록을 확인했다.
- [x] `./tools/project.bat build --host windows --profile sample-suite` 후 `./tools/project.bat check --host windows --profile sample-suite`에서 테스트 10개가 통과했다. 1280×800과 1024×600에서 모의 카드 없음, 재시도, 용량 조회, 읽기·쓰기 검사 흐름, 돌아가기와 번역을 확인했다. 두 해상도 캡처와 용량 숫자 글리프를 확인했다.
- [x] `./tools/project.bat build --host hmi --profile sample-suite`가 Arduino 3.3.9 및 ESP-IDF 5.5.4에서 통과했다. 정적 RAM 42,804바이트, 플래시 2,398,978바이트다. 저장소 작업 태스크는 런타임에 6,144바이트 스택을 할당한다.
- [x] `./tools/project.bat check --scope isolation`에서 Windows와 HMI의 `sample-suite` 입력을 확인했다.
- [x] S2 Windows `sample-suite` 통합 빌드 및 검사에서 테스트 15개가 통과했다. 두 해상도에서 PC 공유 중 HMI 파일 작업·반환 차단, Dashboard 왕복, USB 해제 신호 뒤 FAT 용량 조회와 파일 검사 복구를 확인했다. SD 섹터 테스트는 부분 섹터 쓰기, 이웃 바이트 보존 및 카드 끝을 넘는 쓰기의 사전 차단을 확인했다.
- [x] SD·MSC 변경을 분리한 스냅샷에서 `./samples_generate_fonts.bat --check`와 Windows/HMI 생성 입력 격리 검사가 통과했다. 한·영 카탈로그는 154개이며 TinyUSB 드라이버는 HMI 빌드에만 포함된다.
- [x] 같은 스냅샷의 Windows `sample-suite` 빌드와 테스트 11개가 통과했다.
- [x] 같은 스냅샷의 S2 HMI `sample-suite` 빌드가 통과했다. 정적 RAM 92,284바이트, 플래시 2,461,624바이트다. USB 공유 세션은 섹터 변환용 512바이트 DMA 버퍼 하나를 사용한다.

## 수동 검증 체크리스트

V3에 올리는 절차는 [README의 실기기 실행](../../README.md#실기기에서-실행)을 따른다. Dashboard에서 **SD 저장소**를 열고 아래 순서대로 확인한다.

- [x] 2026-12-10 사용자가 V3에서 SD 카드가 인식됐다고 확인했다.
- [x] 2026-12-10 사용자가 **Test read and write** 실행 후 **File read and write verified.**가 표시됐다고 확인했다. 이 상태는 임시 파일의 쓰기·읽기 비교, 삭제, 마운트 해제가 성공하면 표시된다.
- [x] 2026-12-10 사용자 확인으로 검사 완료 후 카드 제거 시 오류 표시와 재삽입 후 용량 복구를 인수했다.
- [x] 2026-12-10 사용자 확인으로 Wi-Fi 연결과 터치를 유지하면서 카드 검사를 반복하는 항목을 인수했다.
- [x] S2 2026-12-10 V3의 **USB P4** 고속 Type-C 포트에서 사용자 MSC 인식 확인. Windows 장치 목록에 `USB 대용량 저장 장치`와 `HMI HMI SD Storage USB Device`가 모두 정상 상태로 표시됐다.
- [ ] S2 Windows에서 테스트 파일을 SD에 복사하고 다시 PC로 읽어 내용이 일치하는지 확인한다. 공유 중 HMI에서 **카드 다시 확인**과 **읽기·쓰기 검사**가 비활성화된다.
- [ ] S2 Windows에서 드라이브를 안전하게 꺼낸 뒤 **HMI로 SD 반환**을 누른다. 안전 제거 뒤에도 반환 버튼이 비활성화돼 있으면 데이터 케이블을 분리한 다음 반환한다. HMI에서 용량이 다시 표시되고 읽기·쓰기 검사가 통과한다.
- [ ] S2 공유 중 PC 파일 작업이 끝난 상태에서 USB 데이터 케이블을 분리한다. HMI 반환과 재공유를 반복할 수 있고 Wi-Fi와 터치가 유지된다. 시리얼 로그에서 콜백 종료 시간 초과나 리셋이 없는지 확인한다.
- [x] S2 2026-12-15 사용자가 V3에서 잘못된 포트 사용 시 포트 확인 메시지가 표시되고, 고속 **USB P4**로 옮기면 PC에 드라이브가 나타나는 것을 확인했다.

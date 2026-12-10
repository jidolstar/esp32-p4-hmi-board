# 10.1인치 WAV 소리 이식

작성일 2026-12-10 · `sample-suite`

## W1 · 내장 WAV 재생

상태 `complete` (2026-12-10). 구현, Windows 검증, V3 펌웨어 컴파일과 사용자 실기기 인수를 마쳤다.

- 7인치 `samples/suite/pages/wav_sounds/`의 음원 선택·재생 상태·진행 표시 흐름과 음원 5개를 가져온다. 기존 PCM 생성기로 16 kHz 모노를 생성해 두 호스트에서 같은 데이터를 재생한다. SD와 무관하게 동작한다.
- 원본은 7인치 `samples/suite/assets/sounds/`의 `cook_start.wav`, `cook_end.wav`, `lid_open.wav`, `lid_close.wav`, `cooktech_start.wav`다. 예를 들어 `python tools/assets/audio/generate_preview.py --source samples/suite/assets/sounds/cook_start.wav --output samples/suite/generated/cook_start.inc`로 다시 생성한다. 같은 명령에 `--check`를 붙여 생성물을 검증한다.
- `samples/suite/pages/wav_sounds/`가 음원 목록과 화면을 소유한다. `include/hmi/audio/`의 클립 재생 계약으로 Windows SDL과 10.1인치 Board를 연결한다. 기존 음량 설정과 재생 장치를 공유한다.
- Windows에서 재생·일시정지·재개·중지·종료, 언어·테마 전환과 페이지 이탈을 확인한다. V3에서 조작과 실제 음성 출력을 확인하면 W1을 완료한다.

## W2 · SD 파일 재생

상태 `complete` (2026-12-10). Windows 검증과 V3의 SD WAV 재생, 카드 재삽입 후 재생 복구, USB 공유 중 재생 차단과 공유 종료 후 재생을 확인했다. 사용자 결정으로 이 범위에서 인수를 마쳤다.

- SD 카드 최상위 폴더의 `HMI.WAV`를 **WAV 소리 → SD: HMI.WAV**로 선택한다. Windows 시뮬레이터는 실행 작업 폴더에서 같은 파일명을 사용한다. 기존 샘플 실행 배치는 저장소 루트를 작업 폴더로 사용한다.
- 7인치 `boards/jc1060p470c/internal/wav_reader.*`의 RIFF 검사와 PCM 디코딩을 재사용한다. 8·16·24비트 PCM 모노·스테레오와 8·16·22.05·32·44.1·48 kHz를 읽고, 기존 장치 출력에 맞춰 16 kHz 모노로 변환한다.
- HMI 저장소 태스크가 FAT를 열고 8,192프레임 PCM 큐에 데이터를 공급한다. USB 공유 중에는 열기를 거부한다. 파일 끝, 오류, 취소 또는 화면 복귀 시 파일과 FAT를 해제한다. 내장 음원은 기존 클립 재생 경로를 사용한다.
- Windows에서 PCM WAV 형식, 손상 파일, 읽기 실패와 소유권 충돌을 검증하고 HMI를 컴파일한다. V3에서 파일 재생, 카드 제거 후 오류 복구, USB 공유 중 접근 차단과 공유 종료 후 재생을 확인하면 완료한다.

## W3 · 후속 실기기 회귀 검증

상태 `pending`. W2 인수에서 남은 실기기 검증을 후속으로 이관했다. Wi-Fi 연결 중 재생, Dashboard 복귀 뒤 SD 검사, 파일 누락·손상 안내를 V3에서 확인하면 완료한다. 해당 흐름은 Windows `sample-suite` 검사와 SD 저장소 인수 기록을 검증 근거로 사용한다.

## 자동 검증 체크리스트

- [x] W1 7인치 원본과 새 WAV 5개의 SHA-256이 일치했다. 기존 미리 듣기 포함 PCM 변환 결과 6개와 `./samples_generate_fonts.bat --check`를 검증했다. 한·영 문구는 220개, 내장 동적 글꼴은 176블록이다.
- [x] W1 `./tools/project.bat build --host windows --profile sample-suite` 후 같은 프로필의 `check` 테스트 15개가 통과했다. SDL에서 일시정지 중 위치 유지, 재개 후 진행, 중지, 재생 완료, 다시 재생과 화면 이탈 시 출력을 확인했다.
- [x] W1 `./tools/project.bat build --host hmi --profile sample-suite`로 V3 펌웨어를 생성했다. 정적 RAM 93,788바이트, 플래시 2,911,544바이트다. `./tools/project.bat check --scope isolation`에서 Windows/HMI 입력을 확인했다.
- [x] W2 Windows `sample-suite` 빌드·검사에서 테스트 16개가 통과했다. PCM 변환 6개 입력 샘플레이트, 큐 순환, 부분 소비, 지원하지 않는 24 kHz 파일과 조작 흐름을 확인했다. SDL에서 SD WAV 재생·일시정지·재개, 파일 없음·손상, USB 공유 차단, 카드 제거 후 재생 복구와 화면 이탈 시 저장소 반환을 검사했다.
- [x] W2 Windows 1024×600 및 1280×800의 재생 화면을 `.local/sd-wav-wav-sd-playing*.png`에서 확인했다. `./samples_generate_fonts.bat --check`의 문구 227개와 내장 동적 글꼴 176블록, Windows/HMI 입력 격리 검사가 통과했다. V3 빌드의 정적 RAM은 113,436바이트, 플래시는 2,918,550바이트다.

## 수동 검증 체크리스트

- [x] W1 Windows 1024×600 및 1280×800에서 목록과 재생 상태, 한·영 텍스트 및 테마 전환 화면을 확인했다. 로컬 화면 캡처는 `.local/wav-port-final-wav-sounds*.png`에 있다.
- [x] W1 2026-12-10 사용자가 V3 실기기 확인 후 모든 항목이 정상 동작한다고 확인했다. 확인 항목은 **WAV 소리**의 음원 5개 출력, 일시정지·이어 재생, 정지·Dashboard 복귀 시 출력 종료, 재생 완료 표시와 **화면과 음량**의 미리 듣기다. [실기기 실행 절차](../../README.md#실기기에서-실행)
- [x] W2 2026-12-10 사용자가 V3에서 SD 카드의 `HMI.WAV` 재생 기능이 정상 동작한다고 확인했다.
- [x] W2 2026-12-10 사용자가 재생 중 SD 카드를 뺐을 때 오류가 표시되고, 다시 꽂아 **재생**을 누르면 정상 재생된다고 확인했다.
- [x] W2 2026-12-10 사용자가 USB 공유 중 `The SD card is busy` 안내가 표시되고, 공유를 종료하면 다시 정상 재생된다고 확인했다.
- [ ] W3 Wi-Fi를 연결한 상태에서 **WAV 소리 → SD: HMI.WAV**를 열어 재생한다. 로컬 검증용 예제는 `.local/sd-wav-verification/HMI.WAV`에 있다.
- [ ] W3 재생 중 Dashboard로 돌아간 뒤 SD 저장소 검사를 실행해 용량과 읽기·쓰기가 정상인지 확인한다.
- [ ] W3 파일 이름을 바꾸거나 손상된 WAV를 넣었을 때 각각의 오류가 표시된다.

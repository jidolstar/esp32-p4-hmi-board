# 공통 포트 동작 계약 정리

`sample-suite`의 7인치·10.1인치 펌웨어와 Windows 시뮬레이터에서, 공통 포트의 요청 접수·거절·완료·자원 수명 기준을 일치시킨다. 앱이 보드 이름을 검사하거나 재시도를 따로 구현할 필요가 없도록 한다. LCD·코덱·SDMMC 같은 장치 구현의 차이는 보드와 플랫폼 어댑터에서 처리한다.

## 1. 공통 계약과 어댑터 수정

**상태** `complete`

**의존성** 두 보드 `sample-suite` 빌드 기준 확보.

| 포트 | 코드에서 확인한 차이 | 적용할 공통 계약 |
| --- | --- | --- |
| 오디오 | 10.1인치만 시작 중에도 일시정지를 받는다. 7인치는 음량 0인 PCM 요청을 받아 소리 없이 재생할 수 있고, Windows와 10.1인치는 시작을 거부한다. Windows와 10.1인치는 잘못된 재생 요청으로 기존 재생이 멈출 수 있다. | 앱이 현재 사용하듯 `playing`에서만 일시정지하고 `paused`에서만 재개한다. 잘못된 입력과 음량 0인 재생은 기존 재생에 영향 없이 거절한다. 성공한 `stop` 이후 호출자가 PCM 원본을 해제하거나 생산 큐를 다시 사용할 수 있다. 하드웨어 시작·출력 오류는 `error`로 보고한다. |
| SD·USB | 공통 컨트롤러에 있는 SD 작업 허용 조건과 HMI·Windows 어댑터가 개별적으로 검사하는 조건이 일부 다르다. 7인치는 USB 반환 뒤 재마운트 실패를 일반 I/O 오류로 보고한다. | 같은 소유권·busy 상태에서 세 구현이 같은 요청을 거절하도록 판정 함수를 공유한다. USB 반환은 PC 소유권이 해제된 뒤 재인식 실패 시 `mount_failed`로 보고한다. 미디어가 없거나 파일 조회가 실패한 경우 `inspect`로 재시도할 수 있다. |
| 카메라·갤러리 | Windows는 영 토큰과 중복 요청을 거부한다. 공통 HMI 카메라 작업자는 완료가 게시되기 전에 들어온 요청이 이전 요청의 토큰과 작업을 덮어쓸 수 있다. HMI 갤러리는 잘못된 ID나 빈 대여 프레임을 Windows와 다른 시점에 거부한다. | 토큰은 0이 아니며, 작업 하나를 완료 조회나 취소까지 점유한다. 카메라는 시작 완료 전에 촬영을 거부한다. 잘못된 사진 ID와 빈 프레임은 접수하지 않는다. 접수한 요청의 완료는 한 번만 전달하며, 취소·정지 시 미수거 완료와 내부 lease를 정리한다. |

**범위와 산출물** `ClipPlaybackPort`, `StorageAccessPort`, `CameraPort`, `GalleryStoragePort`에 정책을 명시하고 기존 포트와 어댑터를 수정한다. 오디오·SD·카메라의 장치 초기화와 보드별 안내 데이터는 현재 조립 경로를 사용한다. `platform/hmi`의 두 보드 포트와 Windows 모의 포트에 동일한 요청 기준을 적용한다.

[HMI 호스트](../../hosts/hmi/main.cpp)와 [Windows 호스트](../../hosts/windows/main.cpp)는 기존 포트를 앱에 전달한다. USB 드라이버의 반환 값이 추가되면 [HMI 저장소 어댑터](../../platform/hmi/storage/board_storage.hpp)에서 매핑한다. SD 작업의 접수 조건이 달라지면 [공통 저장소 포트](../../modules/storage/include/hmi/storage/storage_access_port.hpp)의 판정과 테스트를 수정한다.

**자동 검증** Windows에서 오디오 재생 중 잘못된 요청, 중복 일시정지·정지, 정지 후 PCM 소비 차단을 검사한다. SD 공유의 접수 조건과 반환 실패 후 복구, 카메라 토큰·점유·취소 및 갤러리 오류 입력을 검사한다. Windows `sample-suite`를 빌드한 뒤 `check`를 실행하고, `jc1060p470c`와 `jc8012p4a1` HMI를 각각 빌드한 뒤 `check --scope isolation`을 실행한다.

```powershell
.\tools\project.bat build --host windows --profile sample-suite
.\tools\project.bat check --host windows --profile sample-suite
.\tools\project.bat build --host hmi --profile sample-suite --board jc1060p470c
.\tools\project.bat build --host hmi --profile sample-suite --board jc8012p4a1
.\tools\project.bat check --scope isolation
```

- [x] 오디오·저장소·카메라 포트 헤더에 접수 조건·완료·자원 수명을 명시하고 두 HMI 어댑터와 Windows 경로를 수정했다.
- [x] Windows 회귀 검사 40개와 빌드 도구 단위 테스트 5개가 통과했다. 두 보드에서 `firmware.bin`이 생성됐고 Windows 및 두 HMI의 생성 입력 격리가 통과했다.

| HMI 환경 | 빌드 산출물 | 크기 |
| --- | --- | ---: |
| `hmi-jc1060p470c-sample-suite` | `.pio/build/hmi/hmi-jc1060p470c-sample-suite/firmware.bin` | 3,184,688 B |
| `hmi-jc8012p4a1-sample-suite` | `.pio/build/hmi/hmi-jc8012p4a1-sample-suite/firmware.bin` | 3,253,200 B |

## 2. 실기기에서 계약 확인

**상태** `blocked`

**의존성** 1단계 완료와 검증할 실기기 사용 가능.

**수동 검증과 산출물** 아래 조작은 두 보드의 일반 펌웨어에서 수행하고 보드별 결과를 기록한다. 실제 앰프 출력, USB 호스트 소유권, 카메라 장치 정지는 실기기에서 확인한다. [장치 작업 지침](../../.agents/skills/no-direct-upload/SKILL.md)

두 펌웨어 이미지를 생성했다. 실기기 확인은 장치 접근과 사용자 업로드가 가능할 때 진행한다.

## 자동 검증 체크리스트

- [x] `hmi_clip_playback_port`, `hmi_storage_access`, `hmi_camera_gallery_controller`와 기본 UI의 SD WAV 재생 검사가 통과했다.
- [x] Windows 빌드와 회귀 40개, 두 HMI 빌드, 생성 입력 격리가 통과했다.

## 수동 검증 체크리스트

- [ ] WAV Sounds에서 SD WAV를 재생한 다음 일시정지 → 재개 → 정지 → 다시 재생한다. 일시정지 중 진행이 멈추고, 정지한 뒤 첫 위치부터 다시 재생한다.
- [ ] SD Storage에서 카드 확인 → USB 공유 → PC에서 안전 제거 → HMI로 반환 → 카드 확인을 실행한다. PC 소유 중에는 HMI 파일 작업이 차단되고 반환 뒤에는 파일에 다시 접근할 수 있다.
- [ ] Camera Gallery에서 시작 또는 촬영 직후 대시보드로 나간다. 다시 들어갔을 때 정상적으로 미리보기를 시작하고 새 사진을 저장할 수 있다.

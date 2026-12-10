# 3단계 첫 샘플 화면과 음량

작성일 2026-12-09 · 상태 `complete` · 사용자 실기기 확인 및 완료 승인

## 목표와 선행 조건

[라이트·다크 테마 실기기 확인](20261209_001_SampleSuiteLightDarkTheme.md)을 마친 뒤 Dashboard에서 화면 밝기와 음량을 조절하고 돌아올 수 있게 한다.

## 구현

- [x] 7인치 `LevelSettings`를 `modules/settings/`에 이식했다. 밝기 1~10, 음량 0~10, 밝기 저장 실패 시 복원, 음량 적용 실패 시 미리 듣기에서 재시도를 유지한다. 밝기와 음량의 확정값은 페이지를 다시 열어도 유지한다.
- [x] `samples/suite/pages/display_audio/`에 공통 상단바, 라이트·다크 및 한·영 문구를 사용하는 페이지를 추가했다. 레일을 누르면 손잡이가 해당 단계로 이동하고, 레일이나 손잡이에서 드래그를 시작할 수 있다. 손을 떼면 변경값을 저장한다. 음량이 0이면 재생을 멈추고 미리 듣기 버튼을 비활성화한다.
- [x] Windows는 SDL 창의 밝기와 오디오를 조절하고 실행 중 값을 저장한다. 10인치는 GPIO23 PWM과 프로필 NVS를 사용한다. 터치와 ES8311은 I²C 버스 하나를 공유한다.
- [x] 7인치판의 [원본 WAV](../../samples/suite/assets/sounds/volume_preview.wav)를 바이트 그대로 가져왔다. `.\.venv\Scripts\python.exe tools/assets/audio/generate_preview.py`가 원본을 16 kHz 모노 PCM으로 변환한다. Windows와 HMI가 이 데이터를 각 실행 파일에 포함해 재생한다.
- [x] Windows와 HMI는 동일한 단계별 진폭을 적용한다. 1단계는 원본 PCM 진폭의 1%, 10단계는 100%다. 음량을 확정하면 새 출력값으로 미리 듣기를 재생한다.

## 자동 검증

- [x] `.\tools\project.bat build --host windows --profile sample-suite`와 같은 프로필의 `check` 테스트 9개 통과. 1280×800 및 1024×600에서 버튼·슬라이더, 미리 듣기 요청, 음소거, 언어·테마 전환, Dashboard 복귀 후 값 유지를 확인했다. 두 해상도의 라이트·다크 캡처에서 레이아웃을 확인했다.
- [x] LEDC 수정 후 Windows 빌드와 테스트 9개를 다시 통과했다. 밝기 복원 실패 중 음량 변경과 저장된 밝기 재적용을 회귀 테스트로 확인했다.
- [x] WAV 이식 후 Windows 테스트 9개 통과. 원본 파일의 SHA-256 일치와 생성 데이터의 `--check`를 확인했다.
- [x] 레일 터치 수정 후 Windows `sample-suite` 빌드와 테스트 9개 통과. 1280×800 및 1024×600에서 밝기·음량 레일 탭, 레일에서 시작한 음량 드래그와 Dashboard 복귀 후 값 유지를 확인했다.
- [x] 레일 터치 수정 후 `.\tools\project.bat build --host hmi --profile sample-suite`로 ESP32-P4 rev3 펌웨어 생성. 정적 RAM 35,720바이트, 플래시 1,830,284바이트.
- [x] `.\tools\project.bat check --scope isolation`으로 Windows/HMI 입력 격리 검사. 한·영 공통 카탈로그 86개 문구와 고정 글꼴 생성물 검사 통과.

- [x] 음량 조정 후 Windows 테스트 9개와 ESP32-P4 rev3 빌드 통과. PCM의 음소거, 1단계 진폭, 단계별 증가 및 10단계 원본 진폭과 미리 듣기 전 새 단계 적용을 검사했다.

## 실기기 종료 기준

- [x] 2026-12-09 사용자가 실기기 오디오가 정상이라고 확인하고 이 페이지의 완료를 승인했다.
- 부팅 로그의 LEDC Fade 오류, 밝기 1·중간값·10과 재부팅 후 값 복원, 레일 탭·드래그 및 `+`·`-`, 미리 듣기 음소거·단계 차이·Dashboard 복귀 시 정지는 실기기 확인 항목으로 보존한다. 페이지 인수 근거는 사용자 완료 승인이다.

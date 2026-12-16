# ESP32-P4 10.1인치 HMI 프로젝트 작업 지침

- 이 프로젝트는 7인치 JC1060P470C용 `esp32-p4-hmi-board-main` 앱을 10.1인치 JC8012P4A1 계열 보드로 이식한다. Windows 시뮬레이터와 HMI는 동일한 앱·UI 코드를 실행하는 구조를 유지한다.
- 신규 구현과 이식은 해당 기능의 기존 7인치 동작·안정성·유지보수성을 최소 기준으로 삼는다. 구현 전에 재사용할 코드와 개선할 항목을 확인하고, 공통 인터페이스와 보드별 차이를 검증한다. 7인치 통합 전에는 기존 코드와 공개 계약을 대조하고, 통합 후에는 두 보드에서 동작을 검증한다.
- 화면과 정책은 `apps/` 또는 `samples/`, 재사용 가능한 계약과 구현은 `modules/`에 둔다. `hosts/windows/`와 `hosts/hmi/`는 선택 프로필을 조립하고, `platform/`은 호스트별 I/O를 구현한다. 물리 장치 구동과 공개 Board API의 책임은 `boards/jc8012p4a1/`에 둔다.
- 기존 `main` 및 `sample-suite` 프로필과 `profiles/registry.json`, 각 `profile.json`, `page_registry.json`의 소스·설정·자산 선택 방식을 이식 기준으로 삼는다. 프로젝트 코드와 빌드 진입점은 후속 이식 작업에서 도입한다. 스킬에 적힌 명령은 해당 도구와 프로필이 생긴 뒤 적용한다.
- LCD·터치와 주변장치 차이는 [하드웨어 참고자료](_doc/README.md)의 사양서, 회로도, BSP 예제에서 확인하고, 개발 계획은 [`_plan/`](_plan/README.md)에 둔다.
- ESP32-P4 드라이버와 주변장치를 구현할 때 [ESP-IDF 공식 자료 활용 스킬](.agents/skills/esp-idf-reference/SKILL.md)을 적용한다. 외부 구현이나 문서에 근거한 코드는 해당 위치의 주석에 버전이 고정된 GitHub 링크와 참고한 동작을 기록한다.
- Windows 소스나 빌드 입력을 바꿨으면 영향받은 프로필을 `.\tools\project.bat build --host windows --profile <id>`로 빌드한 뒤 같은 프로필에 `check`를 실행한다. HMI 빌드 범위와 실기기 확인은 아래 검증 스킬을 따른다.
- 사용자용 BAT는 같은 작업을 하는 `tools/project.bat` 명령을 제공한다. 메뉴가 있는 BAT는 사용자가 선택을 마치면 다음에 바로 쓸 BAT 명령과 같은 대상과 옵션을 지정한 `tools/project.bat` 명령을 함께 표시한다. 여러 대상을 처리하면 프로젝트 명령을 실행 순서대로 안내한다.
- 자동 작업은 펌웨어 업로드·플래시와 실제 USB 자산 전송 등 연결된 장치에 쓰는 작업을 실행하지 않는다. 빌드와 로컬 검증은 수행하고 실기기 확인 절차는 사용자에게 안내한다.

## 작업별 스킬

공유 스킬의 원본은 `.agents/skills/`다. 아래 목록에서 현재 작업에 해당하는 `SKILL.md`를 열어 적용한다. 스킬 이름을 요청받았을 때도 같은 파일을 사용한다.

| 작업 | 스킬 |
| --- | --- |
| Board 공개 API, 내부 드라이버, LvglPort | [board-boundary-guard](.agents/skills/board-boundary-guard/SKILL.md) |
| C/C++의 책임, 수명, 소유권 주석 | [c-cpp-korean-comments](.agents/skills/c-cpp-korean-comments/SKILL.md) |
| 모듈 책임과 프로필·호스트 조립 | [change-isolated-composition](.agents/skills/change-isolated-composition/SKILL.md) |
| 변경 범위에 맞는 빌드·테스트 | [change-scoped-verification](.agents/skills/change-scoped-verification/SKILL.md) |
| Windows/HMI 공통 UI와 플랫폼 어댑터 | [cross-platform-ui-development](.agents/skills/cross-platform-ui-development/SKILL.md) |
| 저장소에 개발 계획 작성 | [development-plan-writer](.agents/skills/development-plan-writer/SKILL.md) |
| 임베디드 메모리, 버퍼, 수명 | [embedded-memory-safety](.agents/skills/embedded-memory-safety/SKILL.md) |
| ESP32-P4 드라이버·주변장치의 공식 예제, API 검토 및 출처 기록 | [esp-idf-reference](.agents/skills/esp-idf-reference/SKILL.md) |
| 폰트 생성과 런타임 폰트 | [font-management-guide](.agents/skills/font-management-guide/SKILL.md) |
| LVGL 줄바꿈·행간·잘림 | [lvgl-multiline-text-layout](.agents/skills/lvgl-multiline-text-layout/SKILL.md) |
| 컴파일과 실기기 작업의 경계 | [no-direct-upload](.agents/skills/no-direct-upload/SKILL.md) |
| 여러 단계의 계획과 검증 기준 | [phase-gated-development](.agents/skills/phase-gated-development/SKILL.md) |
| UTF-8, 사용자 입력과 다중 폰트 렌더링 | [text-processing-guide](.agents/skills/text-processing-guide/SKILL.md) |
| UI 문구와 locale 카탈로그 | [ui-text-policy](.agents/skills/ui-text-policy/SKILL.md) |
| 저장소 문서와 계획의 경로 표기 | [use-relative-paths](.agents/skills/use-relative-paths/SKILL.md) |
| Windows의 PlatformIO native 진단 | [windows-native-gpp-test](.agents/skills/windows-native-gpp-test/SKILL.md) |

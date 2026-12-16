# 샘플 공통 모달·키보드 사용 기준

작성일 2026-12-16 · `sample-suite` · 현황 점검 완료

샘플과 제품 앱의 새 화면은 `modules/ui`의 공통 모달과 가상 키보드를 사용한다. 입력 모달의 크기와 키보드 디자인은 같은 모듈에서 관리하며, Wi-Fi 설정과 MQTT 브로커 설정을 적용 예로 삼는다. [공통 UI API](../../modules/ui/include/hmi/ui/components.hpp) · [가상 키보드 API](../../modules/ui/include/hmi/ui/virtual_keyboard.hpp) · [앱 공통 코드 분리 계획](20261215_001_SampleReuseBoundaries.md)

## 현재 샘플 점검

`sample-suite`에 등록된 13개 화면의 앱 UI 소스에서 모달 배경과 패널, 확인 대화상자, 키보드 생성 경로를 점검했다. 아래 6개 화면은 공통 구현을 사용하며, 나머지 7개 화면에서는 모달이나 가상 키보드 생성 경로가 발견되지 않았다. [페이지 등록부](../../samples/suite/page_registry.json)

| 화면 | 용도 | 공통 구현 |
| --- | --- | --- |
| `wifi` | Wi-Fi 설정, 연결 진행 표시 | 전체 화면 모달 배경, 공통 입력 패널과 진행 패널, `VirtualKeyboard` |
| `mqtt-data` | 브로커 주소·포트·토픽 입력 | 전체 화면 모달 배경, 공통 입력 패널, `VirtualKeyboard` |
| `text-input` | 페이지 내 입력, 입력 결과 검토 | `VirtualKeyboard`, 전체 화면 모달 배경과 공통 검토 패널 |
| `ui-basics` | 조작 확인 예제 | `show_confirmation` |
| `wifi-ap-web` | AP 웹 제어 종료 확인 | `show_confirmation` |
| `camera-gallery` | 사진 삭제 확인 | `show_confirmation` |

## Windows 시뮬레이터 검증 결과

두 해상도에서 Wi-Fi 수동 설정과 MQTT 브로커 설정을 실제 Windows 창에 각각 열었다. 처음 비교할 때 MQTT 숫자 키가 7인치에서 1px 높았으므로, 두 화면이 공통 입력 패널의 본문 높이와 키보드 높이 계산을 함께 사용하도록 수정했다.

| 시뮬레이터 | 두 모달의 패널 크기 | 두 키보드의 숫자 키 크기 |
| --- | --- | --- |
| 7인치 (1024×600) | 960×560px | 86×46px |
| 10.1인치 (1280×800) | 960×620px | 86×58px |

숫자·문자행의 배치와 키 위치가 일치하고, 전체 화면이 어두워지며 키와 버튼의 잘림이 없었다. 모달이 열린 상태에서 뒤로 가기, 테마, 언어와 Wi-Fi 검색 갱신을 누르면 동작하지 않았다. 모달을 닫은 뒤에는 Dashboard로 이동할 수 있었다. Wi-Fi의 `KO/EN`과 MQTT의 `Connect` 등 화면별 기능 키는 각 입력 정책을 따른다.

Windows에서 실행할 때는 `./tools/project.bat run --host windows --profile sample-suite --board <id>`를 사용한다. 프로젝트 명령이 실행 프로세스의 PATH에 Windows 도구 경로를 넣어 MinGW 런타임 DLL을 찾을 수 있게 한다.

## 새 화면 구현 기준

- 확인·취소는 `show_confirmation`을 사용한다. 연결 진행이나 입력 결과처럼 본문 구성이 필요한 대화상자는 `create_modal_scrim`과 `create_modal_panel`로 조립한다. 공통 모달 배경은 상단 바와 하단 안내를 포함한 전체 화면을 덮고 뒤쪽 화면의 입력을 차단한다.
- 가상 키보드가 포함된 모달은 `create_modal_scrim`, `create_input_modal_panel`, `style_input_focus`와 `VirtualKeyboard`를 사용한다. 페이지에 키보드를 배치할 때도 `VirtualKeyboard`를 사용한다. 키 배열과 입력 모드는 `modules/text`의 공통 정의를 따르고 키 크기, 간격, 테마 스타일은 `modules/ui`에서 관리한다. [키 배열 구현](../../modules/text/src/keyboard_layout.cpp)
- 페이지는 입력 항목, 문구, 입력 모드 선택, 검증 및 확인·취소 동작을 담당한다. 페이지에서 `lv_msgbox_create`, `lv_keyboard_create`, `lv_btnmatrix_create`를 직접 사용하거나 모달 배경과 키 배열을 별도로 만들지 않는다. 기존 API로 지원하기 어려운 새 모달 유형은 `modules/ui`에 추가하고 모듈을 사용하는 화면에서 검증한다.
- 새 화면의 계획과 리뷰에서 사용한 공통 API와 두 화면 크기의 검증 결과를 확인한다. Windows와 HMI는 같은 화면 코드를 사용한다.

## 자동 검증 체크리스트

- [x] 등록된 13개 화면과 모달·키보드 호출 위치를 대조했다. 모달이나 키보드를 사용하는 6개 화면에서 공통 API를 확인했다.
- [x] `rg -n 'lv_(keyboard|btnmatrix|msgbox)_' samples/suite -g '*.cpp' -g '*.hpp' -g '!**/generated/**' -g '!**/tests/**'`로 현재 샘플 소스의 직접 호출이 없음을 확인했다.
- [ ] 새 화면에서 같은 검색을 실행하고 화면별 모달 배경과 키 배열이 중복되지 않았는지 리뷰한다. 공통 수정이 있으면 기존 호출 화면의 동작도 검증한다.
- [ ] 새 화면이나 공통 UI를 변경하면 `./tools/project.bat build --host windows --profile sample-suite` 다음에 `./tools/project.bat check --host windows --profile sample-suite`를 실행한다. HMI 빌드가 필요한 변경은 `./tools/project.bat build --host hmi --profile sample-suite --board <id>`로 `jc1060p470c`와 `jc8012p4a1`을 확인한다.

## 수동 검증 체크리스트

- [ ] 새 화면을 Windows에서 `./tools/project.bat run --host windows --profile sample-suite --board <id>`로 7인치(1024×600)와 10.1인치(1280×800) 크기에서 연다. 라이트·다크 테마에서 모달 배경이 화면 전체를 덮고, 뒤쪽 버튼이 눌리지 않으며, 키보드와 확인·취소 버튼이 잘리지 않는지 확인한다.
- [ ] 입력 모달을 추가하거나 공통 입력 동작을 바꾸면 입력란 전환, 키 입력, 취소 후 재진입을 확인한다. 실기기 검증 대상이면 두 보드에서 터치로 같은 동작을 확인한다.

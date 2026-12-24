# 개발 계획

7인치 JC1060P470C Board 패키지를 후속으로 이 저장소에 통합한다는 전제로 샘플을 개발한다. 7인치·10.1인치 실기기와 Windows 시뮬레이터는 동일한 앱·UI 코드를 사용하고, 플랫폼별 I/O와 보드 드라이버는 각각 `platform/`과 `boards/`에서 관리한다.

계획은 `_plan/YYYY-MM/YYYYMMDD_NNN_Title.md`에 작성한다. 계획을 세울 때 7인치 구현의 재사용 범위와 10인치 보드의 초기화·화면 회전·터치 좌표·주변장치 차이를 확인하고, Windows 빌드·실행 검증과 실기기 검증 항목을 기록한다.

[계획 작성 스킬](../.agents/skills/development-plan-writer/SKILL.md) · [하드웨어 참고자료](../_doc/README.md)

## 계획 목록

- [첫 샘플 및 빌드 기반](2026-12/20261208_001_Jc8012p4a1SampleBootstrap.md)
- [샘플 우선 이식 로드맵](2026-12/20261208_002_SampleSuitePortRoadmap.md)
- [JC8012P4A1 V3 Board 패키지 이식](2026-12/20261208_003_Jc8012p4a1BoardPackagePort.md)
- [샘플 공통 라이트·다크 테마 전환](2026-12/20261209_001_SampleSuiteLightDarkTheme.md)
- [3단계 첫 샘플 화면과 음량](2026-12/20261209_002_DisplayAudioPort.md)
- [10.1인치 Wi-Fi 스테이션 이식](2026-12/20261209_003_WifiStationPort.md)
- [10.1인치 SD 저장소 이식](2026-12/20261209_004_SdStoragePort.md)
- [10.1인치 날짜·시각 이식](2026-12/20261210_001_DateTimePort.md)
- [10.1인치 WAV 소리 이식](2026-12/20261210_002_WavSoundsPort.md)
- [10.1인치 Wi-Fi AP 웹 제어 이식](2026-12/20261210_003_WifiApWebPort.md)
- [10.1인치 화면 절전 이식](2026-12/20261211_001_PowerSavingPort.md)
- [10.1인치 카메라·갤러리 이식](2026-12/20261211_002_CameraGalleryPort.md)
- [샘플 검증 코드와 앱 공통 코드 분리](2026-12/20261215_001_SampleReuseBoundaries.md)
- [7인치·10.1인치 공통 앱과 보드별 빌드](2026-12/20261215_002_DualBoardBuild.md)
- [JC1060P470C 7인치 실기기용 sample-suite 통합](2026-12/20261215_003_Jc1060p470cSampleSuiteIntegration.md)
- [JC1060P470C USB·SD 복구와 터치 응답 보강](2026-12/20261215_004_Jc1060p470cReliabilityFollowup.md)
- [공통 포트 동작 계약 정리](2026-12/20261215_005_SharedPortContracts.md)
- [공통 MQTT 레이어 구축과 `mqtt-data` 검증](2026-12/20261216_001_MqttDataPort.md)
- [샘플 공통 모달·키보드 사용 기준](2026-12/20261216_002_SharedModalKeyboard.md)
- [샘플 Material Design 3 적용과 공통 UI 라이브러리](2026-12/20261216_003_Material3SharedUi.md)
- [Samples Material 3 컴포넌트 전수 조사와 수정 계획](2026-12/20261216_004_Material3ComponentAudit.md)
- [7인치·10.1인치 공통 GO 앱 기반과 이식 계획](2026-12/20261216_005_PolylinkAppFoundation.md)
- [GO API 키 직접 입력과 카메라 QR 등록](2026-12/20261217_001_GoAccountKeyEntry.md)
- [GO 펌웨어 버전 관리와 OTA 업데이트](2026-12/20261221_001_GoFirmwareVersionAndOta.md)

# 개발 계획

7인치 HMI 앱을 10.1인치 JC8012P4A1 보드로 이식한다. Windows 시뮬레이터와 실기기는 같은 앱·UI 코드를 사용하고, 플랫폼별 I/O와 보드 드라이버는 각각 `platform/`과 `boards/`에서 관리하는 구조를 유지한다.

계획은 `_plan/YYYY-MM/YYYYMMDD_NNN_Title.md`에 작성한다. 계획을 세울 때 7인치 구현의 재사용 범위와 10인치 보드의 초기화·화면 회전·터치 좌표·주변장치 차이를 확인하고, Windows 빌드·실행 검증과 실기기 검증 항목을 기록한다.

[계획 작성 스킬](../.agents/skills/development-plan-writer/SKILL.md) · [하드웨어 참고자료](../_doc/README.md)

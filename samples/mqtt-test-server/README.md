# 로컬 MQTT 테스트 서버

Docker Compose로 Mosquitto 브로커와 Python MQTT 장비 시뮬레이터를 실행한다. 시뮬레이터는 MQTT 3.1.1로 연결해 1초마다 순번이 담긴 텔레메트리를 발행하고, 명령 토픽으로 받은 바이트를 응답 토픽으로 그대로 돌려준다. 발행은 QoS 0, `retain=false`다. `command`와 `reply`는 테스트용 토픽 이름이며, 업무 명령의 형식과 실행은 각 앱이 맡는다.

## 실행과 자동 테스트

저장소 루트에서 PowerShell로 실행한다.

```powershell
.\samples\mqtt-test-server\test.ps1
```

브로커와 장비를 빌드·기동한 뒤, 별도 Python 클라이언트로 연속 텔레메트리와 명령·응답을 검증한다. 응답의 빈 페이로드, 바이너리, 512바이트 페이로드가 원본과 같은지 확인한다. 이어서 브로커만 재시작하고, 같은 장비 프로세스가 재접속·재구독해 송수신을 재개하는지 검사한다. 실패하면 스크립트가 오류를 반환한다. `-SkipRestart`로 브로커 중단 없이 송수신 검사만 실행할 수 있다. 브로커와 장비는 테스트 후에도 실행된다.

```powershell
docker compose -f .\samples\mqtt-test-server\docker-compose.yml ps
docker compose -f .\samples\mqtt-test-server\docker-compose.yml logs broker device
docker compose -f .\samples\mqtt-test-server\docker-compose.yml down
```

## 접속과 토픽

Windows에서 브로커는 기본 `127.0.0.1:18883`에 열린다. Compose 네트워크 안에서는 `broker:1883`을 사용한다. 계정과 TLS 없이 접속하는 테스트 전용 브로커다.

| 기본 토픽 | 방향 | 동작 |
| --- | --- | --- |
| `hmi-test/device-01/telemetry` | 장비 → 클라이언트 | `device_id`와 증가하는 `seq`를 JSON으로 주기 발행한다. |
| `hmi-test/device-01/command` | 클라이언트 → 장비 | 임의 바이트를 장비로 보낸다. 테스트 명령은 `retain=false`로 발행한다. |
| `hmi-test/device-01/reply` | 장비 → 클라이언트 | 명령 토픽으로 받은 바이트를 변환 없이 발행한다. |

직접 확인하려면 한 터미널에서 구독하고 다른 터미널에서 메시지를 보낸다.

```powershell
docker compose -f .\samples\mqtt-test-server\docker-compose.yml exec broker mosquitto_sub -h broker -t 'hmi-test/device-01/reply' -v
docker compose -f .\samples\mqtt-test-server\docker-compose.yml exec broker mosquitto_pub -h broker -t 'hmi-test/device-01/command' -m 'sample-001'
```

`MQTT_HOST_PORT`로 호스트 포트를, `MQTT_DEVICE_ID`로 토픽의 장비 ID를, `MQTT_TELEMETRY_INTERVAL`로 발행 주기(초)를 지정할 수 있다. 실기기에서 확인할 때는 [`.env.samples`](.env.samples)의 `MQTT_BIND_ADDRESS`에 브로커 PC의 Wi-Fi IPv4를 설정하고 저장소 루트에서 실행한다. 보드의 **MQTT Data → Broker settings**에 같은 주소와 `MQTT_HOST_PORT`를 입력한다.

```powershell
docker compose --env-file .\samples\mqtt-test-server\.env.samples -f .\samples\mqtt-test-server\docker-compose.yml up -d --wait broker device
```

PC에서만 사용하려면 `MQTT_BIND_ADDRESS` 환경 변수 설정을 해제하고 `--env-file` 없이 다시 기동한다. 기본 바인딩은 `127.0.0.1:18883`이다.

## Windows C++ 어댑터와 `mqtt-data`

```powershell
.\tools\project.bat build --host windows --profile sample-suite
.\.venv\Scripts\python.exe -B .\samples\mqtt-test-server\test_windows_adapter.py
```

C++ 테스트는 텔레메트리를 구독하고 시험 명령을 발행해 응답의 바이트를 대조한다. 브로커를 중지해 끊김 상태와 오프라인 발행 거절을 확인한 뒤 같은 C++ 클라이언트에서 재연결·재구독과 송수신을 다시 검사한다. Docker 밖의 브로커와 장비 시뮬레이터에도 `--external --host <LAN-IP-또는-DNS> --port <포트>`로 송수신 테스트를 실행할 수 있다. 이 모드는 원격 브로커를 재시작하지 않는다.

Windows 시뮬레이터의 **MQTT Data → Broker settings**에서 주소 `127.0.0.1`, 포트 `18883`을 입력하고 **Connect**를 누른다. 같은 화면에서 구독 필터와 발행 토픽을 변경할 수 있다. 빈 발행 토픽은 발행 기능을 숨긴다. 다른 PC의 브로커에는 그 PC의 IP 또는 DNS 이름과 MQTT 포트를 입력한다. Dashboard에 있는 동안에도 연결은 계속된다. 같은 설정 화면은 두 HMI 보드에도 제공된다. HMI에서 Docker 브로커에 접속할 때는 브로커 PC의 LAN 주소를 사용한다.

**Connect**를 누르면 모달에서 연결과 구독을 확인한다. 브로커가 구독을 승인하면 네 값을 함께 저장하고 모달을 닫는다. 연결 실패나 시간 초과 시 오류와 입력값을 모달에 남긴다. Windows는 사용자별 레지스트리 `HKCU\Software\HmiSample\sample-suite`의 `mqtt_cfg`를, 두 HMI는 프로필 NVS의 `mqtt_cfg`를 사용한다. 다음 실행에서 MQTT 화면을 열면 저장한 값으로 연결을 시도한다.

환경 변수는 저장 값이 없는 첫 실행의 기본값으로 사용할 수 있다. 토픽은 `HMI_MQTT_SUBSCRIBE_TOPIC`, `HMI_MQTT_PUBLISH_TOPIC`, 계정은 `HMI_MQTT_USERNAME`, `HMI_MQTT_PASSWORD`로 지정한다. 계정 설정은 같은 브로커 주소와 포트에 적용한다.

```powershell
$env:HMI_MQTT_HOST = '127.0.0.1'
$env:HMI_MQTT_PORT = '18883'
.\tools\project.bat run --host windows --profile sample-suite
```

7인치·10.1인치 펌웨어의 초기 주소, 토픽 또는 계정은 [`mqtt_data_settings.example.hpp`](../suite/pages/mqtt_data/mqtt_data_settings.example.hpp)를 같은 폴더의 `mqtt_data_settings.local.hpp`로 복사해 설정할 수 있다. 보드와 브로커가 서로 접근할 수 있는 네트워크에 연결돼 있어야 하며, Docker 브로커는 해당 LAN 인터페이스에 바인딩해야 한다.

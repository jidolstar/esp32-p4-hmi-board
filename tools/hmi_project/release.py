"""Interactive GO firmware release. Only the browser holds the admin login."""
from __future__ import annotations

import hashlib
import http.client
import json
import re
import secrets
import sys
import time
import webbrowser
from pathlib import Path

from .commands import build_go_release
from .generate import release_identity

SERVERS = {"production": "go-secure.polylink.co.kr", "dev": "ewave-go-admin.appabest.com"}
API = "/api/admin/hmi/cli/"
POLL_SECONDS = 3
TIMEOUT_SECONDS = 120


class ReleaseError(Exception):
    pass


class ReleaseClient:
    def __init__(self, server):
        self.host = SERVERS[server]
        self.secret = ""

    def request(self, method, action, body=None, content_type="application/json"):
        headers = {"Accept": "application/json"}
        if self.secret:
            headers["Authorization"] = "Bearer " + self.secret
        if body is not None:
            headers["Content-Type"] = content_type
            if isinstance(body, dict):
                body = json.dumps(body).encode()
        connection = http.client.HTTPSConnection(self.host, timeout=TIMEOUT_SECONDS)
        try:
            connection.request(method, API + action, body, headers)
            response = connection.getresponse()
            if response.status == 404 and action == "start":
                raise ReleaseError(
                    f"{self.host}{API}start HTTP 404 - 릴리스 연결 API를 찾을 수 없습니다. "
                    "빌드와 등록은 시작되지 않았습니다. 서버 배포 전 로컬 빌드는 .\\go_release.bat --local 로 실행하세요."
                )
            if response.status != 200:
                reason = {
                    401: "승인이 만료되었거나 로그아웃되었습니다.",
                    404: "서버의 릴리스 CLI 배포 여부를 확인하세요.",
                    409: "버전 충돌 또는 이미 처리된 요청입니다. 관리자에서 상태를 확인하세요.",
                    413: "서버의 파일 업로드 한도를 확인하세요.",
                    422: "버전, 변경 이력 또는 보드 이미지 검증에 실패했습니다.",
                    429: "요청이 많습니다. 잠시 후 다시 시도하세요.",
                }.get(response.status, "관리자 서버 응답을 확인하세요.")
                raise ReleaseError(f"{action} HTTP {response.status} - {reason}")
            result = json.loads(response.read())
            if not isinstance(result, dict) or result.get("success") is not True or not isinstance(result.get("data"), dict):
                raise ReleaseError("관리자 응답 형식이 올바르지 않습니다.")
            return result["data"]
        finally:
            connection.close()

    def connect(self):
        pair = self.request("POST", "start")
        self.secret = pair["secret"]
        if not re.fullmatch("[a-f0-9]{64}", self.secret) or not re.fullmatch("[A-F0-9]{10}", pair["code"]):
            self.secret = ""
            raise ReleaseError("연결 정보 오류")
        deadline = time.monotonic() + pair["expires_in"]
        url = f"https://{self.host}/login#release-cli"
        print(f"관리자 로그인 후 연결 코드를 입력하세요. {url}")
        print(f"연결 코드  {pair['code']}  ({pair['expires_in']}초 이내, 공유 금지)", flush=True)
        try:
            webbrowser.open(url)
        except (webbrowser.Error, OSError):
            print("위 주소를 브라우저에서 직접 열어 주세요.")
        while time.monotonic() < deadline:
            status = self.request("GET", "status")
            if status["pending"] is False:
                return status
            time.sleep(POLL_SECONDS)
        raise ReleaseError("연결 시간이 만료되었습니다.")

    def stage(self, package: Path, version: str, notes: str, boards):
        manifest = json.loads((package / "release.json").read_text(encoding="utf-8"))
        if manifest.get("profile") != "go" or manifest.get("version") != version:
            raise ReleaseError("패키지와 서버의 다음 버전이 다릅니다. 새 버전으로 빌드하세요.")
        boundary = secrets.token_hex(24)
        parts = []

        def add(name, data, filename=None):
            header = f'--{boundary}\r\nContent-Disposition: form-data; name="{name}"'
            if filename:
                header += f'; filename="{filename}"\r\nContent-Type: application/octet-stream'
            parts.extend([(header + "\r\n\r\n").encode(), data, b"\r\n"])

        add("version", version.encode())
        add("changelog", notes.encode())
        expected = {}
        for item in manifest["artifacts"]:
            board = item["board"]
            filename = f"go-{board}-{version}.bin"
            if board not in boards or item["file"] != filename or board in expected:
                raise ReleaseError("릴리스 파일 목록이 변경되었습니다.")
            image = (package / filename).read_bytes()
            if not image.startswith(b"\xe9") or release_identity("go", version, board).encode() not in image:
                raise ReleaseError(f"{board} 이미지의 보드 또는 버전 표시가 일치하지 않습니다.")
            expected[board] = {"size": len(image), "sha256": hashlib.sha256(image).hexdigest()}
            if any(item[k] != v for k, v in expected[board].items()):
                raise ReleaseError("빌드 후 이미지가 변경되었습니다.")
            add(f"images[{board}]", image, filename)
        if set(expected) != set(boards):
            raise ReleaseError("보드 이미지 누락")
        parts.append(f"--{boundary}--\r\n".encode())
        reply = self.request("POST", "stage", b"".join(parts), f"multipart/form-data; boundary={boundary}")
        actual = {r["board"]: r["artifacts"]["ota"] for r in reply["releases"] if r["version"] == version}
        if reply["version"] != version or len(reply["releases"]) != len(expected) or actual != expected:
            raise ReleaseError("등록 결과가 로컬 이미지와 달라 게시하지 않았습니다.")


def read_notes(limit):
    while True:
        print(f"변경 이력 (최대 {limit}자). 여러 줄 입력 후 마침표(.) 한 줄로 마칩니다. 생략하려면 바로 . 입력")
        notes = "\n".join(iter(lambda: input("> "), ".")).strip()
        if len(notes) <= limit:
            return notes
        print("글자 수를 줄여 다시 입력하세요.")


def run_release(root, registry, args):
    if args.version is not None or args.local:
        return build_go_release(root, registry, args.version)[0]
    server = args.server or "production"
    client = ReleaseClient(server)
    print(f"GO HMI 릴리스 대상  https://{client.host}/hmi-firmware", flush=True)
    options = f' --package "{args.package}"' if args.package is not None else ""
    print(f"실행 명령  .\\go_release.bat --server {server}{options}")
    print(f"동일 명령  .\\tools\\project.bat go-release --server {server}{options}")
    print("관리자 승인 후 두 이미지를 자동 등록합니다. 게시 여부는 등록 후 선택합니다.", flush=True)
    try:
        status = client.connect()
        boards = registry.get("go").hmi_boards
        if set(status["boards"]) != set(boards):
            raise ReleaseError("서버와 로컬의 보드 목록이 다릅니다.")
        version = status["version"]
        if not isinstance(version, str) or not re.fullmatch(r"[1-9][0-9]{0,4}(?:\.(?:0|[1-9][0-9]{0,4})){2}", version):
            raise ReleaseError("서버가 유효한 다음 버전을 반환하지 않았습니다.")
        print(f"서버에서 승인한 다음 버전  {version}")
        package = args.package
        if package is None:
            notes = read_notes(status["max_changelog_chars"])
            code, package = build_go_release(root, registry, version, notes)
            if code:
                return code
        else:
            manifest = json.loads((package / "release.json").read_text(encoding="utf-8"))
            notes = manifest.get("changelog", "")
            if not isinstance(notes, str) or len(notes) > status["max_changelog_chars"]:
                raise ReleaseError("저장된 변경 이력을 확인하세요.")
            print(f"기존 패키지 사용  {package}")
        print(f"{client.host}  {version}\n{notes or '(변경 이력 없음)'}")
        print("두 보드 이미지를 서버에 업로드합니다.", flush=True)
        client.stage(package, version, notes, boards)
        print(f"{version} 서버 등록 완료. 두 이미지의 크기와 SHA-256이 일치합니다.")
        print(f"릴리스 목록  https://{client.host}/hmi-firmware")
        if input(f"{version}을 지금 게시할까요? [y/N] ").strip().lower() not in ("y", "yes"):
            print(f"{version}은 서버에 등록된 상태입니다. 나중에 관리자 화면에서 게시할 수 있습니다.")
            return 0
        if client.request("POST", "publish", {"version": version})["version"] != version:
            raise ReleaseError("게시 버전 응답이 일치하지 않습니다.")
        client.secret = ""  # 게시 성공 시 서버가 연결을 폐기한다.
        print(f"{version} 게시 완료")
        return 0
    except (KeyboardInterrupt, EOFError):
        print("\n작업을 중단했습니다. 전송 중이었다면 관리자에서 상태를 확인하세요.")
        return 130
    except (ReleaseError, OSError, http.client.HTTPException, ValueError, KeyError, TypeError) as error:
        print(f"릴리스 실패 - {error}", file=sys.stderr)
        if client.secret:
            print(f"재시도 전에 https://{client.host}/hmi-firmware 에서 등록 상태를 확인하세요.", file=sys.stderr)
        return 1
    finally:
        if client.secret:
            try:
                client.request("DELETE", "session")
            except (ReleaseError, OSError, http.client.HTTPException, ValueError, KeyboardInterrupt):
                print("연결 종료를 확인하지 못했습니다. 세션은 자동 만료됩니다.", file=sys.stderr)

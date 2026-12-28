import hashlib
import json
import tempfile
import unittest
from argparse import Namespace
from email.parser import BytesParser
from email.policy import default
from pathlib import Path
from unittest.mock import patch

from tools.hmi_project import release
from tools.hmi_project.manifest import load_registry

ROOT = Path(__file__).resolve().parents[2]


class ReleaseTest(unittest.TestCase):
    def setUp(self):
        self.registry = load_registry(ROOT)
        self.boards = self.registry.get("go").hmi_boards
        self.args = Namespace(local=False, server=None, version=None, package=None)
        self.version = "1.0.14"
        self.notes = "첫 줄\n둘째 줄"
        self.images = {board: b"\xe9" + f"HMI_RELEASE|go|{self.version}|{board}|".encode() + b"\r\n\x00" for board in self.boards}
        self.calls = []
        self.bad_hash = False
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.package = Path(tmp.name)

    def build(self, root, registry, version, notes):
        self.assertEqual((version, notes), (self.version, self.notes))
        artifacts = []
        for board, image in self.images.items():
            name = f"go-{board}-{version}.bin"
            (self.package / name).write_bytes(image)
            artifacts.append({"file": name, "board": board, "sha256": hashlib.sha256(image).hexdigest(),
                              "size": len(image)})
        (self.package / "release.json").write_text(json.dumps({"profile": "go", "version": version, "changelog": notes, "artifacts": artifacts}))
        return 0, self.package

    def respond(self, method, action, body=None, content_type=None):
        self.calls.append((method, action))
        if action == "start":
            return {"secret": "b" * 64, "code": "0123456789", "expires_in": 300}
        if action == "status":
            return {"pending": False, "version": self.version, "max_changelog_chars": 10000, "boards": self.boards}
        if action == "stage":
            message = BytesParser(policy=default).parsebytes(f"Content-Type: {content_type}\r\n\r\n".encode() + body)
            fields = {p.get_param("name", header="content-disposition"): p.get_payload(decode=True)
                      for p in message.iter_parts()}
            self.assertEqual(fields["version"].decode(), self.version)
            self.assertEqual(fields["changelog"].decode(), self.notes)
            rows = []
            for board, image in self.images.items():
                self.assertEqual(fields[f"images[{board}]"], image)
                ota = {"size": len(image), "sha256": "invalid" if self.bad_hash else hashlib.sha256(image).hexdigest()}
                rows.append({"version": self.version, "board": board, "artifacts": {"ota": ota}})
            return {"version": self.version, "releases": rows}
        if action == "publish":
            self.assertEqual(body, {"version": self.version})
            return body
        self.assertEqual(action, "session")
        return {"closed": True}

    def execute(self, answers):
        with patch.object(release.ReleaseClient, "request", side_effect=self.respond), \
             patch.object(release.webbrowser, "open") as browser, \
             patch.object(release, "build_go_release", side_effect=self.build), \
             patch("builtins.input", side_effect=[*self.notes.splitlines(), ".", *answers]), patch("builtins.print"):
            result = release.run_release(ROOT, self.registry, self.args)
            browser.assert_called_once_with("https://go-secure.polylink.co.kr/login#release-cli")
            return result

    def test_missing_start_api_does_not_open_browser_or_build(self):
        with patch.object(release.http.client, "HTTPSConnection") as connection, \
             patch.object(release.webbrowser, "open") as browser, \
             patch.object(release, "build_go_release") as build, patch("builtins.print") as output:
            connection.return_value.getresponse.return_value.status = 404
            self.assertEqual(release.run_release(ROOT, self.registry, self.args), 1)
            browser.assert_not_called()
            build.assert_not_called()
            self.assertIn("/api/admin/hmi/cli/start HTTP 404", str(output.call_args))
            self.assertIn("--local", str(output.call_args))

    def test_publish(self):
        self.assertEqual(self.execute(["y"]), 0)
        self.assertEqual(self.calls, [("POST", "start"), ("GET", "status"), ("POST", "stage"), ("POST", "publish")])

    def test_default_keeps_uploaded_release(self):
        self.assertEqual(self.execute([""]), 0)
        self.assertEqual(self.calls[2:], [("POST", "stage"), ("DELETE", "session")])

    def test_resume_without_rebuilding_or_retyping_notes(self):
        self.build(ROOT, self.registry, self.version, self.notes)
        self.args.package = self.package
        with patch.object(release.ReleaseClient, "request", side_effect=self.respond), \
             patch.object(release.webbrowser, "open"), patch.object(release, "build_go_release") as build, \
             patch("builtins.input", return_value="N") as prompt, patch("builtins.print"):
            self.assertEqual(release.run_release(ROOT, self.registry, self.args), 0)
            build.assert_not_called()
            prompt.assert_called_once()
            self.assertIn("게시할까요", prompt.call_args.args[0])
            self.assertEqual(self.calls[2:], [("POST", "stage"), ("DELETE", "session")])

    def test_other_version_is_never_uploaded(self):
        self.build(ROOT, self.registry, self.version, self.notes)
        with self.assertRaises(release.ReleaseError):
            release.ReleaseClient("production").stage(self.package, "1.0.16", self.notes, self.boards)

    def test_stage_without_publication(self):
        self.assertEqual(self.execute(["N"]), 0)
        self.assertEqual(self.calls[2:], [("POST", "stage"), ("DELETE", "session")])

    def test_mismatch_stops_before_publication(self):
        self.bad_hash = True
        self.assertEqual(self.execute(["y"]), 1)
        self.assertNotIn(("POST", "publish"), self.calls)

    def test_local_build_never_connects(self):
        with patch.object(release, "build_go_release", return_value=(0, self.package)), \
             patch.object(release.ReleaseClient, "connect") as connect:
            self.args.version = self.version
            self.assertEqual(release.run_release(ROOT, self.registry, self.args), 0)
            self.args.version = None
            self.args.local = True
            self.assertEqual(release.run_release(ROOT, self.registry, self.args), 0)
            connect.assert_not_called()

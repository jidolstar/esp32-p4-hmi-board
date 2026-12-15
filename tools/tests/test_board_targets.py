import json
import tempfile
import unittest
from pathlib import Path

from tools.hmi_project.generate import check_generated_isolation, prepare_profile
from tools.hmi_project.manifest import ManifestError, load_registry


class BoardTargetTest(unittest.TestCase):
    def test_preparing_both_boards_preserves_their_inputs(self):
        root = Path(__file__).resolve().parents[2]
        registry = load_registry(root)
        profile = registry.get("sample-suite")
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp)
            legacy = output / "hmi/sample-suite"
            legacy.mkdir(parents=True)
            (legacy / "profile.ini").write_text("[env:hmi-sample-suite]\n", encoding="utf-8")

            seven = prepare_profile(root, registry, "hmi", profile.id,
                                    board_id="jc1060p470c", output_root=output)
            seven_ini = (seven / "profile.ini").read_bytes()
            ten = prepare_profile(root, registry, "hmi", profile.id, output_root=output)
            self.assertEqual(ten, output / "hmi/jc8012p4a1/sample-suite")
            self.assertEqual((seven / "profile.ini").read_bytes(), seven_ini)
            self.assertIn(b"[env:hmi-jc1060p470c-sample-suite]", seven_ini)
            self.assertNotIn(b"--wrap=hosted_sdio_init", seven_ini)
            self.assertIn(b"--wrap=hosted_sdio_init", (ten / "profile.ini").read_bytes())

            inputs = [json.loads((path / "resolved_profile.json").read_text(encoding="utf-8"))
                      for path in (seven, ten)]
            self.assertEqual(inputs[0]["pages"], inputs[1]["pages"])
            for resolved in inputs:
                self.assertTrue(all(path.startswith(f"boards/{resolved['board_id']}/")
                                    for path in resolved["source_groups"]["board"]))
            self.assertCountEqual(check_generated_isolation(root, registry, output_root=output),
                                  ("hmi/jc1060p470c/sample-suite", "hmi/jc8012p4a1/sample-suite"))
            with self.assertRaisesRegex(ManifestError, "unsupported-profile-board"):
                prepare_profile(root, registry, "hmi", profile.id,
                                board_id="unknown", output_root=output)

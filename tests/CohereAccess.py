"""Offline checks for gated downloads. No external account or MLX required."""
import runpy
import sys
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

worker = runpy.run_path(str(Path(__file__).resolve().parents[1] / "scripts/cohere_worker.py"))


class Denied(Exception):
    pass


class AccessTests(unittest.TestCase):
    def setUp(self):
        self.hub = Mock()
        self.hub.get_token.return_value = "fixture"
        errors = Mock(GatedRepoError=Denied, HfHubHTTPError=Denied)
        modules = patch.dict(sys.modules, {"huggingface_hub": self.hub, "huggingface_hub.errors": errors})
        modules.start()
        self.addCleanup(modules.stop)

    def test_denial(self):
        self.hub.get_hf_file_metadata.side_effect = Denied()
        with self.assertRaisesRegex(SystemExit, "denied model access"):
            worker["download"]("unused")
        self.hub.snapshot_download.assert_not_called()

    def test_prompt(self):
        self.hub.get_token.return_value = None
        with patch("sys.stdin.isatty", return_value=True), patch("getpass.getpass", return_value="temporary"):
            worker["download"]("unused")
        options = self.hub.snapshot_download.call_args.kwargs
        self.assertEqual(options["token"], "temporary")
        self.assertIn("assets/*", options["ignore_patterns"])

    def test_no_credentials(self):
        self.hub.get_token.return_value = None
        with patch("sys.stdin.isatty", return_value=False), self.assertRaisesRegex(SystemExit, "HF_TOKEN"):
            worker["download"]("unused")
        self.hub.snapshot_download.assert_not_called()


if __name__ == "__main__":
    unittest.main()

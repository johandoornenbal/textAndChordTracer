"""Exercise the actual helper protocol without Apple hardware or model weights."""
import runpy
import sys
from pathlib import Path
from types import SimpleNamespace
from array import array

worker = runpy.run_path(str(Path(__file__).resolve().parents[1] / "scripts/cohere_worker.py"))
sys.modules["numpy"] = SimpleNamespace(
    frombuffer=lambda data, dtype: SimpleNamespace(copy=lambda: array("f", data))
)


class Model:
    def generate(self, wave, sample_rate, language):
        assert len(wave) == 128000 and sample_rate == 16000
        assert wave[42] == 0.25
        text = {"en": "my song", "nl": "mijn lied"}[language]
        return SimpleNamespace(segments=[dict(start=1, end=3, text=text)])


worker["serve"](Model(), sys.stdin.buffer, sys.stdout.buffer)

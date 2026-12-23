"""Private, local speech worker. stdin carries 16 kHz mono float32 frames."""
import json
import os
import struct
import sys
from pathlib import Path

MODEL = "CohereLabs/cohere-transcribe-03-2026"


def transcribe(model, audio, language):
    import numpy as np
    wave = np.frombuffer(audio, dtype="<f4").copy()
    result = model.generate(wave, sample_rate=16000, language=language)
    segments = result.segments or [{"start": 0, "end": len(wave)/16000, "text": result.text}]
    return [{"start": float(s["start"]), "end": float(s["end"]), "text": s["text"]}
            for s in segments]


def serve(model, source, output):
    def send(value):
        data = json.dumps(value, allow_nan=False).encode()
        output.write(struct.pack("<I", len(data)) + data)
        output.flush()

    send({"ready": True})
    while True:
        header = source.read(6)
        if not header:
            return
        size, language = struct.unpack("<I2s", header)
        if size > 16000*4*60 or size % 4 or language not in (b"en", b"nl"):
            raise ValueError("Invalid audio frame")
        audio = source.read(size)
        if len(audio) != size:
            return
        send(transcribe(model, audio, language.decode()))


def main():
    # Keep library progress and native diagnostics out of the protocol.
    output = os.fdopen(os.dup(1), "wb")
    os.dup2(2, 1)
    install = sys.argv[1:] == ["--install"]
    if not install:
        os.environ["HF_HUB_OFFLINE"] = "1"
    os.environ["HF_HUB_DISABLE_TELEMETRY"] = "1"
    from mlx_audio.stt import load
    directory = Path(__file__).resolve().parent / "cohere-transcribe-03-2026"
    if install:
        from huggingface_hub import snapshot_download
        snapshot_download(MODEL, local_dir=directory)
    if not (directory / "config.json").is_file():
        raise FileNotFoundError("Run scripts/install-cohere-mac.sh first")
    model = load(str(directory))
    if install:
        # Exercise the actual inference and tokenisation path before opening the DAW.
        for language in ("en", "nl"):
            transcribe(model, bytes(16000 * 4 * 2), language)
        print("Cohere Transcribe loaded and tested in English and Dutch", file=sys.stderr)
    else:
        serve(model, sys.stdin.buffer, output)


if __name__ == "__main__":
    main()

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


def download(directory):
    from getpass import getpass
    from huggingface_hub import get_token, get_hf_file_metadata, hf_hub_url, snapshot_download
    from huggingface_hub.errors import GatedRepoError, HfHubHTTPError

    help_text = (
        f"Sign in at https://huggingface.co/{MODEL} and request or accept access.\n"
        "Once approved, create a read token at https://huggingface.co/settings/tokens "
        "using that same account."
    )
    token = get_token()
    if not token and sys.stdin.isatty():
        print(help_text, file=sys.stderr)
        token = getpass("Hugging Face read token (hidden, used once): ").strip()
    if not token:
        raise SystemExit(help_text + "\nRun the installer in Terminal or supply HF_TOKEN.")
    try:
        # Check a gated file before starting parallel downloads.
        get_hf_file_metadata(hf_hub_url(MODEL, "config.json"), token=token)
        snapshot_download(MODEL, local_dir=directory, token=token,
                          ignore_patterns=["assets/*", "*.png", "*.jpg", "*.md"])
    except HfHubHTTPError as exc:
        if isinstance(exc, GatedRepoError) or getattr(exc.response, "status_code", None) in (401, 403):
            raise SystemExit("Hugging Face denied model access.\n" + help_text +
                             "\nCheck HF_TOKEN or refresh your saved login with hf auth login.") from None
        raise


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
        download(directory)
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

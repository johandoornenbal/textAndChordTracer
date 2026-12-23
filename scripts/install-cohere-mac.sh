#!/usr/bin/env bash
set -euo pipefail
[[ "$(uname -s)" == Darwin && "$(uname -m)" == arm64 ]] || {
    echo 'Cohere via MLX requires a native Apple Silicon Mac.' >&2
    exit 1
}
root="$HOME/Library/Application Support/Doornenbal Audio/TextAndChordTracer/cohere"
python="${PYTHON:-python3}"
"$python" -c 'import sys; assert sys.version_info >= (3,11), "Use Python 3.11 or newer"'
mkdir -p "$root"
"$python" -m venv "$root/venv"
py="$root/venv/bin/python3"
"$py" -m pip install --upgrade pip
"$py" -m pip install 'mlx-audio[stt] @ git+https://github.com/Blaizzy/mlx-audio.git@6e451db9e3816ab96111404d11585641b97b0f5d' numpy huggingface_hub
cp "$(dirname "$0")/cohere_worker.py" "$root/cohere_worker.py"
"$py" -I "$root/cohere_worker.py" --install
echo 'In Text and Chord Tracer choose Speech model... > Cohere Transcribe.'

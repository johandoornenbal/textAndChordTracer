# Third-party provenance

- JUCE 8.0.12: `29396c22c93392d6738e021b83196283d6e4d850`,
  https://github.com/juce-framework/JUCE. JUCE is AGPLv3/commercial, independently
  of this wrapper's MIT license. The VST3 SDK notices bundled with JUCE apply.
- whisper.cpp v1.7.6: `a8d002cfd879315632a579e73f0148d06959de36`,
  https://github.com/ggml-org/whisper.cpp. MIT, including retained ggml notices.
  Fetched at configure time and linked statically. Mac builds embed Metal kernels.
- Whisper model download locations and SHA-1 checksums are pinned from that
  revision's `models/README.md`: tiny `bd577a113a864445d4c299885e0cb97d4ba92b5f`,
  base.en `137c40403d78fd54d454da0f9bd998f78703390c`,
  tiny.en `c78c86eb1a8faa21b369bcd33207cc90d64ae9df`,
  small.en `db8a495a91d927739e50b3fc1cc4c6b8f6c2d022`,
  base `465707469ff3a37a2b9b8d8f89f2f99de7299dac`,
  small `55356645c2b361a969dfd0ef2c5a50d530afd8d5`. Weights are separately
  downloaded from ggerganov/whisper.cpp on Hugging Face; OpenAI Whisper is MIT.
  The smoke test uses upstream `samples/jfk.wav`, not a user's recording.
- UI, scaling and installation conventions follow
  https://github.com/johandoornenbal/AirEq and the other Doornenbal Audio wrappers.
  Existing contributor notices are retained in LICENSE. New analysis, lead-sheet,
  document export and transcription-integration code are this project's MIT work.

No Airwindows DSP is used or changed. The tracer is an independent analysis tool,
not an official JUCE, Whisper, Microsoft Word or Google Docs product.

## Optional local Cohere engine

- [MLX Audio](https://github.com/Blaizzy/mlx-audio/tree/6e451db9e3816ab96111404d11585641b97b0f5d/mlx_audio/stt/models/cohere_asr) is installed separately by the Mac helper installer.
- [Cohere Transcribe](https://huggingface.co/CohereLabs/cohere-transcribe-03-2026) weights are downloaded separately. See the model card for its licence and usage terms.

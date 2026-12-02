# Video fixtures

The VP9 WebM files are unmodified FFmpeg FATE sample vectors:

- `vp90-2-02-size-64x64.webm`
  - Source: https://fate-suite.ffmpeg.org/vp9-test-vectors/vp90-2-02-size-64x64.webm
  - SHA-256: `108c5f1c4bcceb0318ee2887678ca2e92fea752db38ad9099eb236ce63ba60b3`
- `vp90-2-2pass-akiyo.webm`
  - Source: https://fate-suite.ffmpeg.org/vp9-test-vectors/vp90-2-2pass-akiyo.webm
  - SHA-256: `5e58a4ad6c3869d61840503bf4095214cc60e665fa410baa7a45eb3a22df39dc`

They are used only by `hbn_video_tests` for probe/decode/seek coverage.

`vp8_not_allowed.webm` is generated locally for the codec allowlist test:

- Command: `ffmpeg -f lavfi -i color=c=black:s=64x64:d=0.1 -c:v libvpx -an -y vp8_not_allowed.webm`
- SHA-256: `2ea1286e9ff7c8318fb70c9430332fc6b496f5f99420fe7d5d45138ac0d7620b`

`vp9_opus.webm` is generated locally for the VP9 + Opus decode and A/V sync tests:

- Command: `ffmpeg -f lavfi -i "color=c=black:s=64x64:r=25:d=1" -f lavfi -i "sine=frequency=440:sample_rate=48000:duration=1" -c:v libvpx-vp9 -b:v 40k -pix_fmt yuv420p -c:a libopus -b:a 32k -ac 2 -shortest -y vp9_opus.webm`
- SHA-256: `7045dd3eb85d5ab2563983e8b5cde49ad267cd35a8f06c0d51d0f509eb1a0b02`
# LuxMic

Turn a cheap microphone into a clean, polished voice in OBS Studio. One filter for Windows that does two things:

1. **Noise suppression.** Removes room and street noise with DPDFNet8, a neural speech model that runs on your CPU. Nothing is sent online.
2. **Voice polish**, tuned for a male voice: EQ presets, a de-esser for harsh S sounds, a compressor and a limiter.

## Install

1. Download `LuxMic-Windows.zip` from the [Releases](../../releases) page.
2. Right-click the zip, **Extract All**. Close OBS.
3. Double-click `install.bat` and say yes to the admin prompt.
4. In OBS: **Audio Mixer > gear next to your mic > Filters > + > LuxMic Noise Suppression + Voice Polish**.

To remove it, run `uninstall.bat`. Needs Windows 10/11 64-bit and OBS Studio 32.0 or newer. Set OBS to 48 kHz in **Settings > Audio** for best results. The files are unsigned, so Windows may show a warning once.

## Voice polish

| Setting | What it does |
| --- | --- |
| EQ preset | **Clean and Clear:** less mud, more clarity. **Podcast (warm, Rode style):** fuller, radio-like. **Boomy Voice Fix:** tames a boomy room or mic. **Flat:** no EQ. |
| EQ strength | 100% is the preset as designed. Lower it if it sounds too strong. |
| Cut low rumble | High-pass filter (70 to 100 Hz depending on preset). |
| De-esser | Lowers the S region (around 6.3 kHz) only while an S is too loud. Light, Medium or Strong (up to 4, 6 or 9 dB). |
| Compressor | Evens out loud and quiet parts. Gentle 2:1, Medium 3:1, Strong 4:1. |
| Limiter | Stops clipping (ceiling about -1 dBFS). |

Preset values:

- **Clean and Clear:** high-pass 80 Hz, -3 dB at 280 Hz, -2 dB at 500 Hz, +2.5 dB at 3.2 kHz, +1 dB above 10 kHz.
- **Podcast:** high-pass 70 Hz, +2.5 dB at 100 Hz, -3 dB at 300 Hz, -1.5 dB at 600 Hz, +2 dB at 3 kHz, +0.5 dB above 9 kHz.
- **Boomy Voice Fix:** high-pass 100 Hz, -3 dB at 140 Hz and 260 Hz, -2 dB at 450 Hz, +2.5 dB at 3.5 kHz.

These are starting points, not a measurement of your microphone. Use EQ strength to adjust to taste.

### Where the values come from

- Make Your Voice Sound Better - Vocal EQ Zones (In The Mix): https://www.youtube.com/watch?v=pjMCyLsRNig
- EQ and Compression for Podcast Vocals: https://www.youtube.com/watch?v=CUPtHj5c1No
- RODE voice EQ guide: https://rodecast.org/guides/voice-eq
- Jeff Pierson, EQ and compression: https://jeffapierson.com/journal_tools/training/08-audio-production/04-eq-and-compression.html
- Male vocal sibilance range and de-essing: https://audiospectra.net/mixing-male-vocals/ , https://audiospectra.net/vocal-de-essing/ , https://n-f.pro/blog/de-esser-einstellungen-vocals/
- Spoken voice chain: https://tunedmic.com/blog/radio-voice , https://podigy.co/blog/podcasters-eq

## Other settings

Model (DPDFNet8 best quality, DPDFNet2 lighter on CPU), suppression limit, mix, output gain and bypass work as in the original plugin. The filter adds about 50 ms of delay, and OBS keeps audio and video in sync. If your CPU cannot keep up, noise suppression pauses and your clean mic keeps passing through.

## Credits and license

LuxMic is based on [obs-dpdfnet](https://github.com/orienw/obs-dpdfnet) by orienw. The noise suppression engine is theirs. LuxMic adds the voice polish chain, the Windows installer and the packaging.

- Code: GPL-2.0-or-later (see `LICENSE`). Because of this license, LuxMic's source must stay available to anyone who gets the plugin.
- Models: [DPDFNet](https://github.com/Ceva-IP/DPDFNet) by Ceva, Apache-2.0.
- ONNX Runtime: MIT. KissFFT: BSD-3-Clause. More in `THIRD_PARTY.md` and `LICENSES/`.

## Build from source

See [BUILDING.md](BUILDING.md) (Windows build uses `scripts/build-windows-msvc.ps1`).

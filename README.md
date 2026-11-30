# LuxMic

Simple noise suppression for your microphone in OBS Studio (Windows). It removes room and street noise with DPDFNet, a neural speech model that runs on your CPU. Nothing is sent online.

## Install

1. Download `LuxMic-Windows.zip` from the [Releases](../../releases) page.
2. Right-click the zip, **Extract All**. Close OBS.
3. Double-click `install.bat` and say yes to the admin prompt.
4. In OBS: **Audio Mixer > gear next to your mic > Filters > + > LuxMic Noise Suppression**.

To remove it, run `uninstall.bat`. Needs Windows 10/11 64-bit and OBS Studio 32.0 or newer. Set OBS to 48 kHz in **Settings > Audio** for best results. The files are unsigned, so Windows may show a warning once.

## Use

- **ON / OFF** button: turns noise suppression on or off.
- **Strength:** Balanced (DPDFNet2, light on the CPU) or High quality (DPDFNet8, best quality, heavier).
- **Output gain:** volume after the noise suppression.

The filter adds about 50 ms of delay, and OBS keeps audio and video in sync. If your CPU cannot keep up, noise suppression pauses and your clean mic keeps passing through.

## Credits and license

LuxMic is based on [obs-dpdfnet](https://github.com/orienw/obs-dpdfnet) by orienw. The noise suppression engine is theirs. LuxMic adds a simplified ON/OFF interface, the Windows installer and the packaging.

- Code: GPL-2.0-or-later (see `LICENSE`). Because of this license, LuxMic's source must stay available to anyone who gets the plugin.
- Models: [DPDFNet](https://github.com/Ceva-IP/DPDFNet) by Ceva, Apache-2.0.
- ONNX Runtime: MIT. KissFFT: BSD-3-Clause. More in `THIRD_PARTY.md` and `LICENSES/`.

## Build from source

See [BUILDING.md](BUILDING.md) (Windows build uses `scripts/build-windows-msvc.ps1`).

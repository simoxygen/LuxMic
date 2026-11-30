# LuxMic

Noise suppression for your microphone in OBS Studio (Windows). Runs on your CPU, nothing is sent online.

## Install

Download `LuxMic-Setup.exe` from [Releases](../../releases), run it, click Next. Close OBS first.

In OBS: **Audio Mixer > gear next to your mic > Filters > + > LuxMic**.

- **Strength:** Balanced (light) or High quality (heavier).
- **Output gain:** volume after suppression.
- To bypass it, click the eye icon next to the filter.

Needs Windows 10/11 64-bit and OBS 32.0+. Unsigned, so Windows may warn once. Uninstall from Windows Settings > Apps.

## Credits

Based on [obs-dpdfnet](https://github.com/orienw/obs-dpdfnet) by orienw. Models: [DPDFNet](https://github.com/Ceva-IP/DPDFNet) by Ceva (Apache-2.0). Code: GPL-2.0-or-later (see `LICENSE`, `THIRD_PARTY.md`).

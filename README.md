<p align="center"><img src="assets/logo.svg" width="96" alt="LuxMic"></p>

# LuxMic

Noise suppression for your microphone in OBS Studio (Windows). Runs on your CPU, nothing is sent online.

## Install

Download `LuxMic-Setup.exe` from [Releases](../../releases), run it, click Next. Close OBS first.

In OBS: **Audio Mixer > gear next to your mic > Filters > + > LuxMic**.

- **Strength:** pick a model. The list goes from lightest to heaviest. 16 kHz models use less CPU but only keep voice up to 8 kHz. 48 kHz models keep the full range.
- **Voice tone:** a light dynamic-mic style polish: tighter low end, a bit of warmth and presence, softer top. Choose "Off (raw sound)" for untouched audio.
- **De-esser:** Off, Light, Medium or High. Softens sharp S sounds only when they get harsh, so normal speech is left alone. On by default at Medium.
- **Output gain:** volume after suppression.
- To bypass it, click the eye icon next to the filter.
- LuxMic asks Windows to keep OBS's audio thread at audio priority, so your voice is less likely to cut out when the PC is busy. If the CPU is fully maxed, LuxMic pauses noise suppression and passes your voice through instead of stuttering, then retries.

Needs Windows 10/11 64-bit and OBS 32.0+. Unsigned, so Windows may warn once. Uninstall from Windows Settings > Apps.

## Credits

Based on [obs-dpdfnet](https://github.com/orienw/obs-dpdfnet) by orienw. Models: [DPDFNet](https://github.com/Ceva-IP/DPDFNet) by Ceva (Apache-2.0). Code: GPL-2.0-or-later (see `LICENSE`, `THIRD_PARTY.md`).

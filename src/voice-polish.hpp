// SPDX-License-Identifier: GPL-2.0-or-later
//
// LuxMic voice finishing, run after noise suppression, per channel, in place.
//   Voice tone: high-pass and a few gentle EQ moves for a warm, smooth
//               dynamic-microphone sound. No bass boost below 100 Hz and
//               nothing added above 4 kHz.
//   De-esser:   split-band. A fixed band-pass finds the S region, its level is
//               compared with the level of the whole voice, and only that band
//               is turned down, only while it stands out. Filters never change
//               while running, so there are no clicks. No added delay.
// Header-only, no allocation, no locks, safe on the audio thread.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace luxmic {

constexpr double kPi = 3.14159265358979323846;
constexpr size_t LX_CHANNELS = 8;
constexpr size_t LX_EQ_BANDS = 4;

inline float db_to_amp(float db) { return std::pow(10.0f, db / 20.0f); }

struct BiquadCoef {
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

// RBJ audio-EQ-cookbook filters.
inline BiquadCoef make_peak(double fs, double f0, double gain_db, double q) {
  const double A = std::pow(10.0, gain_db / 40.0);
  const double w = 2.0 * kPi * f0 / fs;
  const double alpha = std::sin(w) / (2.0 * q);
  const double c = std::cos(w);
  const double a0 = 1 + alpha / A;
  BiquadCoef k;
  k.b0 = (1 + alpha * A) / a0;
  k.b1 = (-2 * c) / a0;
  k.b2 = (1 - alpha * A) / a0;
  k.a1 = (-2 * c) / a0;
  k.a2 = (1 - alpha / A) / a0;
  return k;
}
inline BiquadCoef make_high_shelf(double fs, double f0, double gain_db) {
  const double A = std::pow(10.0, gain_db / 40.0);
  const double w = 2.0 * kPi * f0 / fs;
  const double c = std::cos(w);
  const double alpha = std::sin(w) / 2.0 * std::sqrt(2.0); // slope 1
  const double sA = 2.0 * std::sqrt(A) * alpha;
  const double a0 = (A + 1) - (A - 1) * c + sA;
  BiquadCoef k;
  k.b0 = A * ((A + 1) + (A - 1) * c + sA) / a0;
  k.b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
  k.b2 = A * ((A + 1) + (A - 1) * c - sA) / a0;
  k.a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
  k.a2 = ((A + 1) - (A - 1) * c - sA) / a0;
  return k;
}
inline BiquadCoef make_highpass(double fs, double f0, double q) {
  const double w = 2.0 * kPi * f0 / fs;
  const double alpha = std::sin(w) / (2.0 * q);
  const double c = std::cos(w);
  const double a0 = 1 + alpha;
  BiquadCoef k;
  k.b0 = (1 + c) / 2 / a0;
  k.b1 = -(1 + c) / a0;
  k.b2 = (1 + c) / 2 / a0;
  k.a1 = -2 * c / a0;
  k.a2 = (1 - alpha) / a0;
  return k;
}
// Band-pass with 0 dB gain at the centre frequency.
inline BiquadCoef make_bandpass(double fs, double f0, double q) {
  const double w = 2.0 * kPi * f0 / fs;
  const double alpha = std::sin(w) / (2.0 * q);
  const double c = std::cos(w);
  const double a0 = 1 + alpha;
  BiquadCoef k;
  k.b0 = alpha / a0;
  k.b1 = 0;
  k.b2 = -alpha / a0;
  k.a1 = -2 * c / a0;
  k.a2 = (1 - alpha) / a0;
  return k;
}

struct Biquad {
  double z1 = 0, z2 = 0;
  inline float run(const BiquadCoef &k, float x) {
    const double y = k.b0 * x + z1;
    z1 = k.b1 * x - k.a1 * y + z2;
    z2 = k.b2 * x - k.a2 * y;
    if (!(std::fabs(z1) < 1e6) || !(std::fabs(z2) < 1e6)) {
      z1 = z2 = 0; // blow-up guard
      return x;
    }
    if (std::fabs(z1) < 1e-20)
      z1 = 0;
    if (std::fabs(z2) < 1e-20)
      z2 = 0;
    return static_cast<float>(y);
  }
};

enum class DeEss : int { Off = 0, Light = 1, Medium = 2, High = 3 };

struct Params {
  bool tone = false;
  DeEss deess = DeEss::Off;
  bool active() const { return tone || deess != DeEss::Off; }
};

// De-esser settings. The detector compares the level of the S band with the
// level of the whole voice. Speech vowels sit well below the threshold;
// S and SH sounds are a large share of the signal and go above it.
struct DeEssSpec {
  float threshold; // band level / full level where reduction starts
  float slope;     // dB of reduction per dB above the threshold
  float max_db;    // reduction never goes past this
};
inline DeEssSpec deess_spec(DeEss level) {
  switch (level) {
  case DeEss::Light:
    return {0.45f, 0.8f, 4.0f};
  case DeEss::Medium:
    return {0.35f, 1.0f, 7.0f};
  case DeEss::High:
    return {0.25f, 1.2f, 10.0f};
  default:
    return {1.0e9f, 0.0f, 0.0f};
  }
}

constexpr double kDeEssCenterHz = 6000.0;
constexpr double kDeEssQ = 0.9;
constexpr float kDeEssFloor = 0.003f; // about -50 dBFS: ignore the noise floor

class Chain {
public:
  void configure(const Params &p, double sample_rate) {
    p_ = p;
    fs_ = sample_rate > 8000.0 ? sample_rate : 48000.0;
    // Voice tone. Starting points for a male voice, not measured by ear.
    hp_ = make_highpass(fs_, 70.0, 0.7071);       // rumble and plosives
    eq_[0] = make_peak(fs_, 150.0, 2.0, 0.7);     // warmth, above the boom
    eq_[1] = make_peak(fs_, 300.0, -2.0, 1.0);    // mud
    eq_[2] = make_peak(fs_, 3000.0, 1.0, 0.8);    // presence, kept low
    eq_[3] = make_high_shelf(fs_, 9000.0, -2.0);  // soften the top end
    // De-esser.
    use_deess_ = p.deess != DeEss::Off && fs_ >= 16000.0;
    const double center = std::min(kDeEssCenterHz, fs_ * 0.35);
    ss_ = make_bandpass(fs_, center, kDeEssQ);
    spec_ = deess_spec(p.deess);
    band_att_ = coef(0.0004);
    band_rel_ = coef(0.025);
    full_att_ = coef(0.002);
    full_rel_ = coef(0.040);
    gain_att_ = coef(0.0006);
    gain_rel_ = coef(0.030);
    lim_rel_ = coef(0.080);
    configured_ = true;
  }

  void reset() {
    for (auto &c : st_)
      c = ChannelState{};
  }

  // Current de-esser gain on a channel (1 = untouched). For tests.
  float deess_gain(size_t channel) const {
    return channel < LX_CHANNELS ? st_[channel].gain : 1.0f;
  }

  // In-place. Never produces NaN or Inf and never exceeds +-0.98.
  void process(size_t channel, float *x, size_t frames) {
    if (!configured_ || !p_.active() || !x || channel >= LX_CHANNELS)
      return;
    ChannelState &s = st_[channel];
    for (size_t n = 0; n < frames; ++n) {
      float v = x[n];
      if (!std::isfinite(v))
        v = 0.f;
      const float dry = v;
      if (p_.tone) {
        v = s.hp.run(hp_, v);
        for (size_t i = 0; i < LX_EQ_BANDS; ++i)
          v = s.eq[i].run(eq_[i], v);
      }
      if (use_deess_) {
        const float band = s.ss.run(ss_, v);
        const float a_band = std::fabs(band);
        s.band_env += (a_band > s.band_env ? band_att_ : band_rel_) *
                      (a_band - s.band_env);
        const float a_full = std::fabs(v);
        s.full_env += (a_full > s.full_env ? full_att_ : full_rel_) *
                      (a_full - s.full_env);
        float target = 1.0f;
        if (s.full_env > kDeEssFloor) {
          const float ratio = s.band_env / s.full_env;
          if (ratio > spec_.threshold) {
            const float over_db = 20.0f * std::log10(ratio / spec_.threshold);
            const float cut_db = std::min(over_db * spec_.slope, spec_.max_db);
            target = db_to_amp(-cut_db);
          }
        }
        s.gain += (target < s.gain ? gain_att_ : gain_rel_) * (target - s.gain);
        // Turn down the S band only. At gain 1 this leaves v unchanged.
        v -= (1.0f - s.gain) * band;
      }
      if (p_.tone || use_deess_) {
        const float a = std::fabs(v);
        const float target = a > kCeil ? kCeil / a : 1.0f;
        if (target < s.lim_gain)
          s.lim_gain = target;
        else
          s.lim_gain += lim_rel_ * (target - s.lim_gain);
        v *= s.lim_gain;
      }
      v = std::clamp(v, -kCeil, kCeil);
      if (!std::isfinite(v))
        v = dry;
      x[n] = v;
    }
  }

private:
  static constexpr float kCeil = 0.98f;
  float coef(double seconds) const {
    return static_cast<float>(1.0 - std::exp(-1.0 / (seconds * fs_)));
  }
  struct ChannelState {
    Biquad hp, ss;
    std::array<Biquad, LX_EQ_BANDS> eq;
    float band_env = 0, full_env = 0, gain = 1.0f, lim_gain = 1.0f;
  };
  Params p_;
  double fs_ = 48000;
  bool configured_ = false;
  bool use_deess_ = false;
  BiquadCoef hp_, ss_;
  std::array<BiquadCoef, LX_EQ_BANDS> eq_;
  DeEssSpec spec_ = {1e9f, 0, 0};
  float band_att_ = 0, band_rel_ = 0, full_att_ = 0, full_rel_ = 0;
  float gain_att_ = 0, gain_rel_ = 0, lim_rel_ = 0;
  std::array<ChannelState, LX_CHANNELS> st_;
};

} // namespace luxmic

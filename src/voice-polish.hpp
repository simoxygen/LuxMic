// SPDX-License-Identifier: GPL-2.0-or-later
//
// Voice polish chain added on top of obs-dpdfnet (LuxMic fork).
// Runs after noise suppression, per channel, in place:
//   high-pass -> preset EQ -> dynamic de-esser -> compressor -> limiter.
// Header-only, no allocation, no locks, safe on the audio thread.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace luxmic {

constexpr double kPi = 3.14159265358979323846;
constexpr size_t MAX_CHANNELS = 8;
constexpr size_t MAX_BANDS = 6;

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
inline BiquadCoef make_shelf(double fs, double f0, double gain_db, bool high) {
  const double A = std::pow(10.0, gain_db / 40.0);
  const double w = 2.0 * kPi * f0 / fs;
  const double c = std::cos(w);
  const double alpha = std::sin(w) / 2.0 * std::sqrt(2.0); // S = 1
  const double sA = 2.0 * std::sqrt(A) * alpha;
  BiquadCoef k;
  double a0;
  if (high) {
    a0 = (A + 1) - (A - 1) * c + sA;
    k.b0 = A * ((A + 1) + (A - 1) * c + sA) / a0;
    k.b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
    k.b2 = A * ((A + 1) + (A - 1) * c - sA) / a0;
    k.a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
    k.a2 = ((A + 1) - (A - 1) * c - sA) / a0;
  } else {
    a0 = (A + 1) + (A - 1) * c + sA;
    k.b0 = A * ((A + 1) - (A - 1) * c + sA) / a0;
    k.b1 = 2 * A * ((A - 1) - (A + 1) * c) / a0;
    k.b2 = A * ((A + 1) - (A - 1) * c - sA) / a0;
    k.a1 = -2 * ((A - 1) + (A + 1) * c) / a0;
    k.a2 = ((A + 1) + (A - 1) * c - sA) / a0;
  }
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
    // Denormal / blow-up guard.
    if (!(std::fabs(z1) < 1e6) || !(std::fabs(z2) < 1e6)) {
      z1 = z2 = 0;
      return x;
    }
    if (std::fabs(z1) < 1e-20) z1 = 0;
    if (std::fabs(z2) < 1e-20) z2 = 0;
    return static_cast<float>(y);
  }
};

enum class Preset : int { Flat = 0, CleanClear = 1, Podcast = 2, BoomyFix = 3 };
enum class DeEss : int { Off = 0, Light = 1, Medium = 2, Strong = 3 };
enum class Comp : int { Off = 0, Gentle = 1, Medium = 2, Strong = 3 };

struct Params {
  bool enabled = true;
  Preset preset = Preset::CleanClear;
  float eq_amount = 1.0f; // 0..1 scales every EQ gain
  bool high_pass = true;
  DeEss deess = DeEss::Medium;
  Comp comp = Comp::Gentle;
  bool limiter = true;
};

struct BandSpec {
  enum Kind { Peak, LowShelf, HighShelf } kind;
  float freq, gain_db, q;
};

// Starting points for a male voice (fundamental about 85-155 Hz), 21-30 yo.
// Mud lives around 200-350 Hz, boxiness 400-600 Hz, presence 2.5-4 kHz,
// air above 9 kHz. Cuts are narrow and targeted; no broad bass lift.
struct PresetSpec {
  float hp_hz;
  std::array<BandSpec, MAX_BANDS> bands;
  int count;
};

inline PresetSpec preset_spec(Preset p) {
  switch (p) {
  case Preset::CleanClear:
    return {80.f,
            {{{BandSpec::Peak, 280.f, -3.0f, 1.0f},
              {BandSpec::Peak, 500.f, -2.0f, 1.3f},
              {BandSpec::Peak, 3200.f, 2.5f, 0.9f},
              {BandSpec::Peak, 5200.f, 0.0f, 1.2f},
              {BandSpec::HighShelf, 10000.f, 1.0f, 0.7f},
              {BandSpec::Peak, 1000.f, 0.0f, 1.0f}}},
            5};
  case Preset::Podcast:
    return {70.f,
            {{{BandSpec::Peak, 120.f, 2.0f, 0.9f},
              {BandSpec::Peak, 300.f, -3.0f, 1.2f},
              {BandSpec::Peak, 600.f, -1.5f, 1.3f},
              {BandSpec::Peak, 3000.f, 2.0f, 1.0f},
              {BandSpec::HighShelf, 9000.f, 0.5f, 0.7f},
              {BandSpec::Peak, 1000.f, 0.0f, 1.0f}}},
            5};
  case Preset::BoomyFix:
    return {100.f,
            {{{BandSpec::Peak, 140.f, -3.0f, 1.0f},
              {BandSpec::Peak, 260.f, -3.0f, 1.2f},
              {BandSpec::Peak, 450.f, -2.0f, 1.3f},
              {BandSpec::Peak, 3500.f, 2.5f, 0.9f},
              {BandSpec::HighShelf, 10000.f, 0.0f, 0.7f},
              {BandSpec::Peak, 1000.f, 0.0f, 1.0f}}},
            5};
  default:
    return {80.f, {}, 0};
  }
}

class Chain {
public:
  void configure(const Params &p, double sample_rate) {
    p_ = p;
    fs_ = sample_rate > 8000.0 ? sample_rate : 48000.0;
    const PresetSpec spec = preset_spec(p.preset);
    nbands_ = (p.preset == Preset::Flat) ? 0 : spec.count;
    const float amt = std::clamp(p.eq_amount, 0.0f, 1.0f);
    for (int i = 0; i < nbands_; ++i) {
      const BandSpec &b = spec.bands[i];
      const double g = b.gain_db * amt;
      if (b.kind == BandSpec::Peak)
        eq_[i] = make_peak(fs_, b.freq, g, b.q);
      else if (b.kind == BandSpec::HighShelf)
        eq_[i] = make_shelf(fs_, b.freq, g, true);
      else
        eq_[i] = make_shelf(fs_, b.freq, g, false);
    }
    const float hp = p.preset == Preset::Flat ? 80.f : spec.hp_hz;
    hp_ = make_highpass(fs_, hp, 0.7071);
    // De-esser sidechain: band-pass around the S region of a male voice.
    ss_ = make_bandpass(fs_, 6000.0, 1.4);
    switch (p.deess) {
    case DeEss::Light: ds_thresh_ = 0.050f; ds_max_db_ = 4.0f; break; // -26 dB
    case DeEss::Medium: ds_thresh_ = 0.035f; ds_max_db_ = 6.0f; break; // -29 dB
    case DeEss::Strong: ds_thresh_ = 0.025f; ds_max_db_ = 9.0f; break; // -32 dB
    default: ds_thresh_ = 1.0f; ds_max_db_ = 0.0f; break;
    }
    ds_att_ = coef(0.0008);
    ds_rel_ = coef(0.040);
    switch (p.comp) {
    case Comp::Gentle: c_thresh_db_ = -20.f; c_ratio_ = 2.0f; c_makeup_db_ = 2.0f; break;
    case Comp::Medium: c_thresh_db_ = -22.f; c_ratio_ = 3.0f; c_makeup_db_ = 4.0f; break;
    case Comp::Strong: c_thresh_db_ = -26.f; c_ratio_ = 4.0f; c_makeup_db_ = 6.0f; break;
    default: break;
    }
    c_att_ = coef(0.010);
    c_rel_ = coef(0.200);
    c_makeup_ = db_to_amp(c_makeup_db_);
    lim_rel_ = coef(0.080);
    configured_ = true;
  }

  void reset() {
    for (auto &c : st_) c = ChannelState{};
  }

  // In-place. Never produces NaN/Inf and never exceeds +-0.98.
  void process(size_t channel, float *x, size_t frames) {
    if (!configured_ || !p_.enabled || !x || channel >= MAX_CHANNELS) return;
    ChannelState &s = st_[channel];
    const bool use_ds = p_.deess != DeEss::Off;
    const bool use_comp = p_.comp != Comp::Off;
    for (size_t n = 0; n < frames; ++n) {
      float v = x[n];
      if (!std::isfinite(v)) v = 0.f;
      const float dry = v;
      if (p_.high_pass) v = s.hp.run(hp_, v);
      for (int i = 0; i < nbands_; ++i) v = s.eq[i].run(eq_[i], v);

      if (use_ds) {
        // Dynamic EQ: detect S energy, then cut a narrow peak at the S region
        // only as far as needed. Nothing else in the voice is touched.
        const float band = s.ss.run(ss_, v);
        const float env_in = std::fabs(band);
        const float k = env_in > s.ds_env ? ds_att_ : ds_rel_;
        s.ds_env += k * (env_in - s.ds_env);
        if ((s.tick++ & 15u) == 0) {
          float cut_db = 0.f;
          if (s.ds_env > ds_thresh_)
            cut_db = std::min(20.0f * std::log10(s.ds_env / ds_thresh_), ds_max_db_);
          if (std::fabs(cut_db - s.ds_cut_db) > 0.15f) {
            s.ds_cut_db = cut_db;
            s.ds_coef = make_peak(fs_, 6300.0, -cut_db, 1.0);
          }
        }
        if (s.ds_cut_db > 0.f) v = s.ds.run(s.ds_coef, v);
        else s.ds.run(s.ds_coef, v);  // keep filter state warm
      }

      if (use_comp) {
        const float a = std::fabs(v);
        const float k = a > s.c_env ? c_att_ : c_rel_;
        s.c_env += k * (a - s.c_env);
        const float lvl_db = 20.0f * std::log10(std::max(s.c_env, 1e-6f));
        float gr_db = 0.f;
        const float knee = 6.f;
        const float over = lvl_db - c_thresh_db_;
        if (over > knee / 2)
          gr_db = over * (1.0f - 1.0f / c_ratio_);
        else if (over > -knee / 2) {
          const float t = over + knee / 2;
          gr_db = (1.0f - 1.0f / c_ratio_) * t * t / (2 * knee);
        }
        v *= db_to_amp(-gr_db) * c_makeup_;
      }

      if (p_.limiter) {
        const float a = std::fabs(v);
        // Instant attack on the gain so no peak passes, smooth release.
        const float target = a > kCeil ? kCeil / a : 1.0f;
        if (target < s.lim_gain)
          s.lim_gain = target;
        else
          s.lim_gain += lim_rel_ * (target - s.lim_gain);
        v *= s.lim_gain;
      }
      // Final safety clamp, also when the limiter is off.
      v = std::clamp(v, -0.98f, 0.98f);
      if (!std::isfinite(v)) v = dry;
      x[n] = v;
    }
  }

private:
  static constexpr float kCeil = 0.89f; // about -1 dBFS
  float coef(double seconds) const {
    return static_cast<float>(1.0 - std::exp(-1.0 / (seconds * fs_)));
  }
  struct ChannelState {
    Biquad hp, ss, ds;
    BiquadCoef ds_coef;
    float ds_cut_db = 0;
    uint32_t tick = 0;
    std::array<Biquad, MAX_BANDS> eq;
    float ds_env = 0, c_env = 0, lim_gain = 1.0f;
  };
  Params p_;
  double fs_ = 48000;
  bool configured_ = false;
  int nbands_ = 0;
  std::array<BiquadCoef, MAX_BANDS> eq_;
  BiquadCoef hp_, ss_;
  float ds_thresh_ = 1, ds_max_db_ = 0, ds_att_ = 0, ds_rel_ = 0;
  float c_thresh_db_ = 0, c_ratio_ = 1, c_makeup_db_ = 0, c_makeup_ = 1,
        c_att_ = 0, c_rel_ = 0, lim_rel_ = 0;
  std::array<ChannelState, MAX_CHANNELS> st_;
};

} // namespace luxmic

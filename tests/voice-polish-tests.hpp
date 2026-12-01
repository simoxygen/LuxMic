// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for the LuxMic voice tone and de-esser (src/voice-polish.hpp).
// Header-only so it runs inside obs-dpdfnet-tests. Throws std::runtime_error.

#pragma once

#include "../src/voice-polish.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace luxmic_test {
constexpr double kLxPi = 3.14159265358979323846;

using namespace luxmic;

inline void need(bool ok, const std::string &what) {
  if (!ok)
    throw std::runtime_error("voice polish: " + what);
}

inline double db_of(double a, double b) { return 20.0 * std::log10(a / b); }

// Deterministic pseudo-random phase source.
inline double lcg_unit(uint32_t &state) {
  state = state * 1664525u + 1013904223u;
  return (state >> 8) / 16777216.0;
}

inline double rms_of(const std::vector<float> &x, size_t from, size_t to) {
  double s = 0;
  for (size_t i = from; i < to; ++i)
    s += static_cast<double>(x[i]) * x[i];
  return std::sqrt(s / static_cast<double>(to - from));
}

// Voiced speech stand-in: 120 Hz harmonics with a falling spectrum.
inline void add_vowel(std::vector<float> &x, size_t from, size_t to, double fs,
                      double rms) {
  std::vector<float> v(to - from, 0.f);
  for (int k = 1; k * 120.0 < fs * 0.45; ++k) {
    const double f = 120.0 * k;
    double a = 1.0 / k;
    if (f > 1000.0)
      a *= (1000.0 / f) * (1000.0 / f); // steep tilt above 1 kHz
    for (size_t i = 0; i < v.size(); ++i)
      v[i] += static_cast<float>(a * std::sin(2 * kLxPi * f * (from + i) / fs));
  }
  const double scale = rms / rms_of(v, 0, v.size());
  for (size_t i = 0; i < v.size(); ++i)
    x[from + i] += static_cast<float>(v[i] * scale);
}

// S sound stand-in: noise-like energy between 4.5 and 8.5 kHz.
inline void add_sibilant(std::vector<float> &x, size_t from, size_t to,
                         double fs, double rms) {
  std::vector<float> v(to - from, 0.f);
  uint32_t seed = 12345;
  for (int k = 0; k < 40; ++k) {
    const double f = 4500.0 + (8500.0 - 4500.0) * (k + 0.5) / 40.0;
    const double ph = 2 * kLxPi * lcg_unit(seed);
    for (size_t i = 0; i < v.size(); ++i)
      v[i] += static_cast<float>(std::sin(2 * kLxPi * f * (from + i) / fs + ph));
  }
  const double scale = rms / rms_of(v, 0, v.size());
  for (size_t i = 0; i < v.size(); ++i)
    x[from + i] += static_cast<float>(v[i] * scale);
}

// Power between f_lo and f_hi over 4096 samples starting at "start" (Hann).
inline double band_power(const std::vector<float> &x, size_t start, double fs,
                         double f_lo, double f_hi) {
  const size_t N = 4096;
  double total = 0;
  const size_t k_lo = static_cast<size_t>(f_lo / fs * N);
  const size_t k_hi = static_cast<size_t>(f_hi / fs * N);
  for (size_t k = k_lo; k <= k_hi; ++k) {
    double re = 0, im = 0;
    for (size_t n = 0; n < N; ++n) {
      const double w = 0.5 - 0.5 * std::cos(2 * kLxPi * n / N);
      const double v = x[start + n] * w;
      re += v * std::cos(2 * kLxPi * k * n / N);
      im -= v * std::sin(2 * kLxPi * k * n / N);
    }
    total += re * re + im * im;
  }
  return total;
}

inline std::vector<float> run_chain(const Params &p, std::vector<float> x,
                                    double fs, size_t block = 480) {
  Chain c;
  c.configure(p, fs);
  for (size_t pos = 0; pos < x.size(); pos += block)
    c.process(0, x.data() + pos, std::min(block, x.size() - pos));
  return x;
}

inline double sine_gain_db(const Params &p, double f, double fs) {
  const size_t n = static_cast<size_t>(fs);
  std::vector<float> x(n);
  for (size_t i = 0; i < n; ++i)
    x[i] = static_cast<float>(0.05 * std::sin(2 * kLxPi * f * i / fs));
  const auto y = run_chain(p, x, fs);
  return db_of(rms_of(y, n / 2, n), rms_of(x, n / 2, n));
}

inline void test_voice_polish(bool verbose = false) {
  const double fs = 48000.0;
  auto say = [&](const char *fmt, double a, double b = 0, double c = 0) {
    if (verbose)
      std::printf(fmt, a, b, c);
  };

  // 1. Everything off leaves the audio bit for bit unchanged.
  {
    std::vector<float> x(4800);
    for (size_t i = 0; i < x.size(); ++i)
      x[i] = static_cast<float>(0.3 * std::sin(i * 0.07) + 0.1 * std::sin(i));
    const auto y = run_chain(Params{}, x, fs);
    need(y == x, "off is not bit-exact");
  }

  // 2. Voice tone response.
  {
    Params p;
    p.tone = true;
    const double g40 = sine_gain_db(p, 40, fs), g150 = sine_gain_db(p, 150, fs),
                 g300 = sine_gain_db(p, 300, fs), g1k = sine_gain_db(p, 1000, fs),
                 g3k = sine_gain_db(p, 3000, fs), g6k = sine_gain_db(p, 6000, fs),
                 g12k = sine_gain_db(p, 12000, fs);
    say("tone: 40Hz %+.2f 150Hz %+.2f 300Hz %+.2f dB\n", g40, g150, g300);
    say("tone: 1k %+.2f 3k %+.2f 6k %+.2f dB\n", g1k, g3k, g6k);
    say("tone: 12k %+.2f dB\n", g12k);
    need(g40 < -9.0, "no rumble cut at 40 Hz");
    need(g150 > 0.8 && g150 < 2.6, "warmth at 150 Hz out of range");
    need(g300 < -0.5 && g300 > -2.5, "mud cut at 300 Hz out of range");
    need(std::fabs(g1k) < 0.8, "1 kHz moved too far");
    need(g3k > 0.4 && g3k < 1.6, "presence at 3 kHz out of range");
    need(g6k < 1.0, "boost in the S region");
    need(g12k < -1.0 && g12k > -3.0, "top end softening out of range");
    // No boost anywhere below 100 Hz, so no booming bass.
    for (double f : {20.0, 40.0, 60.0, 80.0, 100.0})
      need(sine_gain_db(p, f, fs) < 0.5, "bass boost below 100 Hz");
  }

  // 3. De-esser levels. Vowel, S, and vowel with S on top.
  const size_t N = 24000; // 0.5 s
  std::vector<float> vowel(N, 0.f), sib(N, 0.f), mix(N, 0.f);
  add_vowel(vowel, 0, N, fs, 0.08);
  add_sibilant(sib, 0, N, fs, 0.06);
  add_vowel(mix, 0, N, fs, 0.08);
  add_sibilant(mix, 8000, 24000, fs, 0.06);
  const double max_cut[4] = {0, 4.0, 7.0, 10.0};
  double last_cut = 0;
  for (int level = 1; level <= 3; ++level) {
    Params p;
    p.deess = static_cast<DeEss>(level);
    // S alone: the S band comes down, within the level's limit.
    const auto ys = run_chain(p, sib, fs);
    const double cut = db_of(band_power(sib, 16384, fs, 4500, 8500),
                             band_power(ys, 16384, fs, 4500, 8500)) / 2.0;
    // Vowel alone: untouched.
    const auto yv = run_chain(p, vowel, fs);
    const double vowel_change = db_of(rms_of(yv, 4000, N), rms_of(vowel, 4000, N));
    // Vowel with S on top: low and mid band stay put while the S band drops.
    const auto ym = run_chain(p, mix, fs);
    const double low_change =
        db_of(band_power(ym, 16384, fs, 200, 2000), band_power(mix, 16384, fs, 200, 2000)) / 2.0;
    const double high_cut = db_of(band_power(mix, 16384, fs, 4500, 8500),
                                  band_power(ym, 16384, fs, 4500, 8500)) / 2.0;
    say("de-ess level %.0f: S alone -%.2f dB, vowel %+.2f dB\n", level, cut, vowel_change);
    say("  with vowel: S band -%.2f dB, 200-2000 Hz %+.2f dB\n", high_cut, low_change);
    need(cut > max_cut[level] * 0.45, "S not reduced enough at level " + std::to_string(level));
    need(cut < max_cut[level] + 0.8, "S reduced past its limit at level " + std::to_string(level));
    need(std::fabs(vowel_change) < 0.35, "vowel changed at level " + std::to_string(level));
    need(std::fabs(low_change) < 0.35, "low band changed during S at level " + std::to_string(level));
    need(high_cut > max_cut[level] * 0.45, "S band over a vowel not reduced at level " + std::to_string(level));
    need(cut > last_cut + 0.5, "levels are not in order");
    last_cut = cut;
  }

  // 4. The de-esser gain moves smoothly and the filters never change.
  {
    Params p;
    p.deess = DeEss::High;
    Chain c;
    c.configure(p, fs);
    std::vector<float> x = mix;
    float prev = 1.0f, worst = 0.f, lowest = 1.f;
    for (size_t pos = 0; pos < x.size(); pos += 16) {
      c.process(0, x.data() + pos, 16);
      const float g = c.deess_gain(0);
      worst = std::max(worst, std::fabs(g - prev));
      lowest = std::min(lowest, g);
      prev = g;
    }
    say("de-ess gain: biggest step per 16 samples %.4f, lowest gain %.3f\n", worst, lowest);
    need(worst < 0.2f, "de-esser gain jumps");
    need(lowest > 0.3f, "de-esser cuts deeper than 10 dB");
    need(c.deess_gain(0) > 0.0f, "gain collapsed");
  }

  // 5. Block size does not change the result.
  {
    Params p;
    p.tone = true;
    p.deess = DeEss::Medium;
    const auto a = run_chain(p, mix, fs, 480);
    const auto b = run_chain(p, mix, fs, 7);
    const auto d = run_chain(p, mix, fs, 1);
    need(a == b && a == d, "output depends on block size");
  }

  // 6. Odd rates, junk input, and channels stay independent.
  {
    Params p;
    p.tone = true;
    p.deess = DeEss::High;
    for (double rate : {44100.0, 96000.0}) {
      Chain c;
      c.configure(p, rate);
      std::vector<float> x(10000);
      for (size_t i = 0; i < x.size(); ++i)
        x[i] = (i % 97 == 0) ? NAN : (i % 89 == 0 ? INFINITY : 8.0f * std::sin(i * 0.05f));
      c.process(0, x.data(), x.size());
      float mx = 0;
      for (float v : x) {
        need(std::isfinite(v), "non-finite output");
        mx = std::max(mx, std::fabs(v));
      }
      need(mx <= 0.98f, "output over the ceiling");
    }
    Chain c;
    c.configure(p, fs);
    std::vector<float> loud(mix), quiet(4800, 0.f);
    c.process(0, loud.data(), loud.size());
    c.process(1, quiet.data(), quiet.size());
    need(rms_of(quiet, 0, quiet.size()) == 0.0, "channels leak into each other");
  }
}

} // namespace luxmic_test

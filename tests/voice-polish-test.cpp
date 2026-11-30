// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/voice-polish.hpp"
#include <cstdio>
#include <vector>
using namespace luxmic;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL: " __VA_ARGS__); std::printf("\n"); } } while (0)

static double rms_after(const Params &p, double freq, double amp, double fs = 48000) {
  Chain c; c.configure(p, fs);
  std::vector<float> x(48000);
  for (size_t i = 0; i < x.size(); ++i) x[i] = amp * std::sin(2 * M_PI * freq * i / fs);
  c.process(0, x.data(), x.size());
  double s = 0; size_t n = 0;
  for (size_t i = 24000; i < x.size(); ++i) { s += x[i] * x[i]; ++n; }
  return std::sqrt(s / n);
}
static double db(double a, double b) { return 20 * std::log10(a / b); }

int main() {
  Params flat; flat.preset = Preset::Flat; flat.high_pass = false; flat.deess = DeEss::Off; flat.comp = Comp::Off; flat.limiter = false;
  const double amp = 0.02, in_rms = amp / std::sqrt(2.0);
  // Flat = transparent.
  CHECK(std::fabs(db(rms_after(flat, 1000, amp), in_rms)) < 0.05, "flat not transparent");
  // EQ-only responses per preset.
  struct Case { Preset p; double f; double lo, hi; const char *what; } cases[] = {
    {Preset::CleanClear, 280, -3.6, -2.2, "clean mud cut"},
    {Preset::CleanClear, 3200, 1.8, 3.2, "clean presence"},
    {Preset::CleanClear, 1000, -1.0, 1.0, "clean 1k near flat"},
    {Preset::Podcast, 100, 1.5, 3.0, "podcast warmth"},
    {Preset::Podcast, 300, -3.6, -2.0, "podcast mud cut"},
    {Preset::BoomyFix, 140, -4.5, -2.5, "boomy boom cut"},
    {Preset::BoomyFix, 260, -5.2, -2.5, "boomy mud cut"},
  };
  for (auto &c : cases) {
    Params p = flat; p.preset = c.p; p.high_pass = false;
    double g = db(rms_after(p, c.f, amp), in_rms);
    std::printf("%-18s %6.0f Hz: %+.2f dB\n", c.what, c.f, g);
    CHECK(g >= c.lo && g <= c.hi, "%s gain %.2f", c.what, g);
  }
  // High-pass removes rumble.
  { Params p = flat; p.high_pass = true; p.preset = Preset::Flat;
    CHECK(db(rms_after(p, 30, amp), in_rms) < -12, "HPF at 30 Hz");
    CHECK(std::fabs(db(rms_after(p, 500, amp), in_rms)) < 0.3, "HPF passband"); }
  // De-esser: loud 6.5 kHz is reduced, same-level 500 Hz is not, quiet S is untouched.
  { Params p = flat; p.deess = DeEss::Medium;
    double s_loud = db(rms_after(p, 6500, 0.3), 0.3 / std::sqrt(2.0));
    double s_quiet = db(rms_after(p, 6500, 0.01), 0.01 / std::sqrt(2.0));
    double low_loud = db(rms_after(p, 500, 0.3), 0.3 / std::sqrt(2.0));
    std::printf("deess loud S %+.2f dB, quiet S %+.2f dB, loud 500Hz %+.2f dB\n", s_loud, s_quiet, low_loud);
    CHECK(s_loud < -3.0, "de-esser does not reduce loud S");
    CHECK(std::fabs(s_quiet) < 0.5, "de-esser touches quiet S");
    CHECK(std::fabs(low_loud) < 0.3, "de-esser touches low freqs"); }
  // Compressor reduces dynamic range; limiter ceiling holds; no NaN with junk input.
  { Params p = flat; p.comp = Comp::Medium; p.limiter = true;
    double hi = rms_after(p, 500, 0.5), lo = rms_after(p, 500, 0.02);
    std::printf("comp: out ratio %.1f dB for 28 dB input span\n", db(hi, lo));
    CHECK(db(hi, lo) < 22, "compressor too weak"); }
  { Params p; Chain c; c.configure(p, 44100);
    std::vector<float> x(10000);
    for (size_t i = 0; i < x.size(); ++i) x[i] = (i % 97 == 0) ? NAN : (i % 89 == 0 ? INFINITY : 8.0f * std::sin(i * 0.05f));
    c.process(0, x.data(), x.size());
    float mx = 0; for (float v : x) { CHECK(std::isfinite(v), "nonfinite out"); mx = std::max(mx, std::fabs(v)); }
    CHECK(mx <= 0.98f, "ceiling %.3f", mx); }
  // Odd block sizes give identical output to one block.
  { Params p; Chain a, b; a.configure(p, 48000); b.configure(p, 48000);
    std::vector<float> x(5000), y;
    for (size_t i = 0; i < x.size(); ++i) x[i] = 0.2f * std::sin(i * 0.1f) + 0.05f * std::sin(i * 0.9f);
    y = x; a.process(0, x.data(), x.size());
    size_t pos = 0, sz[] = {1, 7, 480, 333, 1024}; int k = 0;
    while (pos < y.size()) { size_t n = std::min(sz[k++ % 5], y.size() - pos); b.process(0, y.data() + pos, n); pos += n; }
    for (size_t i = 0; i < x.size(); ++i) CHECK(x[i] == y[i], "block-size dependence at %zu", i); }
  std::printf(fails ? "FAILED %d\n" : "ALL PASS\n", fails);
  return fails != 0;
}

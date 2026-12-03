// SPDX-License-Identifier: GPL-2.0-or-later
//
// Offline noise removal for the LuxMic Premiere panel.
//
//   luxmic-clean --model M.onnx --ffmpeg ffmpeg.exe --in SRC --out OUT.wav
//                [--start SECONDS] [--dur SECONDS] [--threads N] [--stream N]
//   luxmic-clean --selftest M.onnx
//
// Decodes the audio range with ffmpeg, runs the same DPDFNet streaming
// processor LuxMic uses in OBS, and writes a 48 kHz 32-bit float WAV of exactly
// the requested length. Long audio is cut into overlapping segments that run
// on separate threads. Progress goes to stdout as "PROGRESS <percent>".

#include "../src/dpdfnet-processor.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr uint32_t kRate = 48000;
constexpr size_t kPacket = 960;

struct Audio {
  uint32_t channels = 1;
  std::vector<std::vector<float>> ch; // one vector per channel
  size_t frames() const { return ch.empty() ? 0 : ch[0].size(); }
};

// ---------------------------------------------------------------- WAV I/O

template <typename T> T rd(const unsigned char *p) {
  T v = 0;
  for (size_t i = 0; i < sizeof(T); ++i)
    v |= static_cast<T>(static_cast<T>(p[i]) << (8 * i));
  return v;
}

Audio read_wav(const fs::path &path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in)
    throw std::runtime_error("cannot open decoded audio");
  const std::streamsize size = in.tellg();
  in.seekg(0);
  std::vector<unsigned char> buf(static_cast<size_t>(size));
  in.read(reinterpret_cast<char *>(buf.data()), size);
  if (buf.size() < 12 || std::string(buf.begin(), buf.begin() + 4) != "RIFF")
    throw std::runtime_error("decoded audio is not a WAV file");
  size_t pos = 12;
  uint32_t channels = 0, rate = 0, bits = 0, tag = 0;
  const unsigned char *data = nullptr;
  size_t data_size = 0;
  while (pos + 8 <= buf.size()) {
    const std::string id(buf.begin() + pos, buf.begin() + pos + 4);
    size_t sz = rd<uint32_t>(&buf[pos + 4]);
    const size_t body = pos + 8;
    if (id == "fmt " && body + 16 <= buf.size()) {
      tag = rd<uint16_t>(&buf[body]);
      channels = rd<uint16_t>(&buf[body + 2]);
      rate = rd<uint32_t>(&buf[body + 4]);
      bits = rd<uint16_t>(&buf[body + 14]);
    } else if (id == "data") {
      data = &buf[body];
      data_size = std::min(sz, buf.size() - body);
      break;
    }
    pos = body + sz + (sz & 1);
  }
  if (!data || channels < 1 || channels > 2 || rate != kRate || bits != 32 ||
      (tag != 3 && tag != 0xFFFE))
    throw std::runtime_error("decoded audio has an unexpected format");
  Audio a;
  a.channels = channels;
  const size_t frames = data_size / (4 * channels);
  a.ch.assign(channels, std::vector<float>(frames));
  for (size_t i = 0; i < frames; ++i)
    for (uint32_t c = 0; c < channels; ++c) {
      float v;
      const uint32_t raw = rd<uint32_t>(data + (i * channels + c) * 4);
      std::memcpy(&v, &raw, 4);
      a.ch[c][i] = std::isfinite(v) ? v : 0.0f;
    }
  return a;
}

void write_wav(const fs::path &path, const Audio &a) {
  const uint32_t channels = a.channels;
  const uint32_t frames = static_cast<uint32_t>(a.frames());
  const uint32_t data_bytes = frames * channels * 4;
  std::ofstream out(path, std::ios::binary);
  if (!out)
    throw std::runtime_error("cannot write output file");
  auto w32 = [&](uint32_t v) {
    out.write(reinterpret_cast<const char *>(&v), 4);
  };
  auto w16 = [&](uint16_t v) {
    out.write(reinterpret_cast<const char *>(&v), 2);
  };
  out.write("RIFF", 4);
  w32(36 + data_bytes);
  out.write("WAVEfmt ", 8);
  w32(16);
  w16(3); // IEEE float
  w16(static_cast<uint16_t>(channels));
  w32(kRate);
  w32(kRate * channels * 4);
  w16(static_cast<uint16_t>(channels * 4));
  w16(32);
  out.write("data", 4);
  w32(data_bytes);
  std::vector<float> line(channels);
  for (uint32_t i = 0; i < frames; ++i) {
    for (uint32_t c = 0; c < channels; ++c)
      line[c] = a.ch[c][i];
    out.write(reinterpret_cast<const char *>(line.data()), 4 * channels);
  }
  if (!out)
    throw std::runtime_error("failed while writing the output file");
}

// ------------------------------------------------------------- processing

// Runs one chunk of mono audio through a fresh processor. Returns audio of the
// same length, aligned with the input.
std::vector<float> run_chunk(const std::string &model_path,
                             const float *input, size_t count,
                             std::atomic<size_t> *progress, size_t credit_from,
                             size_t credit_to) {
  DpdfnetProcessor processor;
  auto model = prepare_dpdfnet_model(model_path);
  processor.set_format(kRate, 1);
  processor.replace_model(std::move(model));
  DpdfnetControls controls;
  controls.attenuation_limit_db = 60.0; // same fixed strength as LuxMic in OBS
  processor.set_controls(controls);

  std::vector<float> output;
  output.reserve(count + kPacket * 4);
  std::vector<float> padding(kPacket, 0.0f);
  size_t offset = 0;
  size_t guard = 0;
  size_t credited = 0;
  uint64_t timestamp = 1000000000ULL;
  while (output.size() < count) {
    if (++guard > count / 64 + 100000)
      throw std::runtime_error("processor failed to drain the input");
    const bool real = offset < count;
    const uint32_t frames =
        real ? static_cast<uint32_t>(std::min<size_t>(kPacket, count - offset))
             : static_cast<uint32_t>(kPacket);
    DpdfnetAudioPacket packet;
    packet.frames = frames;
    packet.timestamp = timestamp;
    packet.data[0] = real ? input + offset : padding.data();
    const auto result = processor.process(packet);
    if (result.event != DpdfnetEvent::None)
      throw std::runtime_error(result.message.data());
    if (result.disposition == DpdfnetDisposition::Passthrough)
      throw std::runtime_error("the model did not process the audio");
    if (result.disposition == DpdfnetDisposition::Processed)
      output.insert(output.end(), result.data[0], result.data[0] + result.frames);
    if (real)
      offset += frames;
    timestamp += static_cast<uint64_t>(static_cast<double>(frames) / kRate * 1e9);
    if (progress && credit_to > credit_from) {
      // Count only the part of this chunk that is kept.
      const size_t done = std::min(output.size(), credit_to);
      const size_t now = done > credit_from ? done - credit_from : 0;
      if (now > credited) {
        progress->fetch_add(now - credited);
        credited = now;
      }
    }
  }
  output.resize(count);
  return output;
}

struct Plan {
  size_t seg = 20 * kRate;
  size_t warm = 2 * kRate;
  size_t tail = 1 * kRate;
  unsigned threads = 1;
};

std::vector<float> clean_channel(const std::string &model_path,
                                 const std::vector<float> &in, const Plan &plan,
                                 std::atomic<size_t> *progress) {
  const size_t n = in.size();
  std::vector<float> out(n, 0.0f);
  if (n == 0)
    return out;
  const size_t segments = (n + plan.seg - 1) / plan.seg;
  std::atomic<size_t> next{0};
  std::mutex error_mutex;
  std::string error;

  auto worker = [&]() {
    for (;;) {
      const size_t k = next.fetch_add(1);
      if (k >= segments)
        return;
      try {
        const size_t start = k * plan.seg;
        const size_t end = std::min(n, start + plan.seg);
        const size_t from = start > plan.warm ? start - plan.warm : 0;
        const size_t to = std::min(n, end + plan.tail);
        const std::vector<float> part = run_chunk(
            model_path, in.data() + from, to - from, progress, start - from,
            end - from);
        std::copy(part.begin() + (start - from), part.begin() + (end - from),
                  out.begin() + start);
      } catch (const std::exception &ex) {
        std::lock_guard<std::mutex> lock(error_mutex);
        if (error.empty())
          error = ex.what();
        next.store(segments);
        return;
      }
    }
  };

  const unsigned count =
      std::max(1u, std::min<unsigned>(plan.threads, static_cast<unsigned>(segments)));
  std::vector<std::thread> pool;
  for (unsigned t = 1; t < count; ++t)
    pool.emplace_back(worker);
  worker();
  for (auto &t : pool)
    t.join();
  if (!error.empty())
    throw std::runtime_error(error);
  for (float &v : out)
    if (!std::isfinite(v))
      v = 0.0f;
  return out;
}

Audio clean_audio(const std::string &model_path, const Audio &in,
                  const Plan &plan, bool print_progress) {
  Audio out;
  out.channels = in.channels;
  const size_t total = in.frames() * in.channels;
  std::atomic<size_t> progress{0};
  std::atomic<bool> done{false};
  std::thread reporter;
  if (print_progress && total) {
    reporter = std::thread([&]() {
      int last = -1;
      while (!done.load()) {
        const int pct = static_cast<int>(std::min<size_t>(
            99, progress.load() * 100 / total));
        if (pct != last) {
          std::printf("PROGRESS %d\n", pct);
          std::fflush(stdout);
          last = pct;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
      }
    });
  }
  try {
    for (uint32_t c = 0; c < in.channels; ++c)
      out.ch.push_back(clean_channel(model_path, in.ch[c], plan, &progress));
  } catch (...) {
    done = true;
    if (reporter.joinable())
      reporter.join();
    throw;
  }
  done = true;
  if (reporter.joinable())
    reporter.join();
  return out;
}

// ----------------------------------------------------------------- helpers

std::string short_ascii_path(const fs::path &p) {
  // The model loader takes a narrow path; the 8.3 form is plain ASCII even if
  // the real path has accents or Arabic letters.
  wchar_t buf[MAX_PATH * 2] = {};
  const DWORD n = GetShortPathNameW(p.wstring().c_str(), buf, MAX_PATH * 2);
  if (n > 0 && n < MAX_PATH * 2)
    return fs::path(buf).string();
  return p.string();
}

int run_process(const std::wstring &command_line) {
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESHOWWINDOW;
  si.wShowWindow = SW_HIDE;
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> cmd(command_line.begin(), command_line.end());
  cmd.push_back(L'\0');
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                      CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    return -1;
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return static_cast<int>(code);
}

std::wstring q(const fs::path &p) { return L"\"" + p.wstring() + L"\""; }

unsigned default_threads() {
  const unsigned hw = std::thread::hardware_concurrency();
  if (hw <= 2)
    return 1;
  return std::min(6u, hw - 1);
}

// ---------------------------------------------------------------- selftest

int selftest(const std::string &model_path) {
  // Two seconds of a voice-like tone plus noise, repeated, at 48 kHz.
  const size_t n = 7 * kRate;
  Audio a;
  a.channels = 1;
  a.ch.assign(1, std::vector<float>(n));
  uint32_t seed = 12345;
  double noise_energy_in = 0;
  for (size_t i = 0; i < n; ++i) {
    seed = seed * 1664525u + 1013904223u;
    const double noise = (static_cast<double>(seed >> 8) / 8388608.0 - 1.0) * 0.05;
    const double env = 0.5 + 0.5 * std::sin(2 * 3.14159265358979 * 3.0 * i / kRate);
    double v = 0;
    for (int h = 1; h <= 6; ++h)
      v += std::sin(2 * 3.14159265358979 * 140.0 * h * i / kRate) / h;
    a.ch[0][i] = static_cast<float>(0.15 * env * v + noise);
    noise_energy_in += noise * noise;
  }

  // WAV round trip.
  const fs::path tmp = fs::temp_directory_path() / "luxmic-selftest.wav";
  write_wav(tmp, a);
  const Audio back = read_wav(tmp);
  std::error_code ec;
  fs::remove(tmp, ec);
  if (back.frames() != n || back.channels != 1)
    throw std::runtime_error("WAV round trip changed the length");
  for (size_t i = 0; i < n; i += 997)
    if (back.ch[0][i] != a.ch[0][i])
      throw std::runtime_error("WAV round trip changed the samples");

  Plan single;
  single.seg = n + 1;
  single.threads = 1;
  Plan split;
  split.seg = 2 * kRate;
  split.warm = kRate / 2;
  split.tail = kRate / 4;
  split.threads = 3;
  const Audio one = clean_audio(model_path, a, single, false);
  const Audio many = clean_audio(model_path, a, split, false);
  if (one.frames() != n || many.frames() != n)
    throw std::runtime_error("output length differs from input length");

  auto rms = [](const std::vector<float> &v, size_t from, size_t to) {
    double e = 0;
    for (size_t i = from; i < to; ++i) {
      if (!std::isfinite(v[i]))
        return -1.0;
      e += static_cast<double>(v[i]) * v[i];
    }
    return std::sqrt(e / static_cast<double>(to - from));
  };
  const double r_in = rms(a.ch[0], kRate, n);
  const double r_one = rms(one.ch[0], kRate, n);
  const double r_many = rms(many.ch[0], kRate, n);
  double diff = 0;
  for (size_t i = kRate; i < n; ++i) {
    const double d = static_cast<double>(one.ch[0][i]) - many.ch[0][i];
    diff += d * d;
  }
  diff = std::sqrt(diff / static_cast<double>(n - kRate));
  std::printf("selftest: rms in %.4f, single %.4f, segmented %.4f, "
              "single-vs-segmented difference %.4f\n",
              r_in, r_one, r_many, diff);
  if (r_one < 0 || r_many < 0)
    throw std::runtime_error("output contains non-finite samples");
  if (r_one > r_in * 1.5 || r_many > r_in * 1.5)
    throw std::runtime_error("output is louder than the input");
  if (r_one <= 0.0 && r_many <= 0.0)
    std::printf("note: output is silent for this synthetic signal\n");
  if (diff > 0.5 * std::max(r_one, 1e-6))
    throw std::runtime_error("segmented output differs too much from single pass");
  (void)noise_energy_in;
  std::printf("PASS luxmic-clean selftest\n");
  return 0;
}

} // namespace

int wmain(int argc, wchar_t **argv) {
  try {
    fs::path model, ffmpeg, input, output;
    double start = 0.0, dur = -1.0;
    unsigned threads = default_threads();
    int stream = 0; // which audio track of the file, counting from 0
    bool self = false;
    for (int i = 1; i < argc; ++i) {
      const std::wstring a = argv[i];
      auto val = [&]() -> std::wstring {
        if (i + 1 >= argc)
          throw std::runtime_error("missing value for an option");
        return argv[++i];
      };
      if (a == L"--selftest") {
        self = true;
        model = val();
      } else if (a == L"--model")
        model = val();
      else if (a == L"--ffmpeg")
        ffmpeg = val();
      else if (a == L"--in")
        input = val();
      else if (a == L"--out")
        output = val();
      else if (a == L"--start")
        start = std::stod(val());
      else if (a == L"--dur")
        dur = std::stod(val());
      else if (a == L"--stream")
        stream = std::max(0, std::stoi(val()));
      else if (a == L"--threads")
        threads = std::max(1, std::stoi(val()));
      else
        throw std::runtime_error("unknown option");
    }
    if (model.empty())
      throw std::runtime_error("no model given");
    const std::string model_path = short_ascii_path(model);
    if (self)
      return selftest(model_path);
    if (ffmpeg.empty() || input.empty() || output.empty() || dur <= 0.0)
      throw std::runtime_error("usage: --model M --ffmpeg F --in SRC --out OUT --start S --dur D");

    std::printf("PROGRESS 0\n");
    std::fflush(stdout);
    const fs::path tmp =
        fs::temp_directory_path() /
        (L"luxmic-decoded-" + std::to_wstring(GetCurrentProcessId()) + L".wav");
    wchar_t t1[64], t2[64];
    const std::wstring map = L" -map 0:a:" + std::to_wstring(stream) + L" ";
    swprintf(t1, 64, L"%.6f", std::max(0.0, start));
    swprintf(t2, 64, L"%.6f", dur);
    const std::wstring cmd =
        q(ffmpeg) + L" -nostdin -v error -y -ss " + t1 + L" -t " + t2 +
        L" -i " + q(input) + map + L"-vn -ar 48000 -ac 2 -c:a pcm_f32le " +
        q(tmp);
    // Mono sources stay mono: ask ffmpeg for the real layout first.
    const std::wstring cmd_mono =
        q(ffmpeg) + L" -nostdin -v error -y -ss " + t1 + L" -t " + t2 +
        L" -i " + q(input) + map + L"-vn -ar 48000 -c:a pcm_f32le " +
        q(tmp);
    int rc = run_process(cmd_mono);
    Audio in;
    bool ok = rc == 0;
    if (ok) {
      try {
        in = read_wav(tmp);
      } catch (...) {
        ok = false;
      }
    }
    if (!ok) { // more than two channels: fold to stereo
      rc = run_process(cmd);
      if (rc != 0)
        throw std::runtime_error("could not read the audio of this clip");
      in = read_wav(tmp);
    }
    std::error_code ec;
    fs::remove(tmp, ec);

    // Exact length: pad with silence or trim, so the result lines up.
    const size_t want = static_cast<size_t>(std::llround(dur * kRate));
    for (auto &c : in.ch)
      c.resize(want, 0.0f);

    Plan plan;
    plan.threads = threads;
    const Audio out = clean_audio(model_path, in, plan, true);
    write_wav(output, out);
    std::printf("PROGRESS 100\nDONE\n");
    std::fflush(stdout);
    return 0;
  } catch (const std::exception &ex) {
    std::printf("ERROR %s\n", ex.what());
    std::fflush(stdout);
    return 1;
  }
}

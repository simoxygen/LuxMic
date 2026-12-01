// SPDX-License-Identifier: GPL-2.0-or-later
//
// Stand-in for libobs's audio resampler, used only by the standalone
// luxmic-clean tool. That tool always runs at the model's own 48 kHz rate, so
// the resampler is never created. Keeping this out of the build means the tool
// does not need OBS to run.
#pragma once

#include <stddef.h>
#include <stdint.h>

enum audio_format { AUDIO_FORMAT_UNKNOWN, AUDIO_FORMAT_FLOAT };
enum speaker_layout { SPEAKERS_UNKNOWN, SPEAKERS_MONO };

struct resample_info {
  uint32_t samples_per_sec;
  enum audio_format format;
  enum speaker_layout speakers;
};

typedef struct audio_resampler audio_resampler_t;

inline audio_resampler_t *audio_resampler_create(const struct resample_info *,
                                                 const struct resample_info *) {
  return nullptr;
}
inline void audio_resampler_destroy(audio_resampler_t *) {}
inline bool audio_resampler_resample(audio_resampler_t *, uint8_t *[],
                                     uint32_t *, uint64_t *,
                                     const uint8_t *const[], uint32_t) {
  return false;
}

#ifndef WINGIE2_RESONATOR_ENV_H
#define WINGIE2_RESONATOR_ENV_H

// Resonator envelope (Arduino-free): an ADSR on each side's wet output. The
// looper wrapper (looper_dsp.h) runs it once per audio block and writes the
// level to the Faust egN control, which smooths it to the sample rate and
// multiplies the side's wet signal (Wingie2.dsp). Running it per block keeps
// the audio task's cost to a few cycles; a per-sample Faust ADSR measured about
// 12k cycles per block. The gate opens from the keys and notes that play a
// side, from its input rising above the envelope's own threshold (env_th, a
// block-rate peak follower with 6 dB of hysteresis; the sequencer's Input
// Threshold sits too high for this), or both (env_t).
//
// This header holds the parameter table shared by Preferences, set_param and
// get_env, and the block-rate envelope itself.

#include <math.h>
#include <stdint.h>

namespace wingie_env {

// Gate sources: the looper's (dual_looper.h GateSource: panel 1, MIDI 2, note
// loop 4) plus MPE notes, which only drive the envelope.
static const uint8_t kSourceMpe = 8;

enum Field { kOn = 0, kAttack, kDecay, kSustain, kRelease, kTrigger, kThreshold, kFieldCount };

// What opens the gate (env_t).
enum Trigger { kTriggerKeys = 0, kTriggerInput = 1, kTriggerBoth = 2 };

struct Spec {
  const char *name;        // set_param / get_env name
  const char *prefKey[2];  // NVS keys, left and right (max 15 characters)
  float min;
  float max;
  float step;
  float defaultValue;
};

static const Spec kSpecs[kFieldCount] = {
  {"env_on", {"l_env_on", "r_env_on"}, 0.0f, 1.0f, 1.0f, 0.0f},
  {"env_a", {"l_env_att", "r_env_att"}, 0.001f, 10.0f, 0.001f, 0.005f},
  {"env_d", {"l_env_dec", "r_env_dec"}, 0.001f, 10.0f, 0.001f, 0.3f},
  {"env_s", {"l_env_sus", "r_env_sus"}, 0.0f, 1.0f, 0.01f, 1.0f},
  {"env_r", {"l_env_rel", "r_env_rel"}, 0.001f, 10.0f, 0.001f, 1.0f},
  {"env_t", {"l_env_trg", "r_env_trg"}, 0.0f, 2.0f, 1.0f, 2.0f},
  {"env_th", {"l_env_thr", "r_env_thr"}, -90.0f, 0.0f, 1.0f, -40.0f},
};

// Input detector: the follower falls with this time constant, and the gate
// closes this far below the threshold.
static const float kDetectorFallSeconds = 0.05f;
static const float kDetectorHysteresisDb = 6.0f;

// Switching the envelope on or off crossfades with the dry-through gain of 1.
static const float kBypassFadeSeconds = 0.02f;

inline int fieldForName(const char *name) {
  for (int field = 0; field < kFieldCount; field++) {
    const char *a = kSpecs[field].name;
    const char *b = name;
    while (*a && *a == *b) { a++; b++; }
    if (*a == *b) return field;
  }
  return -1;
}

// Stored values outside the range (or NaN from a fresh NVS) fall back to the default.
inline float sanitize(int field, float value) {
  const Spec &spec = kSpecs[field];
  if (!(value >= spec.min && value <= spec.max)) return spec.defaultValue;
  if (field == kOn) return value >= 0.5f ? 1.0f : 0.0f;
  if (field == kTrigger || field == kThreshold) return roundf(value);
  return value;
}

inline bool keysOpen(int trigger) { return trigger != kTriggerInput; }
inline bool inputOpens(int trigger) { return trigger != kTriggerKeys; }

// Per-block steps for one side's settings.
struct Coefficients {
  bool enabled = false;
  int trigger = kTriggerBoth;
  float attackStep = 1.0f;   // linear rise per block
  float decayCoef = 1.0f;    // one-pole share per block toward the sustain level
  float sustain = 1.0f;
  float releaseCoef = 1.0f;  // one-pole share per block toward 0
  float fadeStep = 1.0f;     // bypass crossfade per block
  float openLevel = 0.01f;   // input detector, linear peak to open
  float closeLevel = 0.005f; // and to close
  float detectorFall = 0.0f; // follower share kept per block
};

// Decay and release reach -60 dB of the way to their target in the set time.
inline Coefficients coefficientsFor(const float values[kFieldCount], float blockSeconds) {
  Coefficients c;
  c.enabled = values[kOn] > 0.5f;
  c.trigger = static_cast<int>(values[kTrigger]);
  c.attackStep = blockSeconds / values[kAttack];
  c.decayCoef = 1.0f - expf(-6.9078f * blockSeconds / values[kDecay]);
  c.sustain = values[kSustain];
  c.releaseCoef = 1.0f - expf(-6.9078f * blockSeconds / values[kRelease]);
  c.fadeStep = blockSeconds / kBypassFadeSeconds;
  c.openLevel = powf(10.0f, values[kThreshold] / 20.0f);
  c.closeLevel = powf(10.0f, (values[kThreshold] - kDetectorHysteresisDb) / 20.0f);
  c.detectorFall = expf(-blockSeconds / kDetectorFallSeconds);
  return c;
}

// Whether a side's input is sounding: a peak follower with hysteresis, fed one
// block's peak (linear) at a time.
class InputDetector {
public:
  bool process(const Coefficients &c, float peak) {
    level_ *= c.detectorFall;
    if (peak > level_) level_ = peak;
    above_ = above_ ? level_ > c.closeLevel : level_ > c.openLevel;
    return above_;
  }
  float level() const { return level_; }

private:
  float level_ = 0.0f;
  bool above_ = false;
};

class Envelope {
public:
  // One block from its sources: held notes and note-ons since the last block,
  // and whether the input is above the threshold now. Each new crossing
  // retriggers like a note-on.
  float processSources(const Coefficients &c, bool notesHeld, bool noteOn, bool inputAbove) {
    const bool input = inputOpens(c.trigger) && inputAbove;
    const bool inputOnset = input && !inputAbove_;
    inputAbove_ = inputAbove;
    const bool keys = keysOpen(c.trigger);
    return process(c, (keys && notesHeld) || input, (keys && noteOn) || inputOnset);
  }

  // One block: gate is whether any source holds the side, retrigger whether a
  // note-on arrived since the last block. Returns the wet gain. Each attack
  // rises from the current level, so a retrigger does not click; it lasts while
  // the gate is held, and a note that opens and closes within one block still
  // gets one block of attack before its release.
  float process(const Coefficients &c, bool gate, bool retrigger) {
    if (retrigger || (gate && !gate_)) attacking_ = true;
    else if (!gate) attacking_ = false;
    gate_ = gate;
    if (attacking_) {
      level_ += c.attackStep;
      if (level_ >= 1.0f) {
        level_ = 1.0f;
        attacking_ = false;
      }
    } else if (gate) {
      level_ += c.decayCoef * (c.sustain - level_);
    } else {
      level_ -= c.releaseCoef * level_;
    }
    if (!gate && !attacking_ && level_ < 1e-6f) level_ = 0.0f;
    mix_ += c.enabled ? c.fadeStep : -c.fadeStep;
    mix_ = mix_ < 0.0f ? 0.0f : (mix_ > 1.0f ? 1.0f : mix_);
    return 1.0f - mix_ * (1.0f - level_);
  }

  float level() const { return level_; }
  bool gateOpen() const { return gate_; }

private:
  float level_ = 0.0f;
  float mix_ = 0.0f;  // 0 bypass .. 1 envelope
  bool attacking_ = false;
  bool gate_ = false;
  bool inputAbove_ = false;
};

}  // namespace wingie_env

#endif

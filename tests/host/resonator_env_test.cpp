#include "Wingie2/resonator_env.h"
#include "Wingie2/dual_looper.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

using namespace wingie_env;

static const float kBlock = 64.0f / 44100.0f;

static bool near(float a, float b, float tolerance = 1e-4f) { return fabsf(a - b) < tolerance; }

static Coefficients make(float on, float attack, float decay, float sustain, float release,
                         float trigger = kTriggerBoth, float thresholdDb = -40.0f) {
  const float values[kFieldCount] = {on, attack, decay, sustain, release, trigger, thresholdDb};
  return coefficientsFor(values, kBlock);
}

static int blocks(float seconds) { return static_cast<int>(lroundf(seconds / kBlock)); }

int main() {
  // The MPE source does not collide with the looper's gate sources.
  assert(!(kSourceMpe & (wingie_loop::kGatePanel | wingie_loop::kGateMidi | wingie_loop::kGateNoteLoop)));

  // Names resolve to their fields; NVS keys fit the 15-character limit.
  for (int field = 0; field < kFieldCount; field++) {
    assert(fieldForName(kSpecs[field].name) == field);
    for (int ch = 0; ch < 2; ch++) assert(strlen(kSpecs[field].prefKey[ch]) <= 15);
    assert(kSpecs[field].defaultValue >= kSpecs[field].min && kSpecs[field].defaultValue <= kSpecs[field].max);
  }
  assert(fieldForName("env") == -1 && fieldForName("env_ax") == -1 && fieldForName("pan") == -1);

  // Off by default; sustain 1 makes the default an AR envelope.
  assert(kSpecs[kOn].defaultValue == 0.0f && kSpecs[kSustain].defaultValue == 1.0f);

  // Out-of-range or NaN stored values fall back to the default; env_on is 0 or 1.
  assert(sanitize(kAttack, 0.0f) == kSpecs[kAttack].defaultValue);
  assert(sanitize(kRelease, 11.0f) == kSpecs[kRelease].defaultValue);
  assert(sanitize(kDecay, NAN) == kSpecs[kDecay].defaultValue);
  assert(sanitize(kSustain, 0.5f) == 0.5f);
  assert(sanitize(kOn, 1.0f) == 1.0f && sanitize(kOn, 0.2f) == 0.0f);

  // Off: the wet signal passes unchanged whatever the gate does.
  {
    Envelope env;
    const Coefficients off = make(0, 0.01f, 0.2f, 0.5f, 0.5f);
    assert(env.process(off, false, false) == 1.0f);
    assert(env.process(off, true, true) == 1.0f);
  }

  // On: silent until a note, attack in the set time, decay to sustain, then a
  // release that reaches -60 dB in the set time.
  {
    Envelope env;
    const Coefficients c = make(1, 0.1f, 0.2f, 0.5f, 0.5f);
    float gain = 1.0f;
    for (int i = 0; i < blocks(kBypassFadeSeconds) + 1; i++) gain = env.process(c, false, false);
    assert(gain == 0.0f);
    gain = env.process(c, true, true);
    assert(near(gain, kBlock / 0.1f));
    int attackBlocks = 1;
    while (gain < 1.0f && attackBlocks < 1000) {
      gain = env.process(c, true, false);
      attackBlocks++;
    }
    assert(abs(attackBlocks - blocks(0.1f)) <= 1);
    for (int i = 0; i < blocks(0.2f); i++) gain = env.process(c, true, false);
    assert(near(gain, 0.5f + 0.5f * 0.001f, 0.002f));
    for (int i = 0; i < blocks(0.5f); i++) gain = env.process(c, false, false);
    assert(near(gain, 0.5f * 0.001f, 0.0002f));
  }

  // A retrigger while held restarts the attack from the current level.
  {
    Envelope env;
    const Coefficients c = make(1, 0.1f, 0.2f, 0.5f, 0.5f);
    for (int i = 0; i < 200; i++) env.process(c, true, i == 0);
    assert(near(env.level(), 0.5f, 0.001f));
    const float gain = env.process(c, true, true);
    assert(near(gain, 0.5f + kBlock / 0.1f, 0.001f));
  }

  // A note opened and closed within one block gets one block of attack, then
  // releases; a release mid-attack stops the attack where it is.
  {
    Envelope env;
    const Coefficients c = make(1, 0.005f, 0.2f, 1.0f, 0.5f);
    for (int i = 0; i < 20; i++) env.process(c, false, false);
    env.process(c, false, true);
    const float peak = env.level();
    assert(peak > 0.25f && peak < 0.35f);
    env.process(c, false, false);
    assert(env.level() < peak);
    for (int i = 0; i < blocks(0.6f); i++) env.process(c, false, false);
    assert(env.level() < 0.001f);

    const Coefficients slow = make(1, 1.0f, 0.2f, 1.0f, 0.5f);
    env.process(slow, true, true);
    for (int i = 0; i < 10; i++) env.process(slow, true, false);
    const float held = env.level();
    env.process(slow, false, false);
    assert(env.level() < held);
  }

  // Trigger source: keys only ignore the input, input only ignores the keys,
  // both take either; every new threshold crossing retriggers.
  assert(sanitize(kTrigger, 1.4f) == 1.0f && sanitize(kTrigger, 3.0f) == kSpecs[kTrigger].defaultValue);
  assert(kSpecs[kTrigger].defaultValue == kTriggerBoth);
  {
    Envelope keys, input, both;
    const Coefficients k = make(1, 0.005f, 0.2f, 1.0f, 0.5f, kTriggerKeys);
    const Coefficients i = make(1, 0.005f, 0.2f, 1.0f, 0.5f, kTriggerInput);
    const Coefficients b = make(1, 0.005f, 0.2f, 1.0f, 0.5f, kTriggerBoth);
    for (int n = 0; n < 4; n++) {
      keys.processSources(k, false, false, true);
      input.processSources(i, true, n == 0, false);
      both.processSources(b, false, false, true);
    }
    assert(keys.level() == 0.0f);   // input ignored
    assert(input.level() == 0.0f);  // notes ignored
    assert(both.level() > 0.9f);    // input opened it
    Envelope env;
    for (int n = 0; n < 20; n++) env.processSources(i, false, false, true);  // held above: sustain
    assert(env.level() == 1.0f);
    for (int n = 0; n < blocks(0.6f); n++) env.processSources(i, false, false, false);  // below: release
    assert(env.level() < 0.001f);
    env.processSources(i, false, false, true);  // a new crossing restarts the attack
    assert(env.level() > 0.25f);
  }

  // Input detector: opens above the threshold, holds through the 6 dB of
  // hysteresis, closes once the follower falls below it.
  {
    const Coefficients c = make(1, 0.005f, 0.2f, 1.0f, 0.5f, kTriggerInput, -30.0f);
    InputDetector detector;
    assert(!detector.process(c, 0.02f));                   // -34 dB: below
    assert(detector.process(c, 0.04f));                    // -28 dB: opens
    assert(detector.process(c, 0.025f));                   // -32 dB: still open (hysteresis)
    int blocksOpen = 0;
    while (detector.process(c, 0.0f) && blocksOpen < 1000) blocksOpen++;
    assert(blocksOpen > 0 && blocksOpen < blocks(0.1f));   // closes within ~35 ms of silence
    assert(!detector.process(c, 0.025f));                  // -32 dB again: stays closed
  }

  // Switching on crossfades over kBypassFadeSeconds instead of jumping.
  {
    Envelope env;
    const Coefficients c = make(1, 0.01f, 0.2f, 1.0f, 0.5f);
    const float first = env.process(c, false, false);
    assert(first < 1.0f && first > 0.9f);
  }
  return 0;
}

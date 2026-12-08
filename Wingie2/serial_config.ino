#include "device_state.h"
#include "serial_response.h"

// Web 协议 mode 范围与固件模式枚举必须一致，防 get_settings limits 漂移
static_assert(POLY_MODE == wingie_config::kModeMin && LAST_MODE == wingie_config::kModeMax,
              "Web protocol mode limits drifted from firmware mode enum");
static_assert(wingie_config::kModeCycleMax == wingie_modes::kAllModesMask,
              "mode_cycle limits must cover every mode");

void apply_ratio_profile_to_dsp();
bool save_all_preferences();
#if MIDI_DIAGNOSTICS
void serviceMidiDiagnosticsByte(char value);
#endif

namespace {

const char *kRatioProfileKey = "ratio_profile";
char serialConfigFrame[wingie_serial::kMaxFrameBytes + 1];
size_t serialConfigLength = 0;
bool serialConfigActive = false;
bool serialConfigOverflow = false;

const char *parseErrorCode(wingie_serial::ParseErrorCode code) {
  switch (code) {
    case wingie_serial::kParseUnsupportedVersion:
      return "unsupported_version";
    case wingie_serial::kParseUnknownOperation:
      return "unknown_operation";
    case wingie_serial::kParseFrameTooLarge:
      return "frame_too_large";
    default:
      return "invalid_json";
  }
}

void writeProtocolLine(const char *data, size_t length) {
  char frame[wingie_serial::kMaxFrameBytes + 3];
  frame[0] = '<';
  memcpy(frame + 1, data, length);
  frame[length + 1] = '\n';
  Serial.write(reinterpret_cast<const uint8_t *>(frame), length + 2);
}

void sendJson(wingie_serial::JsonResponse &response) {
  if (!response.valid) {
    char fallback[80];
    const size_t length = wingie_serial::encodeResponseTooLarge(fallback, sizeof(fallback));
    writeProtocolLine(fallback, length);
    return;
  }
  writeProtocolLine(response.data, response.length);
}

void sendError(uint32_t id, const char *code, const char *field, const char *message) {
  wingie_serial::JsonResponse response;
  wingie_serial::encodeError(response, id, code, field, message);
  sendJson(response);
}

byte caveSideIndex(const char *side) {
  return strcmp(side, "right") == 0 ? 1 : 0;
}

byte activeCaveBank(byte ch) {
  return static_cast<byte>(max(0, min(2, oct[ch] + 1)));
}

void caveStorageKey(char *key, size_t capacity, byte ch, byte bank, bool unquantized) {
  snprintf(key, capacity, unquantized ? "cu2_%c_%u" : "cv2_%c_%u", ch ? 'r' : 'l', bank);
}

bool loadCaveBankV2(Preferences &store, byte ch, byte bank, bool unquantized) {
  char key[12];
  caveStorageKey(key, sizeof(key), ch, bank, unquantized);
  if (store.getBytesLength(key) != sizeof(wingie_config::CaveBankStorage)) return false;

  wingie_config::CaveBankStorage storage;
  if (store.getBytes(key, &storage, sizeof(storage)) != sizeof(storage)) return false;
  wingie_config::CaveBankState decoded;
  if (!wingie_config::decodeCaveBank(storage, decoded)) return false;

  uint16_t legacyFrequencies[wingie_config::kRatioCount];
  bool legacyMute[wingie_config::kRatioCount] = {};
  for (byte index = 0; index < wingie_config::kRatioCount; index++) {
    legacyFrequencies[index] = static_cast<uint16_t>(lroundf(
        unquantized ? cm_freq_stored_unq[ch][bank][index] : cm_freq[ch][bank][index]));
    if (!unquantized) legacyMute[index] = cm_ms[ch][bank][index];
  }
  if (!wingie_config::caveBankMatchesLegacy(
          decoded, legacyFrequencies, legacyMute, wingie_config::kRatioCount)) return false;

  for (byte index = 0; index < wingie_config::kRatioCount; index++) {
    if (unquantized) {
      cm_freq_stored_unq[ch][bank][index] = decoded.frequencies[index];
    } else {
      cm_freq[ch][bank][index] = decoded.frequencies[index];
      cm_freq_prev[ch][bank][index] = decoded.frequencies[index];
      cm_ms[ch][bank][index] = decoded.mute[index];
      cm_ms_prev[ch][bank][index] = decoded.mute[index];
    }
  }
  if (unquantized) {
    unquantized_cave_config_dirty[ch][bank] = false;
    unquantized_cave_storage_migration_pending[ch][bank] = false;
  } else {
    cave_config_revision[ch][bank] = decoded.revision;
    cave_config_dirty[ch][bank] = false;
    cave_storage_migration_pending[ch][bank] = false;
  }
  return true;
}

bool saveCaveBankV2(Preferences &store, byte ch, byte bank, bool unquantized,
                    const wingie_config::CaveBankState &state) {
  wingie_config::CaveBankStorage encoded;
  if (!wingie_config::encodeCaveBank(state, encoded)) return false;
  char key[12];
  caveStorageKey(key, sizeof(key), ch, bank, unquantized);
  if (store.putBytes(key, &encoded, sizeof(encoded)) != sizeof(encoded)) return false;

  wingie_config::CaveBankStorage verified;
  if (store.getBytes(key, &verified, sizeof(verified)) != sizeof(verified)) return false;
  wingie_config::CaveBankState decoded;
  if (!wingie_config::decodeCaveBank(verified, decoded) || decoded.revision != state.revision) return false;
  for (byte index = 0; index < wingie_config::kRatioCount; index++) {
    if (fabsf(decoded.frequencies[index] - state.frequencies[index]) > 0.0051f ||
        decoded.mute[index] != state.mute[index]) return false;
  }
  return true;
}

bool generalSettingsAreDirty() {
  if (tuning_preferences_dirty) return true;
  for (byte index = 0; index < kDirtyCount; index++) {
    if (dirty[index]) return true;
  }
  return false;
}

bool configurationIsDirty() {
  if (generalSettingsAreDirty() || ratio_profile.dirty) return true;
  for (byte ch = 0; ch < 2; ch++) {
    for (byte bank = 0; bank < wingie_config::kCaveBankCount; bank++) {
      if (cave_config_dirty[ch][bank] || cave_storage_migration_pending[ch][bank]) return true;
      if (unq_caves_store &&
          (unquantized_cave_config_dirty[ch][bank] ||
           unquantized_cave_storage_migration_pending[ch][bank])) return true;
    }
  }
  return false;
}

float clampParameter(float value, float minimum, float maximum) {
  if (value < minimum) return minimum;
  if (value > maximum) return maximum;
  return value;
}

bool quantizeParameter(float value, float minimum, float maximum, float step, float &canonical) {
  if (!isfinite(value)) return false;
  const float clipped = clampParameter(value, minimum, maximum);
  canonical = minimum + roundf((clipped - minimum) / step) * step;
  canonical = clampParameter(canonical, minimum, maximum);
  return true;
}

bool quantizeIntegerParameter(float value, int minimum, int maximum, int &canonical) {
  if (!isfinite(value)) return false;
  if (value <= minimum) canonical = minimum;
  else if (value >= maximum) canonical = maximum;
  else canonical = static_cast<int>(lroundf(value));
  return true;
}

void setWebTuning(int tuning) {
  set_alt_tuning(tuning, false);
  tuning_preferences_dirty = true;
  apply_note_profiles_to_dsp();
}

bool applyScalarParameter(const wingie_serial::Request &request, float &canonical, bool &cavesChanged) {
  if (strcmp(request.target, "left") == 0 || strcmp(request.target, "right") == 0) {
    const byte ch = strcmp(request.target, "right") == 0 ? 1 : 0;
    if (strcmp(request.name, "mode") == 0) {
      int mode = wingie_config::kModeMin;
      if (!quantizeIntegerParameter(request.value, wingie_config::kModeMin, wingie_config::kModeMax, mode))
        return false;
      bool changed = false;
      taskENTER_CRITICAL(&g_deviceMux);
      if (Mode[ch] != mode) {
        Mode[ch] = mode;
        changed = true;
      }
      taskEXIT_CRITICAL(&g_deviceMux);
      if (changed) apply_channel_mode_change(ch);
      canonical = Mode[ch];
      return true;
    }

    int performanceIndex = -1;
    const char *parameterName = nullptr;
    float minimum = 0.0f;
    float maximum = 1.0f;
    if (strcmp(request.name, "mix") == 0) {
      performanceIndex = MIX;
      parameterName = ch ? "mix1" : "mix0";
    } else if (strcmp(request.name, "decay") == 0) {
      performanceIndex = DECAY;
      parameterName = ch ? "/Wingie/right/decay" : "/Wingie/left/decay";
      minimum = 0.1f;
      maximum = 10.0f;
    } else if (strcmp(request.name, "volume") == 0) {
      performanceIndex = VOL;
      parameterName = ch ? "volume1" : "volume0";
    }
    if (performanceIndex >= 0) {
      if (!isfinite(request.value)) return false;
      canonical = clampParameter(request.value, minimum, maximum);
      potValSampled[performanceIndex] = potValRealtime[performanceIndex];
      realtime_value_valid[performanceIndex] = false;
      if (performanceIndex == DECAY) {
        // 走压力基线路径：直写 DSP 会丢 fader_decay 基线，下一次 0xD0 boost 会用旧基线覆盖。
        set_fader_decay(ch, canonical);
      } else {
        dsp.setParamValue(parameterName, canonical);
      }
      return true;
    }

    if (strcmp(request.name, "threshold") == 0) {
      if (!quantizeParameter(request.value, wingie_config::kThresholdMin, wingie_config::kThresholdMax,
                             wingie_config::kThresholdStep, canonical))
        return false;
      float &threshold = ch ? right_thresh : left_thresh;
      if (fabsf(threshold - canonical) > 0.0001f) {
        threshold = canonical;
        dsp.setParamValue(ch ? "right_thresh" : "left_thresh", canonical);
        dirty[kDirtyLeftThreshold + ch] = true;
      }
      return true;
    }

    // Looper state, as MIDI CC 80: 0 bypass/stop (loop kept), 1 new recording,
    // 2 playback, 3 overdub, 4 clear. Applied by the audio task on its next block.
    // Out-of-range values are refused rather than clamped: a clamp would turn
    // any value above 4 into a clear.
    if (strcmp(request.name, "looper_state") == 0) {
      if (!isfinite(request.value) || request.value < -0.5f || request.value > 4.5f) return false;
      const int state = static_cast<int>(lroundf(request.value));
      dsp.setLooperControl(ch, 80, state);
      canonical = state;
      return true;
    }

    // Loop level, as MIDI CC 82: 0-1 in 1/127 steps. Kept in looperLevel[] so the
    // panel's G#/A# level steps continue from it. Runtime only.
    if (strcmp(request.name, "looper_level") == 0) {
      if (!isfinite(request.value)) return false;
      const float level = request.value < 0 ? 0 : (request.value > 1 ? 1 : request.value);
      looperLevel[ch] = static_cast<uint8_t>(lroundf(level * 127));
      dsp.setLooperControl(ch, 82, looperLevel[ch]);
      canonical = looperLevel[ch] / 127.0f;
      return true;
    }

    // Playback window, as MIDI CC 90/91 but continuous: share of the recording
    // (0-1, 1/10000 steps) where playback starts and ends. The audio task keeps it
    // at least ~13 ms long; a new recording or clear resets it to 0-1. Runtime only.
    const bool windowStart = strcmp(request.name, "looper_start") == 0;
    if (windowStart || strcmp(request.name, "looper_end") == 0) {
      if (!quantizeParameter(request.value, 0.0f, 1.0f, 0.0001f, canonical)) return false;
      dsp.setLooperWindow(ch, windowStart ? 0 : 1, canonical);
      return true;
    }

    // Side output filter, as MIDI CC 92-94: type 0 off, 1 low pass, 2 high pass,
    // 3 band pass; cutoff 20-16000 Hz (1 Hz steps); resonance 0-1. Runtime only.
    if (strcmp(request.name, "filter_type") == 0) {
      int type;
      if (!quantizeIntegerParameter(request.value, 0, wingie_loop::kFilterTypeCount - 1, type)) return false;
      dsp.setSideFilter(ch, type, -1, -1);
      canonical = type;
      return true;
    }
    if (strcmp(request.name, "filter_cutoff") == 0) {
      if (!quantizeParameter(request.value, wingie_loop::kFilterCutoffMin, wingie_loop::kFilterCutoffMax, 1.0f, canonical))
        return false;
      dsp.setSideFilter(ch, -1, canonical, -1);
      return true;
    }
    if (strcmp(request.name, "filter_resonance") == 0) {
      if (!quantizeParameter(request.value, 0.0f, 1.0f, 0.01f, canonical)) return false;
      dsp.setSideFilter(ch, -1, -1, canonical);
      return true;
    }
    // What the filter shapes, as MIDI CC 96: 0 the whole side, 1 the loop only. Runtime only.
    if (strcmp(request.name, "filter_target") == 0) {
      int target;
      if (!quantizeIntegerParameter(request.value, 0, wingie_loop::kFilterTargetCount - 1, target)) return false;
      dsp.setSideFilterTarget(ch, target);
      canonical = target;
      return true;
    }

    // Looper sound on sound (as MIDI CC 83): runtime only, back to 80% at power-on.
    if (strcmp(request.name, "sos") == 0) {
      if (!quantizeParameter(request.value, 0.0f, 1.0f, 0.01f, canonical)) return false;
      dsp.setLooperRetention(ch, canonical);
      return true;
    }

    // Looper speed as an interval step (as MIDI CC 86): 0-7, 4 is unison. Runtime only.
    if (strcmp(request.name, "speed_step") == 0) {
      int step;
      if (!quantizeIntegerParameter(request.value, 0, wingie_loop::kSpeedStepCount - 1, step)) return false;
      dsp.setLooperSpeed(ch, wingie_loop::kSpeedSteps[step]);
      canonical = step;
      return true;
    }

    // Looper speed mode (as MIDI CC 87): 0 varispeed, 1 pitch only, 2 tempo only. Runtime only.
    if (strcmp(request.name, "speed_mode") == 0) {
      int mode;
      if (!quantizeIntegerParameter(request.value, 0, wingie_loop::kSpeedModeCount - 1, mode)) return false;
      dsp.setLooperSpeedMode(ch, mode);
      canonical = mode;
      return true;
    }

    // Reverse playback (1), as MIDI CC 85 and the panel's B. Runtime only.
    if (strcmp(request.name, "looper_reverse") == 0) {
      int reverse;
      if (!quantizeIntegerParameter(request.value, 0, 1, reverse)) return false;
      dsp.setLooperControl(ch, 85, reverse ? 127 : 0);
      canonical = reverse;
      return true;
    }

    // Looper before (0) or after (1) the resonator, as MIDI CC 88. Runtime only.
    // Gate mode (0 off, 1 hold, 2 one-shot, 3 trigger: keys and notes play the loop
    // from its start), as MIDI CC 89.
    const bool post = strcmp(request.name, "looper_post") == 0;
    if (post || strcmp(request.name, "looper_gate") == 0) {
      int enabled;
      if (!quantizeIntegerParameter(request.value, 0, post ? 1 : wingie_loop::kGateModeCount - 1, enabled))
        return false;
      if (post) dsp.setLooperPost(ch, enabled);
      else dsp.setLooperGateMode(ch, enabled);
      canonical = enabled;
      return true;
    }

    // Random playhead (dual_looper.h): 0 off, 1 trigger (keys and notes jump to a random
    // point), 2 timed (jumps every looper_random_ms). Runtime only, like the gate.
    if (strcmp(request.name, "looper_random") == 0) {
      int mode;
      if (!quantizeIntegerParameter(request.value, wingie_loop::kRandomOff, wingie_loop::kRandomModeCount - 1, mode))
        return false;
      dsp.setLooperRandomMode(ch, mode);
      canonical = mode;
      return true;
    }
    // Random direction: each random jump also picks forward or reverse (0 off, 1 on).
    if (strcmp(request.name, "looper_random_dir") == 0) {
      int on;
      if (!quantizeIntegerParameter(request.value, 0, 1, on)) return false;
      dsp.setLooperRandomDirection(ch, on);
      canonical = on;
      return true;
    }
    if (strcmp(request.name, "looper_random_ms") == 0) {
      if (!quantizeParameter(request.value, wingie_loop::kRandomMsMin, wingie_loop::kRandomMsMax, 1.0f, canonical))
        return false;
      dsp.setLooperRandomMs(ch, canonical);
      return true;
    }

    if (strcmp(request.name, "pan") == 0) {
      if (!quantizeParameter(request.value, wingie_config::kPanMin, wingie_config::kPanMax,
                             wingie_config::kPanStep, canonical))
        return false;
      set_pan(ch, canonical);
      return true;
    }

    // Resonator envelope (resonator_env.h): env_on, env_attack, env_decay,
    // env_sustain, env_release. Saved.
    const int envField = wingie_env::fieldForName(request.name);
    if (envField >= 0) {
      const wingie_env::Spec &spec = wingie_env::kSpecs[envField];
      if (!quantizeParameter(request.value, spec.min, spec.max, spec.step, canonical)) return false;
      set_env_param(ch, envField, canonical);
      canonical = envSettings[ch][envField];
      return true;
    }

    // What the note keys play: 0 resonator, 1 loop, 2 both. Saved.
    if (strcmp(request.name, "key_target") == 0) {
      int target = wingie_config::kKeyTargetMin;
      if (!quantizeIntegerParameter(request.value, wingie_config::kKeyTargetMin,
                                    wingie_config::kKeyTargetMax, target))
        return false;
      set_key_target(ch, target);
      canonical = keyTarget[ch];
      return true;
    }
    return false;
  }

  if (strcmp(request.target, "shared") != 0) return false;
  if (strcmp(request.name, "a3_hz") == 0) {
    if (!quantizeParameter(request.value, wingie_config::kA3FrequencyMin, wingie_config::kA3FrequencyMax,
                           wingie_config::kA3FrequencyStep, canonical))
      return false;
    if (fabsf(a3_freq - canonical) > 0.0051f) {
      a3_freq = canonical;
      dsp.setParamValue("a3_freq", canonical);
      if (use_alt_tuning && alt_tuning_index >= 0) {
        cavesChanged = tune_caves();
      }
      apply_note_profiles_to_dsp();
      dirty[kDirtyA3Frequency] = true;
    }
    return true;
  }
  if (strcmp(request.name, "tuning") == 0) {
    int tuning = wingie_config::kTuningMin;
    if (!quantizeIntegerParameter(request.value, wingie_config::kTuningMin,
                                  wingie_config::kTuningMax, tuning))
      return false;
    if ((use_alt_tuning ? alt_tuning_index : -1) != tuning) {
      setWebTuning(tuning);
      cavesChanged = true;
    }
    canonical = use_alt_tuning ? alt_tuning_index : -1;
    return true;
  }
  if (strcmp(request.name, "pre_clip_gain") == 0 || strcmp(request.name, "post_clip_gain") == 0) {
    const bool post = strcmp(request.name, "post_clip_gain") == 0;
    const float minimum = post ? wingie_config::kPostClipGainMin : wingie_config::kPreClipGainMin;
    const float step = post ? wingie_config::kClipGainStep : wingie_config::kThresholdStep;
    if (!quantizeParameter(request.value, minimum, wingie_config::kClipGainMax, step, canonical)) return false;
    float &gain = post ? post_clip_gain : pre_clip_gain;
    if (fabsf(gain - canonical) > 0.0001f) {
      gain = canonical;
      dsp.setParamValue(post ? "post_clip_gain" : "pre_clip_gain", canonical);
      dirty[post ? kDirtyPostClipGain : kDirtyPreClipGain] = true;
    }
    return true;
  }

  const char *midiNames[3] = {"midi_left", "midi_right", "midi_both"};
  int *midiValues[3] = {&midi_ch_l, &midi_ch_r, &midi_ch_both};
  for (byte index = 0; index < 3; index++) {
    if (strcmp(request.name, midiNames[index]) != 0) continue;
    int midiValue = wingie_config::kMidiChannelMin;
    if (!quantizeIntegerParameter(request.value, wingie_config::kMidiChannelMin,
                                  wingie_config::kMidiChannelMax, midiValue))
      return false;
    if (*midiValues[index] != midiValue) {
      *midiValues[index] = midiValue;
      dirty[kDirtyMidiLeft + index] = true;
    }
    canonical = *midiValues[index];
    return true;
  }
  if (strcmp(request.name, "mpe_enabled") == 0) {
    int enabled = wingie_config::kMpeEnabledMin;
    if (!quantizeIntegerParameter(request.value, wingie_config::kMpeEnabledMin,
                                  wingie_config::kMpeEnabledMax, enabled))
      return false;
    if (mpe_enabled != static_cast<bool>(enabled)) {
      mpe_enabled = enabled;
      configure_mpe_startup();
      dirty[kDirtyMpeEnabled] = true;
    }
    canonical = mpe_enabled ? 1.0f : 0.0f;
    return true;
  }
  if (strcmp(request.name, "line_input_mono") == 0) {
    int enabled = wingie_config::kLineInputMonoMin;
    if (!quantizeIntegerParameter(request.value, wingie_config::kLineInputMonoMin,
                                  wingie_config::kLineInputMonoMax, enabled))
      return false;
    if (line_input_mono != static_cast<bool>(enabled)) {
      line_input_mono = enabled;
      apply_line_input_mono();
      dirty[kDirtyLineInputMono] = true;
    }
    canonical = line_input_mono ? 1.0f : 0.0f;
    return true;
  }
  if (strcmp(request.name, "looper_latch") == 0) {
    int enabled = wingie_config::kLooperLatchMin;
    if (!quantizeIntegerParameter(request.value, wingie_config::kLooperLatchMin,
                                  wingie_config::kLooperLatchMax, enabled))
      return false;
    // The control task unlocks a latched layer when this turns off.
    if (looper_latch != static_cast<bool>(enabled)) {
      looper_latch = enabled;
      dirty[kDirtyLooperLatch] = true;
    }
    canonical = looper_latch ? 1.0f : 0.0f;
    return true;
  }
  if (strcmp(request.name, "mode_cycle") == 0) {
    int mask = wingie_config::kModeCycleMin;
    if (!quantizeIntegerParameter(request.value, wingie_config::kModeCycleMin,
                                  wingie_config::kModeCycleMax, mask))
      return false;
    if (mode_cycle != static_cast<uint32_t>(mask)) {
      mode_cycle = mask;
      dirty[kDirtyModeCycle] = true;
    }
    canonical = mode_cycle;
    return true;
  }
  // Master low cut (Hz, 0 off) and compressor (threshold dBFS, ratio n:1 with 1 off,
  // makeup dB) in the AC101 codec, mono bass (Hz, 0 off) in the DSP; applied by the
  // control task. Runtime only.
  {
    int *field = nullptr;
    int lo = 0, hi = 0;
    if (strcmp(request.name, "master_low_cut") == 0) {
      field = &masterDynamics.lowCut; lo = 0; hi = wingie_master::kLowCutMax;
    } else if (strcmp(request.name, "comp_threshold") == 0) {
      field = &masterDynamics.threshold; lo = wingie_master::kThresholdMin; hi = wingie_master::kThresholdMax;
    } else if (strcmp(request.name, "comp_ratio") == 0) {
      field = &masterDynamics.ratio; lo = wingie_master::kRatioMin; hi = wingie_master::kRatioMax;
    } else if (strcmp(request.name, "comp_makeup") == 0) {
      field = &masterDynamics.makeup; lo = wingie_master::kMakeupMin; hi = wingie_master::kMakeupMax;
    } else if (strcmp(request.name, "comp_attack") == 0) {
      field = &masterDynamics.attack; lo = wingie_master::kAttackMin; hi = wingie_master::kAttackMax;
    } else if (strcmp(request.name, "comp_release") == 0) {
      field = &masterDynamics.release; lo = wingie_master::kReleaseMin; hi = wingie_master::kReleaseMax;
    } else if (strcmp(request.name, "mono_bass") == 0) {
      field = &masterDynamics.monoBass; lo = 0; hi = wingie_master::kMonoBassMax;
    }
    if (field) {
      int value;
      if (!quantizeIntegerParameter(request.value, lo, hi, value)) return false;
      *field = value;
      masterDynamics = wingie_master::sanitize(masterDynamics);
      masterDynamicsPending = true;
      canonical = *field;
      return true;
    }
  }
  if (strcmp(request.name, "looper_live_input") == 0) {
    int enabled = wingie_config::kLooperLiveInputMin;
    if (!quantizeIntegerParameter(request.value, wingie_config::kLooperLiveInputMin,
                                  wingie_config::kLooperLiveInputMax, enabled))
      return false;
    if (looper_live_input != static_cast<bool>(enabled)) {
      looper_live_input = enabled;
      apply_looper_live_input();
      dirty[kDirtyLooperLiveInput] = true;
    }
    canonical = looper_live_input ? 1.0f : 0.0f;
    return true;
  }
  return false;
}

void sendSettings(uint32_t id) {
  wingie_serial::ChannelSettings left;
  left.mode = Mode[0];
  left.mix = dsp.getParamValue("mix0");
  left.decay = dsp.getParamValue("/Wingie/left/decay");
  left.volume = dsp.getParamValue("volume0");
  left.threshold = left_thresh;
  left.pan = pan[0];
  left.keyTarget = keyTarget[0];

  wingie_serial::ChannelSettings right;
  right.mode = Mode[1];
  right.mix = dsp.getParamValue("mix1");
  right.decay = dsp.getParamValue("/Wingie/right/decay");
  right.volume = dsp.getParamValue("volume1");
  right.threshold = right_thresh;
  right.pan = pan[1];
  right.keyTarget = keyTarget[1];

  wingie_serial::SharedSettings shared;
  shared.a3Hz = a3_freq;
  shared.tuning = use_alt_tuning ? alt_tuning_index : -1;
  shared.preClipGain = pre_clip_gain;
  shared.postClipGain = post_clip_gain;
  shared.midiLeft = midi_ch_l;
  shared.midiRight = midi_ch_r;
  shared.midiBoth = midi_ch_both;
  shared.mpeEnabled = mpe_enabled;
  shared.lineInputMono = line_input_mono;
  shared.looperLatch = looper_latch;
  shared.looperLiveInput = looper_live_input;
  shared.modeCycle = static_cast<int>(mode_cycle);

  wingie_serial::JsonResponse response;
  wingie_serial::encodeSettings(response, id, source, generalSettingsAreDirty(),
                                configurationIsDirty(), left, right, shared);
  sendJson(response);
}

void sendParameterResponse(uint32_t id, float value, bool cavesChanged) {
  wingie_serial::JsonResponse response;
  wingie_serial::encodeParameterResponse(response, id, value, generalSettingsAreDirty(), cavesChanged);
  sendJson(response);
}

void sendEnv(uint32_t id) {
  wingie_serial::EnvSnapshot snapshot;
  for (byte ch = 0; ch < 2; ch++)
    for (int field = 0; field < wingie_env::kFieldCount; field++) snapshot.values[ch][field] = envSettings[ch][field];
  wingie_serial::JsonResponse response;
  wingie_serial::encodeEnv(response, id, snapshot);
  sendJson(response);
}

void sendEnvLevel(uint32_t id) {
  wingie_serial::EnvMeter meters[2];
  for (byte ch = 0; ch < 2; ch++) {
    float peak = 0.0f, level = 0.0f;
    bool above = false, gate = false;
    dsp.resonatorEnvMeter(ch, peak, above, gate, level);
    meters[ch].inputDb = peak > 1e-6f ? 20.0f * log10f(peak) : -120.0f;
    meters[ch].inputAbove = above;
    meters[ch].gate = gate;
    meters[ch].level = level;
  }
  wingie_serial::JsonResponse response;
  wingie_serial::encodeEnvLevel(response, id, meters);
  sendJson(response);
}

void sendHello(uint32_t id) {
  wingie_serial::JsonResponse response;
  wingie_serial::encodeHello(response, id, WINGIE_FW_VERSION);
  sendJson(response);
}

void sendRatioProfile(uint32_t id) {
  wingie_serial::JsonResponse response;
  wingie_serial::encodeRatioProfile(response, id, ratio_profile.ratios,
                                    ratio_profile.revision, ratio_profile.dirty);
  sendJson(response);
}

void sendCaveBank(uint32_t id, byte ch, byte bank) {
  float frequencies[wingie_config::kRatioCount];
  bool mute[wingie_config::kRatioCount];
  uint32_t revision = 0;
  bool dirty = false;
  snapshot_cave_bank(ch, bank, frequencies, mute, &revision, &dirty);

  wingie_serial::JsonResponse response;
  wingie_serial::encodeCaveBank(response, id, ch ? "right" : "left", bank,
                                activeCaveBank(ch) == bank, frequencies, mute, revision, dirty);
  sendJson(response);
}

void sendStatus(uint32_t id) {
  wingie_serial::StatusSnapshot snapshot;
  snapshot.mode[0] = Mode[0];
  snapshot.mode[1] = Mode[1];
  snapshot.note[0] = currentNote[0];
  snapshot.note[1] = currentNote[1];
  snapshot.fundamentalHz[0] = configured_note_frequency(snapshot.note[0]);
  snapshot.fundamentalHz[1] = configured_note_frequency(snapshot.note[1]);
  snapshot.midiRx = midi_rx_count;
  snapshot.profileRevision = ratio_profile.revision;
  snapshot.activeBank[0] = activeCaveBank(0);
  snapshot.activeBank[1] = activeCaveBank(1);
  snapshot_cave_revisions(snapshot.caveRevision);

  wingie_serial::JsonResponse response;
  wingie_serial::encodeStatus(response, id, snapshot);
  sendJson(response);
}

void sendControlCounts(uint32_t id, bool reset) {
  if (reset) const_cast<ControlActivity &>(controlActivity) = ControlActivity{};

  wingie_serial::ControlCountsSnapshot snapshot;
  snapshot.midiRx = midi_rx_count;
  snapshot.note[0] = currentNote[0];
  snapshot.note[1] = currentNote[1];
  for (uint8_t keyIndex = 0; keyIndex < 12; keyIndex++) {
    snapshot.key[0][keyIndex] = controlActivity.key[0][keyIndex];
    snapshot.key[1][keyIndex] = controlActivity.key[1][keyIndex];
  }
  snapshot.modeButton[0] = controlActivity.modeButton[0];
  snapshot.modeButton[1] = controlActivity.modeButton[1];
  snapshot.octButton[0][0] = controlActivity.octButton[0][0];
  snapshot.octButton[0][1] = controlActivity.octButton[0][1];
  snapshot.octButton[1][0] = controlActivity.octButton[1][0];
  snapshot.octButton[1][1] = controlActivity.octButton[1][1];
  snapshot.sourceSwitch = controlActivity.sourceSwitch;
  snapshot.pot[0] = controlActivity.pot[0];
  snapshot.pot[1] = controlActivity.pot[1];
  snapshot.pot[2] = controlActivity.pot[2];

  wingie_serial::JsonResponse response;
  wingie_serial::encodeControlCounts(response, id, snapshot);
  sendJson(response);
}

// Loop Monitor reads. The note loopers belong to the control task and the audio
// loops to the audio task; these snapshots may be slightly torn, which only
// affects the display.
void sendLoopStatus(uint32_t id) {
  wingie_serial::LoopStatusSnapshot snapshot;
  const uint32_t now = millis();
  snapshot.ms = now;
  snapshot.lineInputMono = line_input_mono;
  snapshot.looperLatch = looper_latch ? (looperLatched ? 2 : 1) : 0;
  snapshot.looperLiveInput = looper_live_input;
  snapshot.master = masterDynamics;
  snapshot.threshold[0] = left_thresh;
  snapshot.threshold[1] = right_thresh;
  snapshot.preClipGain = pre_clip_gain;
  snapshot.postClipGain = post_clip_gain;
  snapshot.lineMonoActive = line_input_mono_active;
  snapshot.sourceLine = source;
  // One monitor at a time: the read position lives here, not per client.
  static uint32_t levelsRead = 0;
  uint8_t levels[4][wingie_loop::LevelMeter::kSize];
  snapshot.levelCount = dsp.readLevels(levelsRead, levels, wingie_serial::kLoopLevelEntries);
  for (byte ch = 0; ch < 4; ch++) memcpy(snapshot.levels[ch], levels[ch], snapshot.levelCount);
  snapshot.frameRate = 44100 / wingie_loop::Loop::rateDivision();  // dsp runs at 44.1 kHz
  for (byte ch = 0; ch < 2; ch++) {
    wingie_loop::LoopView view;
    dsp.looperView(ch, view);
    wingie_serial::LoopSideSnapshot &side = snapshot.side[ch];
    side.audioState = view.state;
    side.length = view.length;
    side.position = view.position;
    side.capacity = view.capacity;
    side.speed = view.speed;
    side.level = view.level;
    side.reverse = view.reverse;
    side.retention = view.retention;
    side.speedMode = view.speedMode;
    side.post = view.post;
    side.gate = view.gate;
    side.random = view.random;
    side.randomMs = (int)lroundf(view.randomMs);
    side.randomDirection = view.randomDirection;
    side.flipped = view.flipped;
    side.start = view.start;
    side.end = view.end;
    side.filterType = view.filterType;
    side.filterCutoff = view.filterCutoff;
    side.filterResonance = view.filterResonance;
    side.filterTarget = view.filterTarget;
    const wingie_loop::NoteLoop &notes = noteLoop[ch];
    side.notesState = notes.state();
    side.noteCount = notes.count();
    side.notesLengthMs = notes.lengthMs();
    side.notesPositionMs = notes.positionMs(now);
    side.notesRevision = notes.revision();
    side.mode = Mode[ch];
    side.octave = oct[ch];
    side.note = currentNote[ch];
    side.keys = static_cast<uint16_t>(allKeys[ch] & 0x0fff);
    // Static names: the decay paths are too long for std::string's inline buffer.
    static const std::string kMix[2] = {"mix0", "mix1"};
    static const std::string kDecay[2] = {"/Wingie/left/decay", "/Wingie/right/decay"};
    static const std::string kVolume[2] = {"volume0", "volume1"};
    side.mix = dsp.getParamValue(kMix[ch]);
    side.decay = dsp.getParamValue(kDecay[ch]);
    side.volume = dsp.getParamValue(kVolume[ch]);
    side.pan = pan[ch];
    side.keyTarget = keyTarget[ch];
  }
  wingie_serial::JsonResponse response;
  wingie_serial::encodeLoopStatus(response, id, snapshot);
  sendJson(response);
}

void sendLoopWave(uint32_t id, const char *sideName) {
  const byte ch = caveSideIndex(sideName);
  wingie_loop::LoopView view;
  dsp.looperView(ch, view);
  uint8_t peaks[wingie_serial::kLoopWaveBuckets];
  dsp.looperPeaks(ch, peaks, wingie_serial::kLoopWaveBuckets);
  wingie_serial::JsonResponse response;
  wingie_serial::encodeLoopWave(response, id, ch ? "right" : "left", view.state, view.length,
                                view.capacity, peaks, wingie_serial::kLoopWaveBuckets);
  sendJson(response);
}

void sendLoopNotes(uint32_t id, const char *sideName, uint16_t offset) {
  const byte ch = caveSideIndex(sideName);
  const wingie_loop::NoteLoop &notes = noteLoop[ch];
  const uint32_t revision = notes.revision();
  const uint16_t total = notes.count();
  uint32_t times[wingie_serial::kLoopNotesPage];
  uint8_t keys[wingie_serial::kLoopNotesPage];
  size_t count = 0;
  for (uint16_t i = offset; i < total && count < wingie_serial::kLoopNotesPage; i++, count++) {
    times[count] = notes.eventTime(i);
    keys[count] = notes.eventKey(i);
  }
  wingie_serial::JsonResponse response;
  wingie_serial::encodeLoopNotes(response, id, ch ? "right" : "left", notes.state(), total,
                                 notes.lengthMs(), revision, offset, times, keys, count);
  sendJson(response);
}

void sendQueued(uint32_t id, const char *operation, uint32_t revision) {
  wingie_serial::JsonResponse response;
  wingie_serial::encodeQueued(response, id, operation, revision);
  sendJson(response);
}

void applyCaveBank(byte ch, byte bank) {
  if (Mode[ch] != CAVE_MODE || activeCaveBank(ch) != bank) return;
  apply_cave_bank_to_dsp(ch, bank);
}

void processSerialConfigFrame() {
  wingie_serial::Request request;
  memset(&request, 0, sizeof(request));
  wingie_serial::ParseError parseError;
  if (!wingie_serial::parseRequestLine(serialConfigFrame, serialConfigLength, request, parseError)) {
    sendError(request.id, parseErrorCode(parseError.code), nullptr, nullptr);
    return;
  }
  if (!serial_config_ready) {
    sendError(request.id, "busy", nullptr, "configuration is still loading");
    return;
  }

  switch (request.operation) {
    case wingie_serial::kOperationHello:
      sendHello(request.id);
      return;
    case wingie_serial::kOperationGet:
      sendRatioProfile(request.id);
      return;
    case wingie_serial::kOperationGetSettings:
      sendSettings(request.id);
      return;
    case wingie_serial::kOperationGetEnv:
      sendEnv(request.id);
      return;
    case wingie_serial::kOperationEnvLevel:
      sendEnvLevel(request.id);
      return;
    case wingie_serial::kOperationStatus:
      sendStatus(request.id);
      return;
    case wingie_serial::kOperationGetControls:
      sendControlCounts(request.id, request.reset);
      return;
    case wingie_serial::kOperationLoopStatus:
      sendLoopStatus(request.id);
      return;
    case wingie_serial::kOperationLoopWave:
      sendLoopWave(request.id, request.side);
      return;
    case wingie_serial::kOperationLoopNotes:
      sendLoopNotes(request.id, request.side, request.offset);
      return;
    case wingie_serial::kOperationGetCave: {
      const byte ch = caveSideIndex(request.side);
      sendCaveBank(request.id, ch, request.bank);
      return;
    }
    case wingie_serial::kOperationSet: {
      if (request.hasExpectedRevision && request.expectedRevision != ratio_profile.revision) {
        sendError(request.id, "revision_conflict", "expected_revision", nullptr);
        return;
      }
      if (!wingie_config::validateRatios(request.ratios, wingie_config::kRatioCount)) {
        sendError(request.id, "invalid_ratio", "ratios", nullptr);
        return;
      }
      for (uint8_t index = 0; index < wingie_config::kRatioCount; index++) {
        uint32_t ratioMilli = 0;
        wingie_config::ratioToMilli(request.ratios[index], ratioMilli);
        ratio_profile.ratios[index] = static_cast<float>(ratioMilli) / wingie_config::kRatioScale;
      }
      ratio_profile.revision++;
      ratio_profile.dirty = true;
      apply_ratio_profile_to_dsp();
      sendQueued(request.id, "set", ratio_profile.revision);
      return;
    }
    case wingie_serial::kOperationSetCave: {
      const byte ch = caveSideIndex(request.side);
      uint32_t currentRevision = 0;
      snapshot_cave_revision(ch, request.bank, &currentRevision);
      if (request.hasExpectedRevision && request.expectedRevision != currentRevision) {
        sendError(request.id, "revision_conflict", "expected_revision", nullptr);
        return;
      }
      if (!wingie_config::validateCaveBank(request.frequencies, request.mute, wingie_config::kRatioCount)) {
        sendError(request.id, "invalid_cave_bank", "frequencies", nullptr);
        return;
      }
      float frequencies[wingie_config::kRatioCount];
      for (uint8_t index = 0; index < wingie_config::kRatioCount; index++) {
        uint32_t frequencyCentiHz = 0;
        wingie_config::caveFrequencyToCentiHz(request.frequencies[index], frequencyCentiHz);
        frequencies[index] = static_cast<float>(frequencyCentiHz) / wingie_config::kCaveFrequencyScale;
      }
      uint32_t revision = 0;
      if (!set_cave_bank_atomic(ch, request.bank, frequencies, request.mute,
                                request.hasExpectedRevision, request.expectedRevision, &revision)) {
        sendError(request.id, "revision_conflict", "expected_revision", nullptr);
        return;
      }
      applyCaveBank(ch, request.bank);
      sendQueued(request.id, "set_cave", revision);
      return;
    }
    case wingie_serial::kOperationSetParam: {
      float canonical = 0.0f;
      bool cavesChanged = false;
      if (!applyScalarParameter(request, canonical, cavesChanged)) {
        sendError(request.id, "invalid_parameter", request.name, nullptr);
        return;
      }
      sendParameterResponse(request.id, canonical, cavesChanged);
      return;
    }
    case wingie_serial::kOperationSave: {
      if (!save_all_preferences()) {
        sendError(request.id, "save_failed", nullptr, nullptr);
        return;
      }
      wingie_serial::JsonResponse response;
      wingie_serial::encodeSaveOk(response, request.id);
      sendJson(response);
      led_blink = 5;
      led_blink_color = ledColor[POLY_MODE];
      led_flash_timer = millis();
      return;
    }
    case wingie_serial::kOperationReset: {
      if (request.hasExpectedRevision && request.expectedRevision != ratio_profile.revision) {
        sendError(request.id, "revision_conflict", "expected_revision", nullptr);
        return;
      }
      const uint32_t nextRevision = ratio_profile.revision + 1;
      wingie_config::setFactoryRatios(ratio_profile);
      ratio_profile.revision = nextRevision;
      ratio_profile.dirty = true;
      apply_ratio_profile_to_dsp();
      sendQueued(request.id, "reset", ratio_profile.revision);
      return;
    }
    default:
      sendError(request.id, "unknown_operation", nullptr, nullptr);
      return;
  }
}

}  // namespace

bool load_cave_bank_from_preferences(Preferences &store, byte ch, byte bank, bool unquantized) {
  return loadCaveBankV2(store, ch, bank, unquantized);
}

void apply_ratio_profile_to_dsp() {
  for (byte ch = 0; ch < 2; ch++) {
    if (Mode[ch] == RATIO_MODE) {
      apply_all_ratio_voice_pitch(ch);
    } else if (Mode[ch] == CUSTOM_MODE) {
      apply_pitched_mode_channel(ch, currentNote[ch]);
    }
  }
}

void load_ratio_profile_from_preferences() {
  wingie_config::setFactoryRatios(ratio_profile);
  if (prefs.getBytesLength(kRatioProfileKey) == sizeof(wingie_config::RatioProfileStorage)) {
    wingie_config::RatioProfileStorage storage;
    if (prefs.getBytes(kRatioProfileKey, &storage, sizeof(storage)) == sizeof(storage)) {
      wingie_config::RatioProfileState loaded;
      if (wingie_config::decodeRatioProfile(storage, loaded)) ratio_profile = loaded;
    }
  }
  apply_ratio_profile_to_dsp();
}

bool save_unquantized_cave_preferences(Preferences &store) {
  bool saved = true;
  for (byte ch = 0; ch < 2; ch++) {
    for (byte bank = 0; bank < wingie_config::kCaveBankCount; bank++) {
      const bool shouldSave = unquantized_cave_config_dirty[ch][bank] ||
                              unquantized_cave_storage_migration_pending[ch][bank];
      if (!shouldSave) continue;
      const bool wasDirty = unquantized_cave_config_dirty[ch][bank];
      const bool wasMigrationPending = unquantized_cave_storage_migration_pending[ch][bank];
      unquantized_cave_config_dirty[ch][bank] = false;
      unquantized_cave_storage_migration_pending[ch][bank] = false;

      wingie_config::CaveBankState snapshot;
      memset(&snapshot, 0, sizeof(snapshot));
      for (byte voice = 0; voice < wingie_config::kRatioCount; voice++) {
        snapshot.frequencies[voice] = cm_freq_stored_unq[ch][bank][voice];
      }

      bool bankSaved = true;
      for (byte voice = 0; voice < wingie_config::kRatioCount; voice++) {
        char key[20];
        snprintf(key, sizeof(key), ch ? "r_cf_unq_%u_%u" : "l_cf_unq_%u_%u", bank, voice);
        const uint16_t legacyFrequency = static_cast<uint16_t>(lroundf(snapshot.frequencies[voice]));
        if (!store.putUShort(key, legacyFrequency)) bankSaved = false;
      }
      if (bankSaved && !saveCaveBankV2(store, ch, bank, true, snapshot)) bankSaved = false;

      bool unchanged = true;
      for (byte voice = 0; voice < wingie_config::kRatioCount; voice++) {
        if (fabsf(cm_freq_stored_unq[ch][bank][voice] - snapshot.frequencies[voice]) > 0.0001f) {
          unchanged = false;
        }
      }
      if (!bankSaved || !unchanged) {
        if (wasDirty || !unchanged) unquantized_cave_config_dirty[ch][bank] = true;
        if (wasMigrationPending) unquantized_cave_storage_migration_pending[ch][bank] = true;
        saved = false;
      }
    }
  }
  return saved;
}

bool save_ratio_and_cave_preferences(Preferences &store) {
  bool saved = true;
  if (ratio_profile.dirty) {
    ratio_profile.dirty = false;
    const wingie_config::RatioProfileState snapshot = ratio_profile;
    wingie_config::RatioProfileStorage storage;
    if (!wingie_config::encodeRatioProfile(snapshot, storage) ||
        store.putBytes(kRatioProfileKey, &storage, sizeof(storage)) != sizeof(storage)) {
      ratio_profile.dirty = true;
      saved = false;
    }
  }

  for (byte ch = 0; ch < 2; ch++) {
    for (byte bank = 0; bank < wingie_config::kCaveBankCount; bank++) {
      const bool shouldSave = cave_config_dirty[ch][bank] || cave_storage_migration_pending[ch][bank];
      if (!shouldSave) continue;
      const bool wasDirty = cave_config_dirty[ch][bank];
      const bool wasMigrationPending = cave_storage_migration_pending[ch][bank];
      cave_config_dirty[ch][bank] = false;
      cave_storage_migration_pending[ch][bank] = false;

      wingie_config::CaveBankState snapshot;
      memset(&snapshot, 0, sizeof(snapshot));
      for (byte voice = 0; voice < wingie_config::kRatioCount; voice++) {
        snapshot.frequencies[voice] = cm_freq[ch][bank][voice];
        snapshot.mute[voice] = cm_ms[ch][bank][voice];
      }
      snapshot.revision = cave_config_revision[ch][bank];

      bool bankSaved = true;
      for (byte voice = 0; voice < wingie_config::kRatioCount; voice++) {
        char key[16];
        snprintf(key, sizeof(key), ch ? "r_cf_%u_%u" : "l_cf_%u_%u", bank, voice);
        const uint16_t legacyFrequency = static_cast<uint16_t>(lroundf(snapshot.frequencies[voice]));
        if (!store.putUShort(key, legacyFrequency)) bankSaved = false;
        snprintf(key, sizeof(key), ch ? "r_cms_%u_%u" : "l_cms_%u_%u", bank, voice);
        if (!store.putBool(key, snapshot.mute[voice])) bankSaved = false;
      }
      if (bankSaved && !saveCaveBankV2(store, ch, bank, false, snapshot)) bankSaved = false;

      bool unchanged = cave_config_revision[ch][bank] == snapshot.revision;
      for (byte voice = 0; voice < wingie_config::kRatioCount; voice++) {
        if (fabsf(cm_freq[ch][bank][voice] - snapshot.frequencies[voice]) > 0.0001f ||
            cm_ms[ch][bank][voice] != snapshot.mute[voice]) {
          unchanged = false;
        }
      }
      if (bankSaved && unchanged) {
        for (byte voice = 0; voice < wingie_config::kRatioCount; voice++) {
          cm_freq_prev[ch][bank][voice] = snapshot.frequencies[voice];
          cm_ms_prev[ch][bank][voice] = snapshot.mute[voice];
        }
      } else {
        if (wasDirty || !unchanged) cave_config_dirty[ch][bank] = true;
        if (wasMigrationPending) cave_storage_migration_pending[ch][bank] = true;
        saved = false;
      }
    }
  }

  return saved;
}

void service_serial_configuration() {
  while (Serial.available()) {
    const char value = static_cast<char>(Serial.read());
    if (serialConfigActive) {
      if (value == '\n') {
        if (!serialConfigOverflow) processSerialConfigFrame();
        else sendError(0, "frame_too_large", nullptr, nullptr);
        serialConfigActive = false;
        serialConfigOverflow = false;
        serialConfigLength = 0;
      } else if (value != '\r') {
        if (serialConfigLength < wingie_serial::kMaxFrameBytes) {
          serialConfigFrame[serialConfigLength++] = value;
          serialConfigFrame[serialConfigLength] = '\0';
        } else {
          serialConfigOverflow = true;
        }
      }
    } else if (value == '@') {
      serialConfigActive = true;
      serialConfigOverflow = false;
      serialConfigLength = 1;
      serialConfigFrame[0] = '@';
      serialConfigFrame[1] = '\0';
    } else {
#if MIDI_DIAGNOSTICS
      serviceMidiDiagnosticsByte(value);
#endif
    }
  }
}

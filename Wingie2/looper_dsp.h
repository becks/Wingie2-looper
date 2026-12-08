// Architecture extension; include after Faust dsp/decorator_dsp definitions.
#pragma once
#include "dual_looper.h"
#include "level_meter.h"
#include "speed_steps.h"
#include "side_filter.h"
#include "mono_bass.h"
#include "resonator_env.h"
#include <atomic>
#include <Arduino.h>
#include "esp_heap_caps.h"
// Set to 1 to dump the heap map at boot when retuning the allocation.
#ifndef LOOPER_MEM_DEBUG
#define LOOPER_MEM_DEBUG 0
#endif
// Audio-task CPU cycles per block, published about every 2 s for the serial
// log; build with -DLOOPER_PROFILE=1 to measure overdub headroom.
#ifndef LOOPER_PROFILE
#define LOOPER_PROFILE 0
#endif
#if LOOPER_PROFILE
#include <xtensa/hal.h>
#endif
class LooperDSP : public decorator_dsp {
  wingie_loop::Loop loop_[2];
  // Chunk pairs, one per channel, so both loops always get the same length.
  uint8_t* chunks_[2][wingie_loop::Loop::kMaxChunks] = {};
  size_t chunkCount_ = 0;
  std::atomic<int> command_[2] {{0}, {0}};
  std::atomic<float> speed_[2] {{1}, {1}}, level_[2] {{1}, {1}}, retention_[2] {{0.8f}, {0.8f}}, cross_[2] {{0}, {0}};
  std::atomic<int> speedMode_[2] {{0}, {0}};
  std::atomic<bool> reverse_[2] {{false}, {false}}, filled_[2] {{false}, {false}}, wrapped_[2] {{false}, {false}};
  std::atomic<bool> liveInput_ {false};
  // Loop after the resonator (records and plays its output) and gate mode, per side.
  std::atomic<bool> post_[2] {{false}, {false}};
  std::atomic<int> gateMode_[2] {{wingie_loop::kGateOff}, {wingie_loop::kGateOff}};
  // Gate sources holding it open (wingie_loop::GateSource bits) and a pending restart, per side.
  std::atomic<uint8_t> gateSources_[2] {{0}, {0}};
  std::atomic<bool> retrigger_[2] {{false}, {false}};
  // A Tap Sequencer step: moves a random-trigger playhead, leaves the gate alone.
  std::atomic<bool> randomKick_[2] {{false}, {false}};
  // Random playhead (dual_looper.h RandomMode) and the timed interval in ms.
  std::atomic<int> randomMode_[2] {{wingie_loop::kRandomOff}, {wingie_loop::kRandomOff}};
  std::atomic<float> randomMs_[2] {{wingie_loop::kRandomMsDefault}, {wingie_loop::kRandomMsDefault}};
  std::atomic<bool> randomDirection_[2] {{false}, {false}};
  // Playback window per side, shares of the recording; reset by a new recording or clear.
  std::atomic<float> windowStart_[2] {{0}, {0}}, windowEnd_[2] {{1}, {1}};
  // Output filter per side (output channel 0 = A/left, 1 = B/right), after the
  // resonator, pan and loops: type (wingie_loop::FilterType), cutoff Hz, resonance 0-1.
  wingie_loop::SideFilter filter_[2];
  std::atomic<int> filterType_[2] {{0}, {0}};
  std::atomic<float> filterCutoff_[2] {{1000}, {1000}}, filterResonance_[2] {{0}, {0}};
  // wingie_loop::FilterTarget per side: the whole side, or the loop's playback only
  // (filtered before the resonator when the loop is pre, after it when post).
  std::atomic<int> filterTarget_[2] {{wingie_loop::kFilterAll}, {wingie_loop::kFilterAll}};
  float wet_[64] = {};
  // Mono bass on the final output (Hz, 0 off), after the side filters.
  wingie_master::MonoBass monoBass_;
  std::atomic<int> monoBassHz_ {0};
  float feedback_[2][64] = {};
  // Resonator envelope per side: settings (wingie_env::Field order) from the
  // control task, recomputed into per-block steps when they change; gate
  // sources and a pending note-on from the keys and notes. Each block's level
  // goes to the Faust egN control (envZone_), which smooths it and scales the wet.
  std::atomic<float> envValues_[2][wingie_env::kFieldCount];
  std::atomic<bool> envChanged_[2] {{true}, {true}};
  std::atomic<uint8_t> envSources_[2] {{0}, {0}};
  std::atomic<bool> envRetrigger_[2] {{false}, {false}};
  wingie_env::Coefficients envCoefficients_[2];
  wingie_env::Envelope env_[2];
  FAUSTFLOAT* envZone_[2] = {nullptr, nullptr};
  wingie_env::InputDetector detector_[2];
  // For env_level: the detector's highest level and whether the input and the gate
  // were open since the last read, and the envelope level now (audio task writes).
  std::atomic<float> envInputPeak_[2] {{0}, {0}}, envLevel_[2] {{0}, {0}};
  std::atomic<bool> envInputSeen_[2] {{false}, {false}}, envGateSeen_[2] {{false}, {false}};
  wingie_loop::LevelMeter meter_;
  static constexpr uint32_t kCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
#if LOOPER_PROFILE
  static constexpr uint32_t kProfileBlocks = 1378;  // about 2 s of 64-sample blocks
  // Written only by the audio task; published through profOut_/profSeq_.
  uint32_t profBlocks_ = 0, profSumTotal_ = 0, profMaxTotal_ = 0;
  uint32_t profSumLoop_ = 0, profMaxLoop_ = 0, profBlockLoop_ = 0;
  std::atomic<uint32_t> profOut_[6] {};
  std::atomic<uint32_t> profSeq_ {0};
  uint32_t profSeen_ = 0;  // reader side only
#endif
  // The audio task (4096 B stack) and the control task (7168 B, created after
  // dsp.start()) need contiguous stacks after allocation: one block of this size is
  // held while the chunks are taken, then freed for them. Margin covers the TCBs.
  static constexpr size_t kTaskHole = 4096 + 7168 + 1024;
  // Heap left besides that hole for Preferences, the serial protocol and the
  // driver's small runtime allocations (measured ~3 KB), with margin for untested
  // paths. No PSRAM assumption.
  static constexpr size_t kHeapReserve = 8192;
  // Fallback when the hole cannot be held: the old contiguity rule.
  static constexpr size_t kMinLargestBlock = 16384;
  void releaseLastPair() {
    --chunkCount_;
    for (int ch=0; ch<2; ++ch) {
      heap_caps_free(chunks_[ch][chunkCount_]);
      chunks_[ch][chunkCount_] = nullptr;
    }
  }
public:
  explicit LooperDSP(dsp* inner) : decorator_dsp(inner) {
    for (int ch = 0; ch < 2; ++ch)
      for (int field = 0; field < wingie_env::kFieldCount; ++field)
        envValues_[ch][field].store(wingie_env::kSpecs[field].defaultValue);
  }
  ~LooperDSP() { while (chunkCount_) releaseLastPair(); }
  bool allocate() {
    if (chunkCount_) return true;
    const size_t chunk = wingie_loop::Loop::kChunkSize;
    Serial.printf("LOOPER_MEM before free=%u largest=%u min_free=%u reserve=%u min_largest=%u chunk=%u\n",
                  (unsigned)heap_caps_get_free_size(kCaps),
                  (unsigned)heap_caps_get_largest_free_block(kCaps),
                  (unsigned)heap_caps_get_minimum_free_size(kCaps),
                  (unsigned)kHeapReserve, (unsigned)kMinLargestBlock, (unsigned)chunk);
#if LOOPER_MEM_DEBUG
    heap_caps_print_heap_info(kCaps);
#endif
    void* hole = heap_caps_malloc(kTaskHole, kCaps);
    while (chunkCount_ < wingie_loop::Loop::kMaxChunks &&
           heap_caps_get_free_size(kCaps) >= kHeapReserve + 2*chunk) {
      uint8_t* a = (uint8_t*)heap_caps_malloc(chunk, kCaps);
      uint8_t* b = a ? (uint8_t*)heap_caps_malloc(chunk, kCaps) : nullptr;
      if (!b) {
        heap_caps_free(a);
        break;
      }
      chunks_[0][chunkCount_] = a;
      chunks_[1][chunkCount_] = b;
      ++chunkCount_;
    }
    if (hole) {
      heap_caps_free(hole);
    } else {
      while (chunkCount_ && heap_caps_get_largest_free_block(kCaps) < kMinLargestBlock)
        releaseLastPair();
    }
    if (!chunkCount_) {
      Serial.printf("LOOPER_MEM allocation_failed reason=insufficient_heap\n");
      return false;
    }
    for (int ch=0; ch<2; ++ch) loop_[ch].attach(chunks_[ch], chunkCount_);
    size_t frames = chunkCount_ * chunk;
    Serial.printf("LOOPER_MEM allocated=%u chunks_per_channel=%u frames_per_channel=%u seconds_per_channel=%.3f after_free=%u after_largest=%u\n",
                  (unsigned)(2*frames), (unsigned)chunkCount_, (unsigned)frames,
                  frames * wingie_loop::Loop::rateDivision() / (float)getSampleRate(),
                  (unsigned)heap_caps_get_free_size(kCaps),
                  (unsigned)heap_caps_get_largest_free_block(kCaps));
#if LOOPER_MEM_DEBUG
    heap_caps_print_heap_info(kCaps);
#endif
    return true;
  }
  // Loop Monitor reads, from the serial task while audio runs (display only).
  void view(int ch, wingie_loop::LoopView& out) const {
    if (ch < 0 || ch > 1) return;
    const wingie_loop::Loop& loop = loop_[ch];
    out.state = loop.state();
    out.length = loop.length();
    out.position = loop.position();
    out.capacity = loop.capacity();
    out.speed = std::max(wingie_loop::kSpeedMin, std::min(wingie_loop::kEngineSpeedMax, speed_[ch].load()));
    out.level = level_[ch].load();
    out.reverse = reverse_[ch].load();
    out.retention = retention_[ch].load();
    out.speedMode = speedMode_[ch].load();
    out.post = post_[ch].load();
    out.gate = gateMode_[ch].load();
    out.start = windowStart_[ch].load();
    out.end = windowEnd_[ch].load();
    out.random = randomMode_[ch].load();
    out.randomMs = randomMs_[ch].load();
    out.randomDirection = randomDirection_[ch].load();
    out.flipped = loop.flipped();
    out.filterType = filterType_[ch].load();
    out.filterCutoff = filterCutoff_[ch].load();
    out.filterResonance = filterResonance_[ch].load();
    out.filterTarget = filterTarget_[ch].load();
  }
  void setFilterTarget(int ch, int target) {
    if (ch >= 0 && ch < 2 && target >= 0 && target < wingie_loop::kFilterTargetCount) filterTarget_[ch].store(target);
  }
  void setFilterType(int ch, int type) {
    if (ch >= 0 && ch < 2 && type >= 0 && type < wingie_loop::kFilterTypeCount) filterType_[ch].store(type);
  }
  void setFilterCutoff(int ch, float hz) {
    if (ch < 0 || ch > 1 || !(hz == hz)) return;
    filterCutoff_[ch].store(std::max(wingie_loop::kFilterCutoffMin, std::min(wingie_loop::kFilterCutoffMax, hz)));
  }
  void setFilterResonance(int ch, float value) {
    if (ch >= 0 && ch < 2 && value == value) filterResonance_[ch].store(std::max(0.0f, std::min(1.0f, value)));
  }
  void peaks(int ch, uint8_t* out, size_t buckets) const {
    if (ch >= 0 && ch < 2) loop_[ch].peaks(out, buckets);
  }
  size_t readLevels(uint32_t& from, uint8_t out[][wingie_loop::LevelMeter::kSize], size_t max) const {
    return meter_.read(from, out, max);
  }
  // Share of the loop kept on each overdub pass ("sound on sound"), 0-1.
  void setRetention(int ch, float value) {
    if (ch >= 0 && ch < 2) retention_[ch].store(std::max(0.0f, std::min(1.0f, value)));
  }
  // Exact speed (pitch) ratio, for the interval steps; CC 81 stays continuous.
  void setSpeed(int ch, float value) {
    if (ch >= 0 && ch < 2)
      speed_[ch].store(std::max(wingie_loop::kSpeedMin, std::min(wingie_loop::kSpeedMax, value)));
  }
  // A note key's transposition (key_target.h): up to 4x.
  void setKeySpeed(int ch, float value) {
    if (ch >= 0 && ch < 2)
      speed_[ch].store(std::max(wingie_loop::kSpeedMin, std::min(wingie_loop::kEngineSpeedMax, value)));
  }
  // What the speed acts on: varispeed, pitch only or tempo only (SpeedMode).
  void setSpeedMode(int ch, int mode) {
    if (ch >= 0 && ch < 2 && mode >= 0 && mode < wingie_loop::kSpeedModeCount) speedMode_[ch].store(mode);
  }
  // Both sides: keep the live input audible (-6 dB) while a loop plays.
  void setLiveInput(bool on) { liveInput_.store(on); }
  void setMonoBass(int hz) {
    wingie_master::Settings s;
    s.monoBass = hz;
    monoBassHz_.store(wingie_master::sanitize(s).monoBass);
  }
  void setPost(int ch, bool on) { if (ch >= 0 && ch < 2) post_[ch].store(on); }
  void setGateMode(int ch, int mode) {
    if (ch >= 0 && ch < 2 && mode >= wingie_loop::kGateOff && mode < wingie_loop::kGateModeCount)
      gateMode_[ch].store(mode);
  }
  // Random playhead: mode (RandomMode) and the timed interval (ms, clamped).
  void setRandomMode(int ch, int mode) {
    if (ch >= 0 && ch < 2 && mode >= wingie_loop::kRandomOff && mode < wingie_loop::kRandomModeCount)
      randomMode_[ch].store(mode);
  }
  void setRandomDirection(int ch, bool on) { if (ch >= 0 && ch < 2) randomDirection_[ch].store(on); }
  void randomKick(int ch) { if (ch >= 0 && ch < 2) randomKick_[ch].store(true); }
  void setRandomMs(int ch, float ms) {
    if (ch < 0 || ch > 1 || !(ms == ms)) return;
    randomMs_[ch].store(std::max(wingie_loop::kRandomMsMin, std::min(wingie_loop::kRandomMsMax, ms)));
  }
  // Playback window edge (0 start, 1 end) as a share of the recording, 0-1.
  void setWindow(int ch, int edge, float value) {
    if (ch < 0 || ch > 1 || !(value == value)) return;
    value = std::max(0.0f, std::min(1.0f, value));
    (edge ? windowEnd_ : windowStart_)[ch].store(value);
  }
  // Faust egN controls the envelope writes, found by the Wingie2 constructor.
  void setEnvZones(FAUSTFLOAT* left, FAUSTFLOAT* right) { envZone_[0] = left; envZone_[1] = right; }
  void setEnv(int ch, int field, float value) {
    if (ch < 0 || ch > 1 || field < 0 || field >= wingie_env::kFieldCount) return;
    envValues_[ch][field].store(wingie_env::sanitize(field, value));
    envChanged_[ch].store(true);
  }
  // Envelope meter for env_level; the peak and the open flags restart at each read.
  void envMeter(int ch, float& inputPeak, bool& inputAbove, bool& gate, float& level) {
    if (ch < 0 || ch > 1) return;
    inputPeak = envInputPeak_[ch].exchange(0.0f);
    inputAbove = envInputSeen_[ch].exchange(false);
    gate = envGateSeen_[ch].exchange(false);
    level = envLevel_[ch].load();
  }
  // A key or note opens (and retriggers) or releases the side's envelope gate.
  void envNote(int ch, uint8_t source, bool on) {
    if (ch < 0 || ch > 1) return;
    if (on) {
      envSources_[ch].fetch_or(source);
      envRetrigger_[ch].store(true);
    } else {
      envSources_[ch].fetch_and((uint8_t)~source);
    }
  }
  // A gate source opens (and restarts the loop) or releases the side's gate.
  void gateNote(int ch, uint8_t source, bool on) {
    if (ch < 0 || ch > 1) return;
    if (on) {
      gateSources_[ch].fetch_or(source);
      retrigger_[ch].store(true);
    } else {
      gateSources_[ch].fetch_and((uint8_t)~source);
    }
  }
  bool takeFilled(int ch) { return ch >= 0 && ch < 2 && filled_[ch].exchange(false); }
  bool takeWrapped(int ch) { return ch >= 0 && ch < 2 && wrapped_[ch].exchange(false); }
  void control(int ch, int cc, int value) {
    if (ch < 0 || ch > 1) return;
    switch(cc) {
      case 80: command_[ch].store(value < 5 ? value : 0); break;
      case 81:
        speed_[ch].store(value <= 64 ? powf(2, (value-64)/64.0f)
                                     : powf(2, (value-64)/63.0f));
        break;
      case 82: level_[ch].store(value/127.0f); break;
      case 83: setRetention(ch, value/127.0f); break;
      case 87: setSpeedMode(ch, wingie_loop::speedModeFromCC(value)); break;
      case 86: setSpeed(ch, wingie_loop::kSpeedSteps[wingie_loop::speedStepFromCC(value)]); break;
      case 84: cross_[ch].store(0.25f * value/127.0f); break;
      case 85: reverse_[ch].store(value >= 64); break;
      case 88: post_[ch].store(value >= 64); break;
      case 89: gateMode_[ch].store(wingie_loop::gateModeFromCC(value)); break;
      case 90: setWindow(ch, 0, value/127.0f); break;
      case 91: setWindow(ch, 1, value/127.0f); break;
      case 92: setFilterType(ch, wingie_loop::filterTypeFromCC(value)); break;
      case 93: setFilterCutoff(ch, wingie_loop::filterCutoffFromCC(value)); break;
      case 94: setFilterResonance(ch, value/127.0f); break;
      case 96: setFilterTarget(ch, wingie_loop::filterTargetFromCC(value)); break;
    }
  }
  // Fills out[] with average/peak cycles per block (total, looper only) and the
  // two loop states; true once per published window.
  bool takeProfile(uint32_t out[6]) {
#if LOOPER_PROFILE
    uint32_t seq = profSeq_.load();
    if (seq == profSeen_) return false;
    profSeen_ = seq;
    for (int i=0; i<6; ++i) out[i] = profOut_[i].load();
    return true;
#else
    (void)out;
    return false;
#endif
  }
  void compute(int count, FAUSTFLOAT** inputs, FAUSTFLOAT** outputs) override {
#if LOOPER_PROFILE
    uint32_t start = xthal_get_ccount();
    profBlockLoop_ = 0;
    computeBlock(count, inputs, outputs);
    uint32_t total = xthal_get_ccount() - start;
    profSumTotal_ += total;
    profSumLoop_ += profBlockLoop_;
    if (total > profMaxTotal_) profMaxTotal_ = total;
    if (profBlockLoop_ > profMaxLoop_) profMaxLoop_ = profBlockLoop_;
    if (++profBlocks_ == kProfileBlocks) {
      profOut_[0].store(profSumTotal_ / kProfileBlocks);
      profOut_[1].store(profMaxTotal_);
      profOut_[2].store(profSumLoop_ / kProfileBlocks);
      profOut_[3].store(profMaxLoop_);
      profOut_[4].store(loop_[0].state());
      profOut_[5].store(loop_[1].state());
      profSeq_.fetch_add(1);
      profBlocks_ = profSumTotal_ = profMaxTotal_ = profSumLoop_ = profMaxLoop_ = 0;
    }
#else
    computeBlock(count, inputs, outputs);
#endif
    // Raw codec input and final output, for the Loop Monitor meters.
    const float* signals[4] = {inputs[0], inputs[1], outputs[0], outputs[1]};
    meter_.addBlock(signals, count);
  }
private:
  void processLoop(int ch, const float* input, float* output, int n, const float* speed,
                   const float* level, const float* retention, const float* cross,
                   const bool* reverse, const int* mode, bool captureFeedback, bool filterLoop) {
    // Pitch mode keeps the play position at 1x and shifts the grains; stretch
    // moves it at the speed while the grains keep the recorded pitch.
    float tempo, pitch;
    wingie_loop::speedModeRates(mode[ch], speed[ch], tempo, pitch);
    float step = tempo / wingie_loop::Loop::rateDivision();
    const float* feedback = captureFeedback ? feedback_[1-ch] : nullptr;
    // Loop-only filter: the playback comes out alone, is filtered and mixed back.
    loop_[ch].setWetOutput(filterLoop ? wet_ : nullptr);
    if (reverse[ch])
      loop_[ch].processReverse(input, output, n, step, level[ch], retention[ch], feedback, cross[ch], pitch);
    else
      loop_[ch].process(input, output, n, step, level[ch], retention[ch], feedback, cross[ch], pitch);
    if (filterLoop) {
      loop_[ch].setWetOutput(nullptr);
      runFilter(ch, wet_, n);
      for (int k = 0; k < n; ++k) output[k] += wet_[k];
    }
  }
  void runFilter(int ch, float* io, int n) {
    const float rate = (float)getSampleRate();
    filter_[ch].process(io, n, filterType_[ch].load(), filterCutoff_[ch].load(),
                        filterResonance_[ch].load(), rate > 0 ? rate : 44100.0f);
  }
  // Resonators and loops, then the side filters so they shape the whole side:
  // resonator, dry signal and loops (a side whose filter is on the loop only filters
  // inside processLoop instead); mono bass last, on the final stereo output (all
  // included in the profile's total).
  // Runs just before the Faust compute, on what is about to enter the resonators:
  // the codec input, or a loop placed before the resonator (with the live input
  // when it is kept), so a recorded hit reopens the envelope on every pass.
  void runEnvelopes(int count, FAUSTFLOAT** inputs) {
    const float rate = (float)getSampleRate();
    const float blockSeconds = count / (rate > 0 ? rate : 44100.0f);
    for (int ch = 0; ch < 2; ++ch) {
      if (!envZone_[ch]) continue;
      if (envChanged_[ch].exchange(false)) {
        float values[wingie_env::kFieldCount];
        for (int field = 0; field < wingie_env::kFieldCount; ++field) values[field] = envValues_[ch][field].load();
        envCoefficients_[ch] = wingie_env::coefficientsFor(values, blockSeconds);
      }
      // Measured whatever the trigger, so the monitor can show it (before the Faust
      // volume); it opens the gate only with Input or Both.
      float peak = 0.0f;
      for (int i = 0; i < count; ++i) peak = std::max(peak, fabsf(inputs[ch][i]));
      const bool inputAbove = detector_[ch].process(envCoefficients_[ch], peak);
      *envZone_[ch] = env_[ch].processSources(envCoefficients_[ch], envSources_[ch].load() != 0,
                                              envRetrigger_[ch].exchange(false), inputAbove);
      if (detector_[ch].level() > envInputPeak_[ch].load()) envInputPeak_[ch].store(detector_[ch].level());
      if (inputAbove) envInputSeen_[ch].store(true);
      if (env_[ch].gateOpen()) envGateSeen_[ch].store(true);
      envLevel_[ch].store(env_[ch].level());
    }
  }
  void computeBlock(int count, FAUSTFLOAT** inputs, FAUSTFLOAT** outputs) {
    bool filterLoop[2];
    for (int ch = 0; ch < 2; ++ch)
      filterLoop[ch] = filterTarget_[ch].load() == wingie_loop::kFilterLoop;
    computeLoops(count, inputs, outputs, filterLoop);
    for (int ch = 0; ch < 2; ++ch)
      if (!filterLoop[ch]) runFilter(ch, outputs[ch], count);
    const float rate = (float)getSampleRate();
    monoBass_.process(outputs[0], outputs[1], count, monoBassHz_.load(), rate > 0 ? rate : 44100.0f);
  }
  void computeLoops(int count, FAUSTFLOAT** inputs, FAUSTFLOAT** outputs, const bool* filterLoop) {
    float speed[2], level[2], retention[2], cross[2];
    bool reverse[2], post[2];
    int mode[2];
    const bool liveInput = liveInput_.load();
    const float sampleRate = (float)getSampleRate();
    const float rate = sampleRate > 0 ? sampleRate : 44100.0f;
    for (int ch=0; ch<2; ++ch) {
      int command = command_[ch].exchange(-1);
      if (command == 1 || command == 4) { windowStart_[ch].store(0); windowEnd_[ch].store(1); }
      loop_[ch].setWindow(windowStart_[ch].load(), windowEnd_[ch].load());
      if (command >= 0) loop_[ch].command(command);
      speed[ch]=std::max(wingie_loop::kSpeedMin, std::min(wingie_loop::kEngineSpeedMax, speed_[ch].load()));
      loop_[ch].setRandomDirection(randomDirection_[ch].load());
      // Random direction plays the set direction reversed after a flipped jump.
      reverse[ch]=reverse_[ch].load() != loop_[ch].flipped();
      mode[ch]=speedMode_[ch].load();
      level[ch]=level_[ch].load();
      retention[ch]=retention_[ch].load(); cross[ch]=cross_[ch].load();
      loop_[ch].setLiveInput(liveInput);
      post[ch] = post_[ch].load();
      loop_[ch].setPost(post[ch]);
      loop_[ch].setGate(gateMode_[ch].load(), gateSources_[ch].load() != 0);
      loop_[ch].setRandom(randomMode_[ch].load(), (int32_t)(randomMs_[ch].load() * 0.001f * rate));
      if (retrigger_[ch].exchange(false)) loop_[ch].retrigger();
      if (randomKick_[ch].exchange(false)) loop_[ch].randomTrigger();
    }
    bool active[2] = {loop_[0].active(), loop_[1].active()};
    if (!active[0] && !active[1]) {
      runEnvelopes(count, inputs);
      fDSP->compute(count, inputs, outputs);
      return;
    }
    bool captureFeedback = cross[0] > 0 || cross[1] > 0;
    // Driver buffers are 64 samples; chunking also supports other block sizes.
    for (int offset=0; offset<count; offset+=64) {
      int n=std::min(64, count-offset);
      FAUSTFLOAT storage[2][64];
      // A loop before the resonator feeds it through storage; one after it
      // reads the output channel (after pan) and writes it back in place.
      bool pre[2] = {active[0] && !post[0], active[1] && !post[1]};
      FAUSTFLOAT *in[2]={pre[0] ? storage[0] : inputs[0]+offset,
                        pre[1] ? storage[1] : inputs[1]+offset};
      FAUSTFLOAT *out[2]={outputs[0]+offset,outputs[1]+offset};
#if LOOPER_PROFILE
      uint32_t loopStart = xthal_get_ccount();
#endif
      for (int ch=0; ch<2; ++ch)
        if (pre[ch]) processLoop(ch, inputs[ch]+offset, in[ch], n, speed, level, retention, cross, reverse, mode, captureFeedback, filterLoop[ch]);
#if LOOPER_PROFILE
      profBlockLoop_ += xthal_get_ccount() - loopStart;
#endif
      runEnvelopes(n, in);
      fDSP->compute(n,in,out);
#if LOOPER_PROFILE
      loopStart = xthal_get_ccount();
#endif
      for (int ch=0; ch<2; ++ch)
        if (active[ch] && post[ch]) processLoop(ch, out[ch], out[ch], n, speed, level, retention, cross, reverse, mode, captureFeedback, filterLoop[ch]);
#if LOOPER_PROFILE
      profBlockLoop_ += xthal_get_ccount() - loopStart;
#endif
      if (captureFeedback) {
        for (int i=0; i<n; ++i) for (int ch=0; ch<2; ++ch)
          feedback_[ch][i]=wingie_loop::Loop::limit(out[ch][i]);
      }
    }
    for (int ch=0; ch<2; ++ch) {
      if (loop_[ch].takeFilled()) filled_[ch].store(true);
      if (loop_[ch].takeWrapped()) wrapped_[ch].store(true);
    }
  }
};

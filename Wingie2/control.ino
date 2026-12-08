#include "device_state.h"

// Panel speed change: unison flashes like 1x did, lower speeds like 0.5x, higher like 2x.
void applyLooperPanelSpeed(byte ch, float speed, bool octave) {
  using namespace wingie_loop;
  dsp.setLooperSpeed(ch, speed);
  int step = speedStepIndex(speed);
  led_blink = octave ? 5 : 3;
  led_blink_color = ledColor[step == kUnisonStep ? 0 : speed < 1 ? 1 : 3];
  led_flash_timer = currentMillis;
  Serial.printf("LOOPER_PANEL ch=%u speed=%.3f step=%s%s\n", ch + 1, speed,
                step >= 0 ? speedStepName(step) : "none", octave ? " octave=1" : "");
}

// The looper layer: both Mode buttons held, or latched with neither held.
bool looperLayerActive() {
  const bool bothHeld = !modeButtonState[0] && !modeButtonState[1];
  return bothHeld || (looperLatched && modeButtonState[0] && modeButtonState[1]);
}

void setLooperLatched(bool latched) {
  looperLatched = latched;
  looperLatchFlashOn = false;
  looperLatchFlashTimer = currentMillis;
  led_blink = latched ? 4 : 2;  // red on, white off
  led_blink_color = ledColor[latched ? 2 : 0];
  led_flash_timer = currentMillis;
  Serial.printf("LOOPER_PANEL latch=%s\n", latched ? "on" : "off");
}

void looperPanelCommand(byte ch, byte keyIndex) {
  // Only a command given while holding both Mode buttons cancels their tap.
  if (!modeButtonState[0] && !modeButtonState[1]) {
    looperPanelGesture = true;
    save_routine_flag = false;
  }

  static const byte commands[4] = {1, 2, 3, 0};
  static const char *names[4] = {"record", "play", "overdub", "bypass"};
  static const byte colors[4] = {2, 0, 3, 1};
  if (keyIndex < 4) {
    dsp.setLooperControl(ch, 80, commands[keyIndex]);
    led_blink = 3;
    led_blink_color = ledColor[colors[keyIndex]];
    led_flash_timer = currentMillis;
    Serial.printf("LOOPER_PANEL ch=%u command=%s\n", ch + 1, names[keyIndex]);
    // C# still plays at once; held, it also steps the gate mode.
    if (keyIndex == 1) {
      looperToggleKey[ch] = keyIndex;
      looperToggleStarted[ch] = currentMillis;
    }
  } else if (keyIndex == 4) {
    looperClearArmed[ch] = true;
    looperClearStarted[ch] = currentMillis;
    Serial.printf("LOOPER_PANEL ch=%u clear_armed=1\n", ch + 1);
  } else if (keyIndex >= 5 && keyIndex <= 7) {  // F down, F# 1x, G up: see the hold check in control()
    looperSpeedKey[ch] = keyIndex;
    looperSpeedStarted[ch] = currentMillis;
  } else if (keyIndex == 8 || keyIndex == 10) {  // G# down, A#/Bb up
    // Held, G# undoes its level step and moves the loop before/after the resonator.
    if (keyIndex == 8) {
      looperToggleKey[ch] = keyIndex;
      looperToggleStarted[ch] = currentMillis;
      looperToggleLevel[ch] = looperLevel[ch];
    }
    int level = looperLevel[ch] + (keyIndex == 8 ? -8 : 8);
    looperLevel[ch] = constrain(level, 0, 127);
    dsp.setLooperControl(ch, 82, looperLevel[ch]);
    led_blink = 2;
    led_blink_color = ledColor[keyIndex == 8 ? 1 : 0];
    led_flash_timer = currentMillis;
    Serial.printf("LOOPER_PANEL ch=%u level=%u%%\n", ch + 1,
                  (unsigned)((looperLevel[ch] * 100 + 63) / 127));
  } else if (keyIndex == 9) {  // A: note looper record / close / stop / resume
    using wingie_loop::NoteLoop;
    NoteLoop &loop = noteLoop[ch];
    const char *name = "play";
    byte color = 0;
    switch (loop.state()) {
      case NoteLoop::kEmpty:
        loop.startRecording(currentMillis);
        name = "record";
        color = 2;
        break;
      case NoteLoop::kRecording:
        loop.finishRecording(currentMillis);
        if (loop.state() == NoteLoop::kEmpty) {
          name = "empty";
          color = 1;
        }
        break;
      case NoteLoop::kPlaying:
        loop.stop();
        name = "stop";
        color = 1;
        break;
      case NoteLoop::kStopped:
        loop.play(currentMillis);
        break;
    }
    // Holding A for a second clears the sequence, like E for the audio loop.
    noteLoopClearArmed[ch] = true;
    noteLoopClearStarted[ch] = currentMillis;
    led_blink = 3;
    led_blink_color = ledColor[color];
    led_flash_timer = currentMillis;
    Serial.printf("NOTE_LOOPER ch=%u command=%s events=%u length_ms=%lu\n", ch + 1, name,
                  loop.count(), (unsigned long)loop.lengthMs());
  } else if (keyIndex == 11) {  // B
    // From the engine's state: MIDI CC 85 and serial set it too.
    wingie_loop::LoopView view;
    dsp.looperView(ch, view);
    const bool reverse = !view.reverse;
    dsp.setLooperControl(ch, 85, reverse ? 127 : 0);
    led_blink = 3;
    led_blink_color = ledColor[reverse ? 3 : 0];
    led_flash_timer = currentMillis;
    Serial.printf("LOOPER_PANEL ch=%u reverse=%s\n", ch + 1, reverse ? "on" : "off");
  }
}

void noteLoopRecordKey(byte ch, byte keyIndex) {
  // Cave keys edit resonator mutes rather than play notes.
  if (!noteLoop[ch].recording() || Mode[ch] == CAVE_MODE) return;
  if (noteLoop[ch].record(currentMillis, keyIndex)) {
    led_blink = 3;
    led_blink_color = ledColor[0];
    led_flash_timer = currentMillis;
    Serial.printf("NOTE_LOOPER ch=%u command=full events=%u length_ms=%lu\n", ch + 1,
                  noteLoop[ch].count(), (unsigned long)noteLoop[ch].lengthMs());
  }
}

// Replays a recorded panel key at the current octave, without touching the
// String/Bar tap sequence that live presses build.
void playRecordedKey(byte ch, byte keyIndex) {
  if (Mode[ch] != CAVE_MODE) {
    noteLoopGate[ch] = true;
    gate_note(ch, wingie_loop::kGateNoteLoop, true);
  }
  play_panel_key_on_loop(ch, keyIndex);
  if (!keys_play_resonator(ch)) return;
  if (wingie_modes::isPitchedMono(Mode[ch])) {
    note[ch] = keyIndex;
    set_channel_note(ch, note[ch] + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
  } else if (Mode[ch] == POLY_MODE) {
    cycle_poly_voice_note(ch, keyIndex + BASE_NOTE + oct[ch] * 12 + (ch ? POLY_MODE_NOTE_ADD_R : POLY_MODE_NOTE_ADD_L));
  } else if (Mode[ch] == RATIO_MODE) {
    cycle_ratio_voice_note(ch, keyIndex + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
  }
}

void control(void *pvParameters) {
  Serial.print("control running on core ");
  Serial.println(xPortGetCoreID());

  //
  // Hardware Init Begin
  //

  Wire.begin(17, 18);

  for (int i = 0; i < 2; i++) {
    pinMode(rstn[i], OUTPUT);
    digitalWrite(rstn[i], true);
    pinMode(intn[i], INPUT);
  }

  delay(5);

  Serial.println("AW9523 : Connecting...");

  if (!aw0.begin(0x58)) Serial.println("AW9523 0 : Connection Failed");
  else Serial.println("AW9523 0 : Connected");

  if (!aw1.begin(0x59)) Serial.println("AW9523 1 : Connection Failed");
  else Serial.println("AW9523 1 : Connected");

  aw0.reset();
  aw1.reset();

  for (int i = 0; i < 16; i++) {  // setup aw9523
    aw0.pinMode(i, INPUT);
    aw0.enableInterrupt(i, true);
    aw1.pinMode(i, INPUT);
    aw1.enableInterrupt(i, true);
  }

  for (int i = 0; i < 16; i += 8) {  // anti-stuck
    bool tmp = aw0.digitalRead(i);
    tmp = aw1.digitalRead(i);
  }

  attachInterrupt(digitalPinToInterrupt(intn[0]), Pressed0, FALLING);
  attachInterrupt(digitalPinToInterrupt(intn[1]), Pressed1, FALLING);

  Serial.println("AC101 : Connecting...");

  esp_err_t acError = ESP_OK;
  for (int attempt = 1; attempt <= 5; attempt++) {
    acError = ac.begin();
    if (acError == ESP_OK) break;
    Serial.printf("AC101 : Init failed (err %d), retry %d/5\n", acError, attempt);
    delay(100);
  }
  if (acError == ESP_OK) Serial.println("AC101 : Connected");
  else Serial.printf("AC101 : Init failed (err %d), continuing without codec\n", acError);

  acWriteReg(ADC_SRCBST_CTRL, MIC_BOOST);
  acWriteReg(OMIXER_BST1_CTRL, 0x56DB);

  ac.SetVolumeHeadphone(volume);
  ac.SetVolumeSpeaker(0);

  acWriteReg(OMIXER_SR, 0x0102);      // 摆正左右通道 : 左 DAC -> 左输出 右 DAC -> 右输出
  acWriteReg(DAC_VOL_CTRL, DAC_VOL);  // 左右通道输出音量 A0 = 0dB A4 = 3dB

  source = !aw1.digitalRead(sourcePin);
  acWriteReg(ADC_SRC, sources[source]);

  ac.DumpRegisters();

  //
  // Hardware Init End
  //

  //
  // Software Init Begin
  //

  // Preferences Section Begin

  prefs.begin("counter");
  unsigned int counter = prefs.getUInt("counter", 0);
  counter++;
  Serial.printf("这是此小羽第 %u 次启动。\n", counter);
  prefs.putUInt("counter", counter);
  prefs.end();
  // counter 写入在 serial_config_ready 之前（control 任务初始化阶段），此时 loop()
  // 里 MIDI.read() 尚未被调用（Wingie2.ino:304 在 serial_config_ready 前 return），
  // 所以 NVS 擦写的 flash stall 不影响 MIDI 接收。NVS 自带页式 wear levelling，
  // 5 个 4KB 页面轮转擦除，counter 的磨损开销可忽略。

  prefs.begin("settings", RO_MODE);

  bool nvs_init = prefs.isKey("nvs_init");

  if (!nvs_init) {
    prefs.end();
    prefs.begin("settings", RW_MODE);

    prefs.putUChar("midi_ch_l", 1);
    prefs.putUChar("midi_ch_r", 2);
    prefs.putUChar("midi_ch_both", 3);
    prefs.putFloat("a3_freq_offset", 0.);
    prefs.putFloat("pre_clip_gain", wingie_config::kDefaultPreClipGain);
    prefs.putFloat("post_clip_gain", wingie_config::kDefaultPostClipGain);
    prefs.putFloat("left_thresh", wingie_config::kDefaultThreshold);
    prefs.putFloat("right_thresh", wingie_config::kDefaultThreshold);
    prefs.putUChar("left_mode", 0);
    prefs.putUChar("right_mode", 0);
    prefs.putUChar("use_alt_tuning", 0);
    prefs.putChar("alt_tuning_idx", -1);
    prefs.putBool("mpe_enabled", false);
    prefs.putBool("line_input_mono", false);
    prefs.putBool("looper_latch", false);
    prefs.putBool("looper_live_input", false);
    prefs.putUInt("mode_cycle", wingie_modes::kDefaultCycleMask);
    prefs.putUChar("left_keys", wingie_keys::kResonator);
    prefs.putUChar("right_keys", wingie_keys::kResonator);
    prefs.putFloat("left_pan", wingie_config::kDefaultPan[0]);
    prefs.putFloat("right_pan", wingie_config::kDefaultPan[1]);
    for (int ch = 0; ch < 2; ch++)
      for (int field = 0; field < wingie_env::kFieldCount; field++)
        prefs.putFloat(wingie_env::kSpecs[field].prefKey[ch], wingie_env::kSpecs[field].defaultValue);
    prefs.putBool("unq_caves_store", false);
    for (int ch = 0; ch < 2; ch++) {
      for (int cave = 0; cave < 3; cave++) {
        for (int v = 0; v < 9; v++) {
          char buff[100];

          if (!ch) snprintf(buff, sizeof(buff), "l_cf_%d_%d", cave, v);
          else snprintf(buff, sizeof(buff), "r_cf_%d_%d", cave, v);
          const char *addr = buff;
          prefs.putUShort(addr, static_cast<uint16_t>(lroundf(cm_freq_prev[ch][cave][v])));

          if (!ch) snprintf(buff, sizeof(buff), "l_cms_%d_%d", cave, v);
          else snprintf(buff, sizeof(buff), "r_cms_%d_%d", cave, v);
          addr = buff;
          prefs.putBool(addr, cm_ms_prev[ch][cave][v]);
        }
      }
    }
    prefs.putBool("nvs_init", true);
    prefs.end();
    Serial.println("NVS initialized");
    prefs.begin("settings", RO_MODE);
  }

  midi_ch_l = prefs.getUChar("midi_ch_l", 1);
  midi_ch_r = prefs.getUChar("midi_ch_r", 2);
  midi_ch_both = prefs.getUChar("midi_ch_both", 3);
  if (midi_ch_l < 1 || midi_ch_l > 16) midi_ch_l = 1;
  if (midi_ch_r < 1 || midi_ch_r > 16) midi_ch_r = 2;
  if (midi_ch_both < 1 || midi_ch_both > 16) midi_ch_both = 3;
  Serial.printf("midi_ch_l = %d / midi_ch_r = %d / midi_ch_both = %d\n", midi_ch_l, midi_ch_r, midi_ch_both);
  mpe_enabled = prefs.getBool("mpe_enabled", false);
  configure_mpe_startup();
  Serial.printf("mpe_enabled = %d, mpe zone claimed = 0x%04x\n", mpe_enabled, mpe_state.claimedChannels());
  line_input_mono = prefs.getBool("line_input_mono", false);
  apply_line_input_mono();
  Serial.printf("line_input_mono = %d, active = %d\n", line_input_mono, line_input_mono_active);
  looper_latch = prefs.getBool("looper_latch", false);
  Serial.printf("looper_latch = %d\n", looper_latch);
  looper_live_input = prefs.getBool("looper_live_input", false);
  apply_looper_live_input();
  Serial.printf("looper_live_input = %d\n", looper_live_input);
  mode_cycle = wingie_modes::sanitizeCycle(prefs.getUInt("mode_cycle", wingie_modes::kDefaultCycleMask));
  Serial.printf("mode_cycle = 0x%05lx\n", static_cast<unsigned long>(mode_cycle));
  for (int ch = 0; ch < 2; ch++) {
    const int target = prefs.getUChar(ch ? "right_keys" : "left_keys", wingie_keys::kResonator);
    keyTarget[ch] = target <= wingie_config::kKeyTargetMax ? target : wingie_keys::kResonator;
  }
  Serial.printf("key_target = %s / %s\n", wingie_keys::keyTargetName(keyTarget[0]),
                wingie_keys::keyTargetName(keyTarget[1]));
  float a3_freq_offset = prefs.getFloat("a3_freq_offset", 0);
  a3_freq = 440. + a3_freq_offset;
  dsp.setParamValue("a3_freq", a3_freq);
  Serial.printf("a3_freq = %.2f\n", a3_freq);
  pre_clip_gain = prefs.getFloat("pre_clip_gain", wingie_config::kDefaultPreClipGain);
  dsp.setParamValue("pre_clip_gain", pre_clip_gain);
  Serial.printf("pre_clip_gain = %.4f\n", pre_clip_gain);
  post_clip_gain = prefs.getFloat("post_clip_gain", wingie_config::kDefaultPostClipGain);
  dsp.setParamValue("post_clip_gain", post_clip_gain);
  Serial.printf("post_clip_gain = %.4f\n", post_clip_gain);

  left_thresh = prefs.getFloat("left_thresh", wingie_config::kDefaultThreshold);
  dsp.setParamValue("left_thresh", left_thresh);
  Serial.printf("left_thresh = %.4f\n", left_thresh);

  right_thresh = prefs.getFloat("right_thresh", wingie_config::kDefaultThreshold);
  dsp.setParamValue("right_thresh", right_thresh);
  Serial.printf("right_thresh = %.4f\n", right_thresh);

  pan[0] = prefs.getFloat("left_pan", wingie_config::kDefaultPan[0]);
  pan[1] = prefs.getFloat("right_pan", wingie_config::kDefaultPan[1]);
  for (int ch = 0; ch < 2; ch++) {
    if (!(pan[ch] >= wingie_config::kPanMin && pan[ch] <= wingie_config::kPanMax)) pan[ch] = wingie_config::kDefaultPan[ch];
    dsp.setParamValue(ch ? "pan1" : "pan0", pan[ch]);
  }
  Serial.printf("pan = %.2f / %.2f\n", pan[0], pan[1]);

  for (int ch = 0; ch < 2; ch++) {
    for (int field = 0; field < wingie_env::kFieldCount; field++) {
      const wingie_env::Spec &spec = wingie_env::kSpecs[field];
      envSettings[ch][field] = wingie_env::sanitize(field, prefs.getFloat(spec.prefKey[ch], spec.defaultValue));
      dsp.setResonatorEnv(ch, field, envSettings[ch][field]);
    }
    Serial.printf("%s env on=%d a=%.3f d=%.3f s=%.2f r=%.3f t=%d th=%d\n", ch ? "right" : "left",
                  envSettings[ch][wingie_env::kOn] > 0.5f, envSettings[ch][wingie_env::kAttack],
                  envSettings[ch][wingie_env::kDecay], envSettings[ch][wingie_env::kSustain],
                  envSettings[ch][wingie_env::kRelease], (int)envSettings[ch][wingie_env::kTrigger],
                  (int)envSettings[ch][wingie_env::kThreshold]);
  }

  for (int ch = 0; ch < 2; ch++) {
    for (int cave = 0; cave < 3; cave++) {
      for (int v = 0; v < 9; v++) {
        char buff[100];

        if (!ch) snprintf(buff, sizeof(buff), "l_cf_%d_%d", cave, v);
        else snprintf(buff, sizeof(buff), "r_cf_%d_%d", cave, v);
        const char *addr = buff;
        cm_freq[ch][cave][v] = prefs.getUShort(addr, static_cast<uint16_t>(lroundf(cm_freq_prev[ch][cave][v])));

        if (!ch) snprintf(buff, sizeof(buff), "l_cms_%d_%d", cave, v);
        else snprintf(buff, sizeof(buff), "r_cms_%d_%d", cave, v);
        addr = buff;
        cm_ms[ch][cave][v] = prefs.getBool(addr, cm_ms_prev[ch][cave][v]);
        cm_ms_prev[ch][cave][v] = cm_ms[ch][cave][v];
      }

      if (!load_cave_bank_from_preferences(prefs, ch, cave, false)) {
        cave_storage_migration_pending[ch][cave] = true;
        for (int v = 0; v < 9; v++) {
          float canonical = 0.0f;
          wingie_config::canonicalizeCaveFrequency(cm_freq[ch][cave][v], canonical);
          cm_freq[ch][cave][v] = canonical;
          cm_freq_prev[ch][cave][v] = canonical;
        }
      }

      char str_cm_f[160];
      char str_cm_ms[100];
      sprintf(str_cm_f, "ch %d cave %d frequency  =", cave, ch);
      sprintf(str_cm_ms, "ch %d cave %d mute state =", cave, ch);
      for (int v = 0; v < 9; v++) {
        char tmp[20];
        sprintf(tmp, " %8.2f", cm_freq[ch][cave][v]);
        strcat(str_cm_f, tmp);
        sprintf(tmp, " %5d", cm_ms[ch][cave][v]);
        strcat(str_cm_ms, tmp);
      }
      Serial.println(str_cm_f);
      Serial.println(str_cm_ms);
    }
  }

  unq_caves_store = prefs.getBool("unq_caves_store");
  Serial.printf("unq_caves_store = %d\n", unq_caves_store);
  if (unq_caves_store) {
    for (int ch = 0; ch < 2; ch++) {
      for (int cave = 0; cave < 3; cave++) {
        for (int v = 0; v < 9; v++) {
          char buff[100];

          if (!ch) snprintf(buff, sizeof(buff), "l_cf_unq_%d_%d", cave, v);
          else snprintf(buff, sizeof(buff), "r_cf_unq_%d_%d", cave, v);
          const char *addr = buff;
          cm_freq_stored_unq[ch][cave][v] = prefs.getUShort(addr, static_cast<uint16_t>(lroundf(cm_freq[ch][cave][v])));
        }

        if (!load_cave_bank_from_preferences(prefs, ch, cave, true)) {
          unquantized_cave_storage_migration_pending[ch][cave] = true;
          for (int v = 0; v < 9; v++) {
            float canonical = 0.0f;
            wingie_config::canonicalizeCaveFrequency(cm_freq_stored_unq[ch][cave][v], canonical);
            cm_freq_stored_unq[ch][cave][v] = canonical;
          }
        }

        char str_cm_f[180];
        sprintf(str_cm_f, "ch %d cave %d unquantized frequency  =", cave, ch);
        for (int v = 0; v < 9; v++) {
          char tmp[20];
          sprintf(tmp, " %8.2f", cm_freq_stored_unq[ch][cave][v]);
          strcat(str_cm_f, tmp);
        }
        Serial.println(str_cm_f);
      }
    }
  }

  Mode[0] = prefs.getUChar("left_mode", POLY_MODE);
  if (Mode[0] > LAST_MODE) Mode[0] = POLY_MODE;
  set_channel_dsp_mode(0);
  Serial.printf("left_mode = %d\n", Mode[0]);

  Mode[1] = prefs.getUChar("right_mode", POLY_MODE);
  if (Mode[1] > LAST_MODE) Mode[1] = POLY_MODE;
  set_channel_dsp_mode(1);
  Serial.printf("right_mode = %d\n", Mode[1]);

  use_alt_tuning = prefs.getUChar("use_alt_tuning", 0);
  if (use_alt_tuning > 1) use_alt_tuning = 0;
  dsp.setParamValue("use_alt_tuning", use_alt_tuning);
  alt_tuning_index = prefs.getChar("alt_tuning_idx", -1);
  if (alt_tuning_index < -1 || alt_tuning_index > 7) alt_tuning_index = -1;
  Serial.printf("use_alt_tuning = %d, alt_tuning_index = %d\n", use_alt_tuning, alt_tuning_index);

  load_ratio_profile_from_preferences();

  prefs.end();

  // Preferences Section End

  dsp.setParamValue("resonator_input_gain", 0.25);
  dsp.setParamValue("env_mode_change_decay", 0.025);

  for (int ch = 0; ch < 2; ch++) {
    for (int i = 0; i < 2; i++) {
      pinMode(ledPin[ch][i], OUTPUT);
    }
    set_mode_led(ch);
  }

  oct[0] = -!aw1.digitalRead(lOctPin[0]) + !aw1.digitalRead(lOctPin[1]);
  oct[1] = -!aw1.digitalRead(rOctPin[0]) + !aw1.digitalRead(rOctPin[1]);

  //
  // Key Init State Read 用来面对，开机时有些键是被按着的情况
  //
  for (int i = 0; i < 16; i++) {
    bool tmp = aw0.digitalRead(i);
    if (i < 8) key[0][7 - i] = tmp;
    else if (i < 12 && i > 7) key[0][11 - i + 8] = tmp;
    else key[1][i - 12] = tmp;
  }

  for (int i = 0; i < 4; i++) {
    bool tmp = aw1.digitalRead(i);
    key[1][3 - i + 4] = tmp;
  }

  for (int i = 8; i < 12; i++) {
    bool tmp = aw1.digitalRead(i);
    key[1][11 - i + 8] = tmp;
  }

  for (int ch = 0; ch < 2; ch++) {
    for (int i = 0; i < 12; i++) keyPrev[ch][i] = key[ch][i];
  }

  // handle mode button holds for alternate tuning settings or preference clearing
  //    - left button held: enable alternate tuning and select scale bases on slider positions (base 2)
  //    - right button held: disable alternate tuning and revert to standard tuning
  //    - both buttons held: clear prefs and restart clean

  modeButtonState[0] = aw1.digitalRead(4);
  modeButtonState[1] = aw1.digitalRead(7);
  const int loadedTuning = use_alt_tuning ? alt_tuning_index : -1;

  if (!modeButtonState[0] && !modeButtonState[1]) {
    // both buttons -- CLEAR ALL PREFS AND REBOOT
    Serial.printf("Clearing prefs!\n");
    prefs.begin("settings", RW_MODE);
    prefs.clear();
    prefs.end();
    Serial.printf("Restarting device...\n");
    ESP.restart();
  } else if (!modeButtonState[0]) {
    // left button only
    Serial.printf("Enabling/resetting alt tuning\n");
    set_alt_tuning(get_int_from_sliders(), false);
  } else if (!modeButtonState[1]) {
    // right button only
    Serial.printf("Disabling alt tuning\n");
    set_alt_tuning(-1, false);
  }

  if ((use_alt_tuning ? alt_tuning_index : -1) != loadedTuning) tuning_preferences_dirty = true;

  // 开机双 C：切换线路立体声/单声道并立刻写入 NVS。音符键按下为低。
  if (!key[0][0] && !key[1][0]) {
    line_input_mono = !line_input_mono;
    apply_line_input_mono();
    persist_line_input_mono_now();
    Serial.printf("Boot C+C toggled line_input_mono = %d\n", line_input_mono);
  }

  // Boot B+B: toggles the looper latch and saves it at once; red for on, white for off.
  if (!key[0][11] && !key[1][11]) {
    looper_latch = !looper_latch;
    persist_looper_latch_now();
    led_blink = 8;
    led_blink_color = ledColor[looper_latch ? 2 : 0];
    led_flash_timer = millis();
    Serial.printf("Boot B+B toggled looper_latch = %d\n", looper_latch);
  }

  if (modeButtonState[0] && modeButtonState[1]) {
    // 无模式键按下：恢复 prefs 中的调律状态（按键路径已由 set_alt_tuning 处理，跳过）
    if (use_alt_tuning != 0 && alt_tuning_index != -1) {
      set_alt_tuning(alt_tuning_index, false);
    }
  }

  Serial.printf("Using %s tuning\n", use_alt_tuning == 0 ? "standard" : "alternate");

  set_channel_note(0, BASE_NOTE + oct[0] * 12);
  set_channel_note(1, BASE_NOTE + oct[1] * 12 + 12);
  apply_current_mode_parameters(0);
  apply_current_mode_parameters(1);

  set_poly_voice_note(0, 0, 0 + BASE_NOTE + POLY_MODE_NOTE_ADD_L);
  set_poly_voice_note(0, 1, 4 + BASE_NOTE + POLY_MODE_NOTE_ADD_L);
  set_poly_voice_note(0, 2, 7 + BASE_NOTE + POLY_MODE_NOTE_ADD_L);
  set_poly_voice_note(1, 0, 0 + BASE_NOTE + POLY_MODE_NOTE_ADD_R);
  set_poly_voice_note(1, 1, 4 + BASE_NOTE + POLY_MODE_NOTE_ADD_R);
  set_poly_voice_note(1, 2, 7 + BASE_NOTE + POLY_MODE_NOTE_ADD_R);

  // RATIO 通道开机三和弦：{0,4,7} + BASE_NOTE + oct*12 + (ch ? 12 : 0)，后写生效。
  for (byte ch = 0; ch < 2; ch++) {
    if (Mode[ch] == RATIO_MODE) {
      set_ratio_voice_note(ch, 0, 0 + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
      set_ratio_voice_note(ch, 1, 4 + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
      set_ratio_voice_note(ch, 2, 7 + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
    }
  }

  set_fader_decay(0, 0.1f);  // 最小 Startup Decay 避免开机声音过大
  set_fader_decay(1, 0.1f);

  serial_config_ready = true;

  for (;;) {
    if (masterDynamicsPending) {
      masterDynamicsPending = false;
      apply_master_dynamics();
    }
    // ESP32 Arduino Core 的 interrupts()/noInterrupts() 是空宏（cli()/sei() 均为空），
    // 不屏蔽任何中断。an[] 是 volatile bool 单字节，读写天然原子，不需要临界区保护。
    currentMillis = millis();

    //Serial.println(uxTaskGetStackHighWaterMark(NULL)); // get unused memory

    //
    // startup
    //
    if (startup) {
      if (currentMillis - startupMillis > 25) {
        startupMillis = currentMillis;
        if (volume < 63) {
          volume += 1;
          ac.SetVolumeHeadphone(volume);
        } else startup = false;
      }
    }

    //
    // 9523 Anti-Stuck
    //
    if (currentMillis - routineReadTimer > 500) {
      routineReadTimer = currentMillis;
      for (int i = 0; i < 16; i += 8) {
        bool tmp = aw0.digitalRead(i);
        tmp = aw1.digitalRead(i);
      }
    }


    //
    // Interface Reading
    //
    for (int i = 0; i < 3; i++) {
      potValRealtime[i] = analogRead(potPin[i]);
      int difference = abs(potValRealtime[i] - potValSampled[i]);
      if (!potReadValid) potValSampled[i] = potValRealtime[i];
      if (!realtime_value_valid[i])
        if (difference > slider_movement_detect) realtime_value_valid[i] = true;
      if (potReadValid) {
        bool moving = difference > slider_movement_detect;
        if (moving && !potMoving[i]) controlActivity.pot[i]++;
        potMoving[i] = moving;
      }
    }
    potReadValid = true;

    float Mix = potValRealtime[0] / 4095.;
    if (realtime_value_valid[MIX]) {
      dsp.setParamValue("mix0", Mix);
      dsp.setParamValue("mix1", Mix);
    }

    float Decay = (potValRealtime[1] / 4095.) * 9.9 + 0.1;
    Decay = fscale(0.1, 10., 0.1, 10., Decay, -3.25);
    if (realtime_value_valid[DECAY] && !startup) {
      set_fader_decay(0, Decay);
      set_fader_decay(1, Decay);
    }

    float Volume = potValRealtime[2] / 4095.;
    if (realtime_value_valid[VOL]) {
      dsp.setParamValue("volume0", Volume);
      dsp.setParamValue("volume1", Volume);
    }

    bool sourceSwitchPos = !aw1.digitalRead(sourcePin);


    //
    // source change
    //
    if (sourceSwitchPos != source) {
      controlActivity.sourceSwitch++;
      source = sourceSwitchPos;
      sourceChanged = true;
      ac.SetVolumeHeadphone(0);
      dsp.setParamValue("/Wingie/left/mode_changed", 1);
      dsp.setParamValue("/Wingie/right/mode_changed", 1);
      sourceChangedMillis = currentMillis;
    }

    if (sourceChanged) {
      if (currentMillis - sourceChangedMillis > 5) {
        sourceChanged = false;
        sourceChanged2 = true;
        acWriteReg(ADC_SRC, sources[source]);
        apply_line_input_mono();
        sourceChangedMillis = currentMillis;
      }
    }

    if (sourceChanged2) {
      if (currentMillis - sourceChangedMillis > 50) {
        sourceChanged2 = false;
        ac.SetVolumeHeadphone(volume);
        dsp.setParamValue("/Wingie/left/mode_changed", 0);
        dsp.setParamValue("/Wingie/right/mode_changed", 0);
      }
    }

    //
    // oct change
    //
    bool octPressed[2][2] = {{!aw1.digitalRead(lOctPin[0]), !aw1.digitalRead(lOctPin[1])},
                             {!aw1.digitalRead(rOctPin[0]), !aw1.digitalRead(rOctPin[1])}};
    for (int ch = 0; ch < 2; ch++) {
      for (int i = 0; i < 2; i++) {
        if (octButtonPrevValid && octPressed[ch][i] && !octButtonPrev[ch][i]) {
          controlActivity.octButton[ch][i]++;
        }
        octButtonPrev[ch][i] = octPressed[ch][i];
      }
    }
    octButtonPrevValid = true;
    oct[0] = -octPressed[0][0] + octPressed[0][1];
    oct[1] = -octPressed[1][0] + octPressed[1][1];

    for (int ch = 0; ch < 2; ch++) {
      if (octPrev[ch] != oct[ch]) {
        octPrev[ch] = oct[ch];
        set_channel_note(ch, note[ch] + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
        // a loop transposed by a key follows the octave switch
        if (keyLoopKey[ch] >= 0) play_panel_key_on_loop(ch, keyLoopKey[ch]);
        if (Mode[ch] == CAVE_MODE) {
          const int cave = oct[ch] + 1;
          if (!ch) dsp.setParamValue("/Wingie/left/mode_changed", 1);
          if (ch) dsp.setParamValue("/Wingie/right/mode_changed", 1);
          duck_env_triggered[ch] = true;
          duck_env_init_timer[ch] = currentMillis;
          apply_cave_bank_to_dsp(ch, cave);
        }
      }
    }

    //
    // mode change
    //
    for (int ch = 0; ch < 2; ch++) {

      // 模式切换标志（keys/MIDI）的读-清-用合并为原子事务，Mode 递增与 MIDI/网页写 Mode 串行化
      if (consume_mode_change_request(ch)) {
        apply_channel_mode_change(ch);
      }

      if (duck_env_triggered[ch] && currentMillis - duck_env_init_timer[ch] > 20) {
        duck_env_triggered[ch] = false;
        if (!ch) dsp.setParamValue("/Wingie/left/mode_changed", 0);
        if (ch) dsp.setParamValue("/Wingie/right/mode_changed", 0);
      }
    }


    //
    // Key Read
    //
    if (an[0]) {

      an[0] = 0;
      keyChanged = true;

      for (int i = 0; i < 16; i++) {
        bool tmp = aw0.digitalRead(i);

        //      Serial.print(tmp);
        //      Serial.print(" ");

        if (i < 8) key[0][7 - i] = tmp;
        else if (i < 12 && i > 7) key[0][11 - i + 8] = tmp;
        else key[1][i - 12] = tmp;
      }

      //Serial.println();
    }

    if (an[1]) {

      an[1] = 0;
      keyChanged = true;

      for (int i = 0; i < 4; i++) {
        bool tmp = aw1.digitalRead(i);
        key[1][3 - i + 4] = tmp;
      }

      for (int i = 8; i < 12; i++) {
        bool tmp = aw1.digitalRead(i);
        key[1][11 - i + 8] = tmp;
      }

      modeButtonState[0] = aw1.digitalRead(4);
      modeButtonState[1] = aw1.digitalRead(7);
    }

    // 用 state change 来触发动作，不在 ISR 中做动作，使连续的两次 false 只做一次动作，消弭 double trigger。

    //
    // Key Change Routine
    //
    if (keyChanged) {
      keyChanged = false;

      for (int ch = 0; ch < 2; ch++) {

        //
        // mode change
        //
        if (!modeButtonState[ch]) {
          if (!modeButtonPressed[ch]) controlActivity.modeButton[ch]++;
          modeButtonPressed[ch] = true;
          if (modeButtonPressed[0] && modeButtonPressed[1]) bothModeGesture = true;
        } else if (modeButtonState[ch]) {
          // With the latch on, a tap of both Mode buttons toggles the looper layer
          // (decided once both are up) instead of changing modes.
          const bool latchTap = looper_latch && bothModeGesture;
          if (modeButtonPressed[ch] && !threshChanged[ch] && !stuff_saved && !looperPanelGesture && !latchTap) modeChangingFromKeys[ch] = true;
          if (threshChanged[ch]) bothModeGesture = false;
          threshChanged[ch] = false;
          modeButtonPressed[ch] = false;
        }


        //
        // note change
        //
        for (int i = 0; i < 12; i++) {
          bool tmp = key[ch][i];
          bitWrite(allKeys[ch], i, !tmp);

          if (key[ch][i] != keyPrev[ch][i]) {
            if (!key[ch][i]) {
              controlActivity.key[ch][i]++;

              if (looperLayerActive()) {
                // Both Mode buttons (or the latch) select the panel looper layer.
                // Commands are independent for the left and right mini keyboards.
                looperPanelCommand(ch, i);
              }

              else if (modeButtonPressed[0]) {  // Change threshold
                threshChanged[0] = true;
                if (!ch) {
                  left_thresh = 0.0825 * i + 0.0825;
                  dsp.setParamValue("left_thresh", left_thresh);
                  dirty[kDirtyLeftThreshold] = true;
                }
                if (ch) {
                  right_thresh = 0.0825 * i + 0.0825;
                  dsp.setParamValue("right_thresh", right_thresh);
                  dirty[kDirtyRightThreshold] = true;
                }
              }

              else if (modeButtonPressed[1]) {  // Change gain
                threshChanged[1] = true;
                if (!ch) {
                  pre_clip_gain = 0.0825 * i + 0.0825;
                  dsp.setParamValue("pre_clip_gain", pre_clip_gain);
                  dirty[kDirtyPreClipGain] = true;
                }
                if (ch) {
                  post_clip_gain = 0.055 * i + 0.385;
                  dsp.setParamValue("post_clip_gain", post_clip_gain);
                  dirty[kDirtyPostClipGain] = true;
                }
              }

              else {
                //if (!ch) dsp.setParamValue("/Wingie/left/mode_changed", 1);
                //if (ch) dsp.setParamValue("/Wingie/right/mode_changed", 1);

                noteLoopRecordKey(ch, i);

                // Cave keys edit mutes, so they leave the looper gate alone.
                if (Mode[ch] != CAVE_MODE) {
                  looperGateKeys[ch] |= 1 << i;
                  gate_note(ch, wingie_loop::kGatePanel, true);
                }

                // Keys play the loop, the resonator or both (key_target.h).
                play_panel_key_on_loop(ch, i);
                const bool resonatorKeys = keys_play_resonator(ch);

                if (firstPress[ch]) {
                  firstPress[ch] = false;

                  if (resonatorKeys && wingie_modes::isPitchedMono(Mode[ch])) {
                    note[ch] = i;
                    tapSequence[ch].reset(uint8_t(i));
                    set_channel_note(ch, note[ch] + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
                  }
                } else {  // Not First Press
                  if (resonatorKeys && wingie_modes::isPitchedMono(Mode[ch])) {
                    note[ch] = i;
                    tapSequence[ch].append(uint8_t(i));
                    set_channel_note(ch, note[ch] + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
                  }
                }

                if (Mode[ch] == CAVE_MODE) {
                  int cave = oct[ch] + 1;
                  if (i < 4 || i > 6) {
                    int v;
                    if (i > 6) v = i - 3;
                    else v = i;
                    if (!(!key[ch][4] || !key[ch][5])) {
                      cm_ms[ch][cave][v] = !cm_ms[ch][cave][v];
                      mark_cave_changed(ch, cave);
                      cm_mute_set(ch, v, cm_ms[ch][cave][v]);
                    }
                  }
                  if (i == 6) {  // in CAVE MODE: hold E or F and press F# for "mute all" and "unmute all"
                    int mute_unmute = -!key[ch][4] + !key[ch][5];
                    switch (mute_unmute) {
                      case -1:
                        for (int v = 0; v < 9; v++) {
                          cm_ms[ch][cave][v] = true;
                          cm_mute_set(ch, v, cm_ms[ch][cave][v]);
                        }
                        mark_cave_changed(ch, cave);
                        break;
                      case 1:
                        for (int v = 0; v < 9; v++) {
                          cm_ms[ch][cave][v] = false;
                          cm_mute_set(ch, v, cm_ms[ch][cave][v]);
                        }
                        mark_cave_changed(ch, cave);
                        break;
                    }
                  }
                }

                if (resonatorKeys && Mode[ch] == POLY_MODE) {
                  cycle_poly_voice_note(ch, i + BASE_NOTE + oct[ch] * 12 + (ch ? POLY_MODE_NOTE_ADD_R : POLY_MODE_NOTE_ADD_L));
                }

                if (resonatorKeys && Mode[ch] == RATIO_MODE) {
                  cycle_ratio_voice_note(ch, i + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
                }

              }  // !modeButtonPressed[ch]
            }    // Key Press Action End

            else {  // Key Release Action Start
              if (i == 4) looperClearArmed[ch] = false;
              if (looperGateKeys[ch] & (1 << i)) {
                looperGateKeys[ch] &= ~(1 << i);
                if (!looperGateKeys[ch]) gate_note(ch, wingie_loop::kGatePanel, false);
              }
              if (i == 9) noteLoopClearArmed[ch] = false;
              if (!allKeys[ch]) firstPress[ch] = true;
              //if (!ch) dsp.setParamValue("/Wingie/left/mode_changed", 0);
              //if (ch) dsp.setParamValue("/Wingie/right/mode_changed", 0);
            }  // Key Release Action End
          }
          keyPrev[ch][i] = key[ch][i];
        }
      }
    }

    // Clear requires a deliberate one-second hold on E while the looper layer
    // stays active. Never print or mutate the looper from the audio task.
    for (int ch = 0; ch < 2; ch++) {
      if (!looperClearArmed[ch]) continue;
      if (!looperLayerActive() || key[ch][4]) {
        looperClearArmed[ch] = false;
      } else if (currentMillis - looperClearStarted[ch] >= LOOPER_CLEAR_HOLD_MS) {
        looperClearArmed[ch] = false;
        dsp.setLooperControl(ch, 80, 4);
        led_blink = 5;
        led_blink_color = ledColor[2];
        led_flash_timer = currentMillis;
        Serial.printf("LOOPER_PANEL ch=%u command=clear\n", ch + 1);
      }
    }

    // F/G: released within half a second steps one interval (4th, 5th, octave
    // ladder); held that long jumps an octave from the current speed.
    // F#: released early returns to 1x; held cycles varispeed / pitch / stretch.
    for (int ch = 0; ch < 2; ch++) {
      int speedKey = looperSpeedKey[ch];
      if (speedKey < 0) continue;
      bool released = key[ch][speedKey];
      bool held = currentMillis - looperSpeedStarted[ch] >= LOOPER_OCTAVE_HOLD_MS;
      if (!released && !held) continue;
      looperSpeedKey[ch] = -1;
      wingie_loop::LoopView view;
      dsp.looperView(ch, view);
      if (speedKey == 6) {
        if (!held) {
          applyLooperPanelSpeed(ch, 1.0f, false);
          continue;
        }
        // White varispeed, purple pitch, yellow stretch; seven blinks set it apart.
        static const byte modeColors[wingie_loop::kSpeedModeCount] = {0, 3, 1};
        int mode = (view.speedMode + 1) % wingie_loop::kSpeedModeCount;
        dsp.setLooperSpeedMode(ch, mode);
        led_blink = 7;
        led_blink_color = ledColor[modeColors[mode]];
        led_flash_timer = currentMillis;
        Serial.printf("LOOPER_PANEL ch=%u speed_mode=%s\n", ch + 1, wingie_loop::speedModeName(mode));
        continue;
      }
      bool up = speedKey == 7;
      float speed = held ? wingie_loop::speedOctave(view.speed, up)
                         : up ? wingie_loop::speedStepUp(view.speed) : wingie_loop::speedStepDown(view.speed);
      applyLooperPanelSpeed(ch, speed, held);
    }

    // C# / G# held half a second: next gate mode / toggle loop position. The press
    // already played (C#) or stepped the level (G#, restored here).
    for (int ch = 0; ch < 2; ch++) {
      int toggleKey = looperToggleKey[ch];
      if (toggleKey < 0) continue;
      if (!looperLayerActive() || key[ch][toggleKey]) {
        looperToggleKey[ch] = -1;
        continue;
      }
      if (currentMillis - looperToggleStarted[ch] < LOOPER_TOGGLE_HOLD_MS) continue;
      looperToggleKey[ch] = -1;
      wingie_loop::LoopView view;
      dsp.looperView(ch, view);
      bool on;
      if (toggleKey == 1) {
        // off -> hold -> one-shot -> trigger -> off
        const int gate = (view.gate + 1) % wingie_loop::kGateModeCount;
        dsp.setLooperGateMode(ch, gate);
        static const byte gateColors[wingie_loop::kGateModeCount] = {0, 2, 1, 3};
        led_blink_color = ledColor[gateColors[gate]];  // white off, red hold, yellow one-shot, purple trigger
        Serial.printf("LOOPER_PANEL ch=%u gate=%s\n", ch + 1, wingie_loop::gateModeName(gate));
      } else {
        looperLevel[ch] = looperToggleLevel[ch];
        dsp.setLooperControl(ch, 82, looperLevel[ch]);
        on = !view.post;
        dsp.setLooperPost(ch, on);
        led_blink_color = ledColor[on ? 3 : 1];  // purple after the resonator, yellow before
        Serial.printf("LOOPER_PANEL ch=%u position=%s\n", ch + 1, on ? "post" : "pre");
      }
      led_blink = 6;
      led_flash_timer = currentMillis;
    }

    for (int ch = 0; ch < 2; ch++) {
      if (noteLoopClearArmed[ch]) {
        if (!looperLayerActive() || key[ch][9]) {
          noteLoopClearArmed[ch] = false;
        } else if (currentMillis - noteLoopClearStarted[ch] >= LOOPER_CLEAR_HOLD_MS) {
          noteLoopClearArmed[ch] = false;
          noteLoop[ch].clear();
          led_blink = 5;
          led_blink_color = ledColor[2];
          led_flash_timer = currentMillis;
          Serial.printf("NOTE_LOOPER ch=%u command=clear\n", ch + 1);
        }
      }
      uint8_t recordedKey;
      while (noteLoop[ch].next(currentMillis, recordedKey)) playRecordedKey(ch, recordedKey);
      // Replayed keys have no releases: the gate stays open while the sequence plays.
      if (noteLoopGate[ch] && noteLoop[ch].state() != wingie_loop::NoteLoop::kPlaying) {
        noteLoopGate[ch] = false;
        gate_note(ch, wingie_loop::kGateNoteLoop, false);
      }
    }

    //
    // cave mode adjusting
    //
    for (int ch = 0; ch < 2; ch++) {
      int cave = oct[ch] + 1;

      if (Mode[ch] == CAVE_MODE && !looperPanelGesture && !looperLatched) {

        if (!key[ch][4] or !key[ch][5]) {
          int adj[2];
          adj[ch] = -!key[ch][4] + !key[ch][5];


          for (int v = 0; v < 9; v++) {

            int k;
            if (v > 3) k = v + 3;
            else k = v;

            if (!key[ch][k]) {

              adj[ch] = adj[ch] * fscale(50, 16000, 1, 20, cm_freq[ch][cave][v], -0.85);  // 指数增长下降

              cm_freq[ch][cave][v] += adj[ch];
              cm_freq[ch][cave][v] = max(cm_freq[ch][cave][v], static_cast<float>(CAVE_LOWEST_FREQ));
              cm_freq[ch][cave][v] = min(cm_freq[ch][cave][v], static_cast<float>(CAVE_HIGHEST_FREQ));
              mark_cave_changed(ch, cave);
              cm_freq_set(ch, v, cm_freq[ch][cave][v]);
            }
          }
        }
      }
    }


    //
    // Tap Sequencer
    //
    trig[0] = dsp.getParamValue("/Wingie/left_trig");
    trig[1] = dsp.getParamValue("/Wingie/right_trig");

    for (int ch = 0; ch < 2; ch++) {
      if (!wingie_modes::isPitchedMono(Mode[ch])) continue;  // Tap Sequencer 仅单音（String/Bar 等）回放
      if (tapSequence[ch].hasCycle()) {
        if (trig[ch] && !trigged[ch]) {
          trigged[ch] = true;
          uint8_t nextNote;
          if (tapSequence[ch].advance(nextNote)) {
            // Each step also moves a random-trigger loop playhead (not the gate).
            dsp.looperRandomKick(ch);
            note[ch] = nextNote;
            set_channel_note(ch, note[ch] + BASE_NOTE + oct[ch] * 12 + (ch ? 12 : 0));
            if (!ch) dsp.setParamValue("/Wingie/left/mode_changed", 1);
            if (ch) dsp.setParamValue("/Wingie/right/mode_changed", 1);
          }
        }
      }
      if (!trig[ch] && trigged[ch]) {
        trigged[ch] = false;
        if (!ch) dsp.setParamValue("/Wingie/left/mode_changed", 0);
        if (ch) dsp.setParamValue("/Wingie/right/mode_changed", 0);
      }
    }

    //
    // save routine
    //
    if (modeButtonPressed[0] && modeButtonPressed[1] && !save_routine_flag && !stuff_saved && !looperPanelGesture) {
      save_routine_flag = true;
      save_routine_timer = currentMillis;
      led_flash_timer = currentMillis;
      led_flash_color = 0;
    }

    // Turning the latch off (boot, config page) also unlocks the layer.
    if (looperLatched && !looper_latch) setLooperLatched(false);

    if (!modeButtonPressed[0] && !modeButtonPressed[1]) {
      if (bothModeGesture) {
        bothModeGesture = false;
        if (looper_latch && !looperPanelGesture && !stuff_saved) setLooperLatched(!looperLatched);
      }
      save_routine_flag = false;
      stuff_saved = false;
      looperPanelGesture = false;
      // The E/A clear holds disarm themselves once the looper layer is inactive,
      // so a latched layer keeps them armed with no Mode button down.
    }

    if (save_routine_flag) {
      if (currentMillis - led_flash_timer > LED_FLASH_INTERVAL) {
        led_flash_timer = currentMillis;
        for (int ch = 0; ch < 2; ch++) {
          for (int i = 0; i < 2; i++) digitalWrite(ledPin[ch][i], !bitRead(led_flash_color, i));
        }
        if (led_flash_color < 3) led_flash_color += 1;
        else led_flash_color = 0;
      }
      if (currentMillis - save_routine_timer > SAVE_DELAY) {
        led_blink = 5;
        led_blink_color = ledColor[POLY_MODE];
        led_flash_timer = currentMillis;
        save_routine_flag = false;
        stuff_saved = true;
        request_preferences_save();
      }
    }

    for (int ch = 0; ch < 2; ch++) {
      if (dsp.takeLooperFilled(ch)) {
        looperFullBlink[ch] = LOOPER_FULL_BLINK_STEPS;
        looperFullTimer[ch] = currentMillis - LOOPER_FULL_BLINK_MS;
        Serial.printf("LOOPER_FULL ch=%u auto_play=1\n", ch + 1);
      }
      const bool ledsFree = !save_routine_flag && !led_blink && !looperFullBlink[ch];
      if (dsp.takeLooperWrapped(ch) && !looperFullBlink[ch]) {
        looperWrapFlash[ch] = true;
        looperWrapTimer[ch] = currentMillis;
        if (ledsFree) {
          byte color = ledColor[Mode[ch] == CAVE_MODE ? 0 : 3];  // purple, white on purple Cave
          for (int i = 0; i < 2; i++) digitalWrite(ledPin[ch][i], !bitRead(color, i));
        }
      }
      if (looperWrapFlash[ch] && currentMillis - looperWrapTimer[ch] >= LOOPER_WRAP_FLASH_MS) {
        looperWrapFlash[ch] = false;
        if (ledsFree) set_mode_led(ch);
      }
      // Global blinks and the save routine own both sides' LEDs; resume afterwards.
      if (!looperFullBlink[ch] || save_routine_flag || led_blink) continue;
      if (currentMillis - looperFullTimer[ch] >= LOOPER_FULL_BLINK_MS) {
        looperFullTimer[ch] = currentMillis;
        if (--looperFullBlink[ch]) {
          byte color = ledColor[(looperFullBlink[ch] & 1) ? 0 : 2];  // red, white, ... ending white
          for (int i = 0; i < 2; i++) digitalWrite(ledPin[ch][i], !bitRead(color, i));
        } else {
          ratio_led_phase[ch] = 0;
          ratio_led_timer[ch] = currentMillis;
          set_mode_led(ch);
        }
      }
    }

    // Latched looper layer: a short red flash (white in red Bar mode) over the mode colour.
    if (!looperLatched) {
      looperLatchFlashOn = false;
    } else if (!led_blink && !save_routine_flag) {
      const unsigned long wait = looperLatchFlashOn ? LOOPER_LATCH_FLASH_MS : LOOPER_LATCH_FLASH_INTERVAL;
      if (currentMillis - looperLatchFlashTimer >= wait) {
        looperLatchFlashTimer = currentMillis;
        looperLatchFlashOn = !looperLatchFlashOn;
        for (int ch = 0; ch < 2; ch++) {
          if (looperFullBlink[ch] || looperWrapFlash[ch]) continue;
          if (!looperLatchFlashOn) {
            set_mode_led(ch);
            continue;
          }
          byte color = ledColor[Mode[ch] == BAR_MODE ? 0 : 2];
          for (int i = 0; i < 2; i++) digitalWrite(ledPin[ch][i], !bitRead(color, i));
        }
      }
    }

    if (led_blink) {
      if (currentMillis - led_flash_timer > 125) {
        led_flash_timer = currentMillis;
        for (int ch = 0; ch < 2; ch++) {
          for (int i = 0; i < 2; i++) digitalWrite(ledPin[ch][i], !bitRead(led_blink_color, i));
        }
        led_blink -= 1;
        if (!led_blink) {
          for (int ch = 0; ch < 2; ch++) {
            ratio_led_phase[ch] = 0;
            ratio_led_timer[ch] = currentMillis;
            set_mode_led(ch);
          }
        }
      }
    }

    if (!save_routine_flag && !led_blink) {
      for (int ch = 0; ch < 2; ch++) {
        if (Mode[ch] == RATIO_MODE && !looperFullBlink[ch] && !looperWrapFlash[ch] && currentMillis - ratio_led_timer[ch] >= RATIO_LED_INTERVAL) {
          ratio_led_timer[ch] = currentMillis;
          ratio_led_phase[ch] = (ratio_led_phase[ch] + 1) & 3;
          set_mode_led(ch);
        }
      }
    }
  }
}

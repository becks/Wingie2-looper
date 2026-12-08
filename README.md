# Wingie2

> This is a fork of [mengqimusic/Wingie2](https://github.com/mengqimusic/Wingie2)
> with experimental dual asynchronous loopers: one audio looper (about 18.4 s) and one
> panel note looper per side. See [Dual Looper documentation](DUAL_LOOPER.md) for controls,
> MIDI, audio format, and build notes.
> This is unofficial firmware: use it at your own risk.
> To flash the current release, open the [standalone web flasher](https://github.com/becks/Wingie2-looper/releases/download/v4.30-duallooper.16/Wingie2-v4.30-duallooper.16.standalone.html)
> in desktop Chrome or Edge.

## Dual Looper quick controls

![Dual Looper control combinations](doc/images/dual-looper-controls.png)

Hold both Mode buttons, then press a key on the side whose looper you want to control:

| Key | Action |
|---|---|
| C | Audio: record |
| C# | Audio: play; hold ½ s: next gate mode (off → hold → one-shot → trigger) |
| D | Audio: overdub |
| D# | Audio: bypass (keeps the loop) |
| Hold E (1 s) | Audio: clear the loop |
| F / G | Audio: speed one step down / up (4th, 5th, octave); hold ½ s: an octave |
| F# | Audio: speed 1×; hold ½ s: speed mode varispeed → pitch → stretch |
| G# | Audio: loop level −; hold ½ s: loop before / after the resonator |
| **A** | **Notes: record → close and play → stop → play** |
| **Hold A (1 s)** | **Notes: clear the sequence** |
| A#/B♭ | Audio: loop level + |
| B | Audio: reverse on/off |

After pressing A to start recording, release the Mode buttons and play the note keys;
press both Mode buttons + A again to close the loop. Recorded notes follow the current
octave and mode (not recorded or replayed in Cave mode). Holding both Mode buttons for
three seconds without pressing a key still saves preferences.

**Looper latch.** To use the looper layer without holding the Mode buttons, power on while
holding both B keys (the LEDs show red for latch on, white for off; saved at once), or set
Looper Latch in the configuration page. With the latch on, a tap of both Mode buttons locks the
looper layer and another tap unlocks it (red / white blinks); while it is locked the keys act as
in the table above without holding Mode, and both LEDs flash red briefly every 1.2 s (white in
Bar mode). Holding both Mode buttons, the three-second save and single-Mode mode changes work
as before; only the tap of both Mode buttons, which otherwise changes both sides' modes, is
taken over.

**Live input during playback.** By default a playing or overdubbing loop replaces that side's
live input: what you play is recorded in overdub but not heard until the loop comes round.
Turn on Live Input During Loop Playback in the configuration page (or the Loop Monitor) to hear
the input at -6 dB with the loop, in playback (without recording it) and in overdub (before
v4.30-duallooper.15 overdub always let the input through). It applies to both sides and is
saved with the other settings.

Speed steps are pure ratios: 1/4, 1/2, 2/3, 3/4, 1, 4/3, 3/2, 2 (two octaves down to an octave
up, through fourths and fifths). A short F or G press moves one step from the current speed;
holding it for half a second halves or doubles the speed instead. Speed returns to 1× at power-on.

Holding F# for half a second cycles that side's speed mode (seven LED blinks):
**varispeed** (white) changes pitch and loop duration together, like tape; **pitch** (purple)
shifts the pitch by the speed step while the loop keeps its length and stays in time;
**stretch** (yellow) changes the tempo by the speed step while the pitch stays put. Pitch and
stretch use short grains (~65 ms), so they sound slightly granular, most of all two octaves
down. Overdub records at the play position in every mode. The mode returns to varispeed at
power-on.

**Before or after the resonator.** Holding G# for half a second (six LED blinks: yellow
before, purple after; the level step of the press is undone) moves that side's audio loop.
**Before** (the default) the loop feeds the resonator, as always. **After**, the loop records
and plays the side's output: the resonator keeps sounding the live input at full level and the
loop plays on top, so you can freeze a resonated chord, change mode or notes and play over it.
The loop stores audio at about 4.9 kHz, so a loop recorded after the resonator sounds darker
than the resonator itself. After the resonator the loop takes that side's output channel as it
leaves the pan, so with a non-default pan it records the stereo mix of that channel.

**Gate mode.** Holding C# for half a second (the press still starts playback) steps that
side's gate through four modes, shown by six LED blinks: **off** (white), **hold** (red),
**one-shot** (yellow) and **trigger** (purple). In every gated mode the playing loop is silent
until a note key or a MIDI note on the side's channel arrives, and each new key or note
restarts it from the beginning (from the end in reverse) after a ~2 ms fade, so retriggers
do not click. **Hold** loops while a key is held and stops when every key is released;
**one-shot** plays the loop (or its playback window) once and stops at the end, or earlier on
release; **trigger** plays it once to the end whatever the release, like a sampler's one-shot. Before the resonator, the key also sets the resonator note, so the
loop becomes the exciter of the note you play; after it, the loop is a sample you trigger.
Keys replayed by the note looper restart the loop too; in hold they keep the gate open while
the sequence plays, in trigger each replayed key plays one shot. With [Keys play](#keys-play-the-loop)
set to Loop, the keys also transpose each shot. Overdub ignores the gate. Cave keys edit mutes and do not trigger it.

Both settings are also available as MIDI CC 88 and 89 (CC 89: 0–31 off, 32–63 hold, 64–95
one-shot, 96–127 trigger; from v4.30-duallooper.14, before which 64–127 meant on) and in the
Loop Monitor, and return to before the resonator with the gate off at power-on.

Each loop also has a playback window: its start and end (MIDI CC 90 and 91, the Loop Monitor
by dragging the edges on the waveform, or the norns CTRL page) choose the part of the recording
that plays. The rest is kept, so widening the window brings it back; a new recording or clear
plays the whole loop again. See [`DUAL_LOOPER.md`](DUAL_LOOPER.md).

Each side has an output filter too: low, high or band pass with cutoff and resonance (MIDI
CC 92, 93 and 94, the Loop Monitor or the norns CTRL page). It shapes everything the side
plays, resonator and loops included, and is off at power-on. Set it to **loop only** (MIDI
CC 96, Loop only in the Loop Monitor, `filter on` on the norns CTRL page) and it filters just
the loop's playback, leaving the resonator and the live input clean; with the loop before the
resonator, the loop is filtered before it excites the resonator.

LEDs: a full audio buffer switches to playback by itself and blinks that side red/white;
each audio loop restart flashes the side purple (white in Cave mode).

**Master low cut and compressor.** The codec (AC101) also filters and compresses the whole
output, at no cost to the audio processing: a low cut (off or 20–1000 Hz, 6 dB/octave) and a
compressor (threshold −40–0 dBFS, ratio off or 2:1–20:1, makeup 0–12 dB, attack 1–200 ms,
release 10–2000 ms). A mono bass (off or 40–300 Hz) sums left and right to the centre below the
set frequency and keeps the stereo image above it. Set them in the Loop Monitor's Master sliders
(it also shows an estimate of the compressor's gain reduction), on norns or over USB serial; for
now they are runtime only (off at power-on). See [`DUAL_LOOPER.md`](DUAL_LOOPER.md).

## Loop Monitor

![Loop Monitor](doc/images/loop-monitor.png)

[`Tools/loop_monitor.html`](Tools/loop_monitor.html) is a single-file page that shows
both loopers live over USB: audio loop waveform and play position, note loop events, length, speed,
level and direction, the panel keys and controls, the looper latch (Locked while the layer is locked), and input/output levels (scrolling waveform plus a dot meter that turns red on clipping). Its only controls are each
side's Mode select (any of the [resonator modes](#resonator-modes), v4.30-duallooper.10 or later), Keys select ([what the keys play](#keys-play-the-loop), v4.30-duallooper.14 or later), Pan slider (see below), SOS slider (sound on sound: the share of the loop kept on each
overdub pass, 0–100%, same as MIDI CC 83; starts at 80% and is not saved), speed mode buttons
(varispeed / pitch / stretch, MIDI CC 87), speed step buttons (the same steps as F/G, MIDI CC 86)
a Reverse toggle per side (v4.30-duallooper.14 or later, MIDI CC 85),
and the Looper latch and Live input in playback checkboxes (running state, saved like the other
settings). Open it from disk in
desktop Chrome or Edge (Web Serial) and press Connect. Close it before using the Arduino serial
monitor, the configuration page or the web flasher. Requires firmware v4.30-duallooper.5 or later; the
looper latch needs v4.30-duallooper.8 or later and live input v4.30-duallooper.9 or later
(hidden on older firmware).

## norns

[`Tools/norns/wingie_monitor`](Tools/norns/wingie_monitor) is a [norns](https://monome.org/docs/norns/)
script that shows both loopers on the norns screen and drives them from its keys and
encoders over the Wingie2's USB serial port (one USB cable, no MIDI interface): record,
play, overdub and stop, the playback window, speed and loop level, plus every Loop Monitor
control, the note loops, the panel state and the input/output meters. It needs norns 250926
or later (with the `serial` module) and firmware v4.30-duallooper.11 or later for the
transport and loop level (v4.30-duallooper.12 for the playback window). To install it, paste this line in the maiden REPL (norns.local in a browser):

```lua
os.execute("rm -rf /tmp/wl && git clone -q --depth 1 https://github.com/becks/Wingie2-looper /tmp/wl && rm -rf /home/we/dust/code/wingie_monitor && cp -r /tmp/wl/Tools/norns/wingie_monitor /home/we/dust/code/ && rm -rf /tmp/wl && sync")
```

then load `wingie_monitor` from SELECT and connect the Wingie2 to a norns USB port with a data
cable. norns powers the Wingie2 over USB: use a norns supply that holds 5.1 V / 3 A, or
norns may reboot when the Wingie2 is plugged or unplugged.

The same folder is also a norns **mod**, with the same pages in the system menu, so you can
control the Wingie2 while another script runs: enable it in SYSTEM → MODS (E3), then
SYSTEM → RESTART. Pages, controls, the mod and troubleshooting: [`Tools/norns/wingie_monitor/README.md`](Tools/norns/wingie_monitor/README.md).

## Resonator modes

Besides the original five (Poly, String, Bar, Cave, Ratio) each side has fourteen more modes,
all pitched like String and Bar: one note, the nine resonators ringing at that note times a
fixed table of partials, the same note keys, tap sequence, threshold and octave behaviour, and a
steady white LED. They cost no extra CPU (only the resonator frequencies change).

| # | Mode | Partials |
|---|------|----------|
| 5 | Piano | harmonics slightly stretched, like a stiff string |
| 6 | Tube | odd harmonics only (closed tube) |
| 7 | Membrane | drum head, inharmonic |
| 8 | Bell | church bell, hum an octave below |
| 9 | Glass | wine glass, widely spaced |
| 10 | Gong | free circular plate |
| 11 | Plate | rectangular plate |
| 12 | Fifths | octaves and fifths over four octaves |
| 13 | Major 9 | open major 7/9 chord (just intonation) |
| 14 | Minor 11 | minor 7/9/11 chord (just intonation) |
| 15 | Air | the root with harmonics 7–16 |
| 16 | Chorus | root, fifth and octave, each at −6, 0 and +6 cents (slow beating) |
| 17 | Tanpura | Pa–Sa drone with harmonics |
| 18 | Custom | the nine Ratio profile ratios on one note |

The consonant tables (Fifths to Tanpura) suit pads and drones; the physical ones (Piano to Plate)
suit clicks, taps and noise bursts. The Mode button steps through all nineteen by default; tick
only the ones you want in "Modes in the Mode Button Cycle" in the
[USB configuration page](#wingie2-usb-configuration) and Save. The Mode fields of the
configuration page and the Loop Monitor select any mode directly, and so does MIDI CC 9 on the
side's channel (value = mode number, 0–18). CC 0 keeps its five bands for the original modes.
Requires v4.30-duallooper.10 or later.

## Keys play the loop

Each side's note keys (and MIDI notes) can play the resonator as always, the audio loop, or
both. Choose with **Keys Play** in the [configuration page](#wingie2-usb-configuration)
(saved), the Loop Monitor's Keys select, the norns CTRL page or params, or MIDI CC 95 on the
side's channel (0–42 resonator, 43–85 loop, 86–127 both).

- **Resonator** (default): the keys set the resonator's notes; the loop is untouched.
- **Loop**: the keys transpose the loop like a sampler, in semitones. C with the octave switch
  in the middle plays it as recorded, so the panel covers an octave below to almost two above
  (0.5–3.8×). For MIDI notes the side's panel C (48 left, 60 right) is the reference, within
  two octaves either way. The resonator stays on its last note.
- **Both**: each key sets the resonator note and transposes the loop by the same interval.

The speed mode decides how the loop moves: varispeed like tape (pitch and length together),
pitch (the loop keeps its length; slightly granular) or stretch (length only). The octave
switch moves a transposed loop with it, F/G and the speed buttons still step from wherever the
loop is, and the last command wins. Recorded note loops replay through the same path, so with
Loop the note looper plays melodies with the audio loop. Cave mode keeps its keys for mutes.
Requires v4.30-duallooper.14 or later.

## Stereo pan

Each side's output (resonator plus dry signal) can be placed anywhere in the stereo field with an
equal-power pan after the resonator. By default the left side stays hard left and the right side hard
right, exactly as before. Pan has no panel control: set it from the
[USB configuration page](#wingie2-usb-configuration) (Pan field, 0 = left, 1 = right, saved with Save),
from the Loop Monitor's Pan slider (saved by holding both Mode buttons for 3 s or by Save in the
configuration page), or with MIDI CC 10 (MSB) / CC 42 (LSB) on that side's channel (the Both channel moves both sides;
CC 10 = 64 is the center). A pan received over MIDI is also kept by the next Save.

## Resonator envelope

Each side can put an ADSR envelope on its resonator (wet) output, so the resonator sounds only
while you play: the keys and notes that play the side open it — panel keys (not in Cave mode, where
they edit mutes), MIDI notes on the side's channel, MPE notes assigned to the side and replayed note
loops — or the signal entering the side's resonator rising above the envelope threshold: the live
input, or the audio loop's playback when the loop is before the resonator, so a recorded hit reopens
it on every pass and the loop Level sets how far it goes past the threshold (Trigger: Keys, Input or
Both, Both by default; Threshold −90 to 0 dBFS input peak, −40 by default, closing 6 dB lower; every new
crossing restarts the attack and the release starts when the input falls back below). Every new note restarts the attack from the current level, the gate stays
open while any note is held, and the release starts when the last one is let go. The dry signal is not affected.
It is off by default (the wet signal passes unchanged). Set it on the
[USB configuration page](#wingie2-usb-configuration): Resonator Envelope (Off/On), Attack, Decay and
Release in seconds (0.001–10 s each) and Sustain level (0–1); the
defaults (5 ms, 0.3 s, 1, 1 s) make it a simple attack/release envelope. The [Loop Monitor](#loop-monitor)
has the same controls in each side's Envelope row (On, Keys/Input/Both, Thr, A, D, S, R), an input meter with the
threshold (drag it) and a GATE lamp, and a graph of the shape whose handles can be dragged, with the
envelope's level now; the norns mod has the same settings as CTRL rows and params. The values are saved with Save in
the configuration page or by holding both Mode buttons for 3 s. The envelope runs at the audio block rate (1.45 ms) and is smoothed to the sample rate, so
the shortest attack is about 2–3 ms. Over the serial protocol: `set_param` on `left`/`right` with
`env_on`, `env_a`, `env_d`, `env_s`, `env_r`, `env_t` (0 keys, 1 input, 2 both), `env_th` (dB), `get_env` to read them back and `env_level` for the
input meter; `hello` advertises `resonator_env`. Requires v4.30-duallooper.16 or later.

![Wingie2 Front Small](https://user-images.githubusercontent.com/4593629/158756306-aa6c1218-f6ec-44c0-8c54-b04b49531801.jpg)

[**如何建立编程环境**](https://github.com/mengqimusic/Wingie2#中文)（适用于想更改或编写固件的人，如果只想重刷固件请见右侧 Releases）

[**How to build programming environment**](https://github.com/mengqimusic/Wingie2#english) (For those who want to modify or write their own firmware, if you just want to flash original firmware, see Releases on the right side)

## Wingie2 USB 配置

[`Tools/wingie_config.html`](Tools/wingie_config.html) 是可直接部署或植入现有网站的单文件
配置页。CSS 与 JavaScript 全部内联，不需要 SoftAP、Wi‑Fi、CDN、Node 或 Python；浏览器
通过 USB Web Serial 与 Wingie2 通信。当前页面要求设备运行 `config schema 6` 固件，不兼容
旧的 schema 1–5 配置固件。

1. 使用桌面版 Chrome、Edge 或其他支持 Web Serial 的 Chromium 浏览器，通过 HTTPS 打开页面；
2. 关闭 Arduino Serial Monitor 等占用 Wingie2 串口的软件；
3. 点击“连接 Wingie2”，选择对应的 USB 串口；
4. 连接成功后，页面读取一次完整设备快照，之后每秒在后台轻量轮询：平时只重读状态与设置，
   仅当 Ratio profile 的 revision 变化时才重读 Ratio 全量、当某侧 Cave bank 的 revision 或
   active bank 变化时才重读该 bank；对 status 响应中尚不提供 Cave revision 的旧固件，自动
   回退为每秒全量重读。有效编辑会立即写入设备并作用于当前运行状态，不需要 Apply。编辑、
   实时写入和 Save 期间自动跳过后台轮询；
5. 若实体控件、MIDI 或其他软件改变了设备，后台轮询会在空闲时把变化同步到页面；写入会等待
   进行中的轮询结束，轮询结果落地前也会复查是否有更新的写入，合入时 revision 只进不退，
   不会用旧快照覆盖较新的本地状态。若写入遇到 revision 冲突，页面会自动重读对应资源、保留
   未提交的编辑，并以新 revision 重试一次，只有再次冲突才报错。也可以点击 Refresh 立即重读；
6. 确认声音后点击“Save to Flash”并确认，才会写入 flash 并在重启后保留。

左右声道分别设置 Mode 与 Input Threshold。网页不显示或编辑 Mix、Decay、Volume；它们是仅当前
运行的共享实体旋钮参数，直接由 Wingie2 面板控制，不写入 flash。

Save 会持久化 A3、Tuning、Pre/Post Clip Gain、三个 MIDI 通道路由、左右 Mode 与 Input
Threshold、MPE 开关、线路输入立体声/单声道、Looper 锁定、Looper 播放时的实时输入、Mode 按键循环包含的模式、左右音符键演奏的对象（共鸣器 / 循环 / 两者）、共享 Ratio profile，以及左右各 3 个 Cave bank 的频率和 mute。Ratio profile 由
左右声道共用，9 个 ratio 按每 3 个一组分为 Voice 1/2/3；Ratio 模式下三个复音分别使用
Voice 1/2/3 的比例，页面提供“复制 Voice 1 到 Voice 2、3”按钮将 Voice 1 的比例复制到另外两组 Voice。
Factory Ratio 和导入配置都先改变运行状态，仍需 Save。Cave 频率范围为
`16.00–16000.00 Hz`，以 `0.01 Hz` 为步进；页面不提供 Cave factory reset。

若页面放在 iframe 中，iframe 需要 `allow="serial"`，服务器也必须允许相应的
`Permissions-Policy: serial=(self)`。Safari、Firefox、移动浏览器和非安全 HTTP 页面不在
当前支持范围内。

## Wingie2 USB Configuration

[`Tools/wingie_config.html`](Tools/wingie_config.html) is a self-contained page that can be deployed
or embedded directly. It uses USB Web Serial and has no SoftAP, Wi-Fi, CDN, Node, or Python
dependency. The current page requires firmware that reports `config schema 6`; older schema 1–5
configuration firmware is not compatible.

Open it from an HTTPS origin in a desktop Chromium browser, close any other software using the serial
port, and connect the Wingie2 port. The page reads one complete device snapshot when it connects, then
polls lightly once per second in the background: it normally re-reads only status and settings,
re-reading the full Ratio profile only when its revision changes and a Cave bank only when that bank's
revision or the active bank changes; on older firmware whose status response does not report Cave
revisions, it falls back to re-reading the full snapshot every second. Every valid edit is written to
the running instrument immediately, with no Apply step, and background polling is skipped while edits,
live writes, or Save are in flight. If hardware controls, MIDI, or other software changes the
instrument, the next idle poll brings the page up to date: a write waits for any poll already in
flight, polled data is re-checked for newer writes before being applied, and merging never rolls a
revision back, so a stale snapshot cannot overwrite newer local state. On a revision conflict the page
automatically re-reads the affected resource, keeps any unsubmitted edits, and retries once with the
new revision; only a second conflict is reported as an error. Use Refresh to re-read immediately, and
the confirmed “Save to Flash” action only when the current persistent settings should be written to
flash.

The page exposes independent Mode, Input Threshold and Pan controls for the left and right channels. It does
not display or edit Mix, Decay, or Volume: those are runtime-only shared physical controls on Wingie2
and are not written to flash.

Save persists A3, Tuning, Pre/Post Clip Gain, all three MIDI channel routes, left/right Mode, Input
Threshold and Pan, the MPE switch, line-input stereo/mono, the looper latch, live input during playback, the modes in the Mode button cycle, what each side's keys play (Keys Play), each side's resonator envelope, the shared Ratio profile, and all three Cave banks
for each channel, including frequency and mute. The shared Ratio profile's nine ratios are grouped into Voices 1/2/3, three ratios per
voice; in Ratio polyphonic mode, the three voices use the ratios of Voices 1/2/3 respectively, and the
“Copy Voice 1 to Voices 2&3” button copies Voice 1's ratios into the other two voices. Factory Ratio
and imported settings first change the running state and still require Save.
Cave frequencies cover `16.00–16000.00 Hz` in `0.01 Hz` steps. The page has no Cave factory reset.

For an iframe, add `allow="serial"` and serve a compatible
`Permissions-Policy: serial=(self)` header. Safari, Firefox, mobile browsers, and insecure HTTP
origins are not supported.

## MPE

MPE 由网页配置的开关控制（config schema 6，出厂默认关闭，闪存持久）。关闭时无 Zone，
Channel 1–16 全部走可配置常规 Left/Right/Both 路由（出厂默认 1/2/3），Channel 13 调律、
14/15 Cave 频率、16 全局设置 CC 均可用。开启时为标准 Lower Zone（Manager Channel 1 +
Member Channels 2–16）：每个 Note On 按到达顺序在左右引擎间交替分配（Cave 侧跳过），
Manager Pitch Bend/CC 全局（两侧），Member Pitch Bend 逐音；此时常规路由与 Channel
13–16 控制 CC 均被 Zone 接管（调律用逐音 Pitch Bend，Cave/全局设置走网页）。开关是 Zone
唯一权威：MCM（RPN 6）仅在开启时可调整 Zone，关闭时被忽略。RPN 0 支持 Manager/Member
弯音量程（默认 ±2 / ±48）。MPE 来源可在 Note On 前发送逐音 Pitch Bend 实现外部
alternate tuning，详见 [`MPE.md`](MPE.md) 与 [`ALT_TUNING.md`](ALT_TUNING.md)。当前实现
范围是 Zone、逐音 ownership、Pitch Bend，以及 Channel Pressure（0xD0）衰减（复音、比例模式每音最多 2 秒、一侧最多 6 秒；琴弦、音块与常规整侧单音 6 秒）；CC 74 不映射。

MPE is controlled by a switch in the USB configuration page (config schema 6, factory default
off, persisted in flash). Off: no zone — Channels 1–16 all follow the configurable conventional
Left/Right/Both routing (factory defaults 1/2/3); Channel 13 tuning, 14/15 Cave-frequency and
16 global-settings CCs remain reachable. On: a standard Lower Zone (Manager Channel 1, Member
Channels 2–16) — each Note On is assigned to the left/right engines in alternating arrival
order (Cave-mode sides are skipped); Manager Pitch Bend/CC is global (both sides), Member Pitch
Bend is per-note; the conventional routes and the Channel 13–16 control CCs are taken over by the
zone (use per-note Pitch Bend for tuning and the configuration page for Cave/global settings).
The switch is the only zone authority: MCM (RPN 6) may resize the zone only while on and is
ignored while off. RPN 0 sets Manager/Member bend ranges (±2/±48 default). An MPE source can
provide alternate tuning via per-note Pitch Bend before Note On — see [`MPE.md`](MPE.md) and
[`ALT_TUNING.md`](ALT_TUNING.md). Channel Pressure (0xD0) and CC 74 each cover half of a
linear 0–254 pressure travel, lengthening decay (Poly/Ratio up to 2s per note, 6s per side;
String/Bar and conventional whole-side expression add 6s for the single owner); other CCs
are not mapped.

## 网页刷机 / Web Flasher

[`Tools/wingie_flasher.html`](Tools/wingie_flasher.html) 是独立的发布刷机页，不与配置页共用
Web Serial 状态机。它从 ESP32 ROM bootloader 识别芯片后，只写 `0x1000`、`0x8000`、
`0xe000`、`0x10000` 四段；标准流程不整片擦除、不读取 app0，也不写 `0x9000` NVS。
发布维护者使用 [`Tools/firmware_release/README.md`](Tools/firmware_release/README.md) 中的工具
验证镜像、生成 manifest、SHA256SUMS、中英文说明及内嵌全部固件的 standalone HTML。
Squarespace 应使用按钮打开部署在 GitHub Pages 等静态 HTTPS 主机上的 standalone 页面，
不要使用 iframe 或 Code Block。支持范围是 HTTPS 上的桌面 Chrome/Edge。

[`Tools/wingie_flasher.html`](Tools/wingie_flasher.html) is a separate release flasher. It identifies
the chip through the ESP32 ROM bootloader and writes only the four fixed images at `0x1000`, `0x8000`,
`0xe000`, and `0x10000`. The normal flow never performs a full-chip erase, reads app0, or writes the
NVS region at `0x9000`. See [`Tools/firmware_release/README.md`](Tools/firmware_release/README.md) for
the validated release-package workflow and generated single-file flasher. Squarespace should link to
the standalone page as a top-level HTTPS navigation rather than embedding an iframe. Desktop
Chrome/Edge over HTTPS is supported.

## 编译过程 Compiling

安装 [Faust](https://faustide.grame.fr/)  并将路径加入 PATH（osx）Install [Faust](https://faustide.grame.fr/)  and add it to PATH (osx) 

在编写完 .dsp 文件之后，使用 `faust2esp32 -ac101 -lib <Your File Name>.dsp` 命令编译 Faust .dsp 文件，解压所生成的 zip 文件，并将内容移至你的 Arduino 代码文件夹下。可以通过建立批处理文档将此过程自动化，以节省时间。下面的例子是 OSX 上的做法。

To compile Faust .dsp file, use the command `faust2esp32 -ac101 -lib <Your File Name>.dsp` then unzip the generated file and put them into your Arduino sketch folder. You can also automate this process by creating a batch processing file. Following is an example for OSX.


```
#!/bin/bash
cd "$(dirname "$BASH_SOURCE")" || {
    echo Error getting script directory >&2
    exit 1
}

faust2esp32 -ac101 -lib <Your File Name>.dsp

unzip -o <Your File Name>.zip

mv -f ./<Your File Name>/*.* ./<Your Arduino Sketch Folder>
```

在 Windows 上，可创建相同功能的 .bat 文件。

A .bat file of identical functions can be created for Windows.

## 如何建立编程环境 How to build programming environment

### 中文

1. 下载 Arduino https://www.arduino.cc/en/software

2. 打开下列菜单，在“附加开发版管理器网址“中填入下面的链接 https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json

![c1](https://user-images.githubusercontent.com/4593629/158773019-20344ef1-9385-4675-83df-5215cc4624f3.jpg)
![c2](https://user-images.githubusercontent.com/4593629/158773026-535a0e4e-a833-4929-b494-8c8754f4ec60.jpg)

3. 在 Arduino 软件中，打开菜单 工具-开发版-开发板管理器，搜索 ESP32 并安装。安装完毕之后选择 ESP32 Dev Module

![c3](https://user-images.githubusercontent.com/4593629/158773034-031a8ea6-4bb5-45df-b1db-b1e0d5831ea9.jpg)
![c4](https://user-images.githubusercontent.com/4593629/158773127-2696f499-18b2-4192-ad1d-3f975e0981c3.jpg)

4. 将 “Libraries” 中的内容放到 文稿/Arduino/Libraries 下面

5. 打开 Arduino 软件，点击菜单 项目->加载库->库管理器。搜索并安装 Francois Best 的 MIDI Library 和 Adafruit AW9523 库

![c5](https://user-images.githubusercontent.com/4593629/158773259-5106c61e-e7c4-4058-86ce-c3d557acafad.jpg)
![c6](https://user-images.githubusercontent.com/4593629/158773832-44c7d6b6-0509-4fd3-877c-ded94093ca39.jpg)

6. 打开 Wingie2.ino。选择端口（cu.usbserial-xxxxx 或者 cu.SLAB_USBtoUART）。点击菜单 工具->Upload Speed 改成 460800，点击上传

### English

1. Download Arduino https://www.arduino.cc/en/software

2. Open the preferences and paste this web address in "Addtional Boards Manager URLs" https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json

![c1](https://user-images.githubusercontent.com/4593629/158773019-20344ef1-9385-4675-83df-5215cc4624f3.jpg)
![c2](https://user-images.githubusercontent.com/4593629/158773026-535a0e4e-a833-4929-b494-8c8754f4ec60.jpg)

3. In Arduino software, open the menu Tools-Development Board-Board Manager, search for ESP32 and install (use version 2.0.4 -- this project does not work properly yet with version 2.0.5)

![c3](https://user-images.githubusercontent.com/4593629/158773034-031a8ea6-4bb5-45df-b1db-b1e0d5831ea9.jpg)
![c4](https://user-images.githubusercontent.com/4593629/158773127-2696f499-18b2-4192-ad1d-3f975e0981c3.jpg)

4. Copy the files in the "Libraries" directory of the project to Documents/Arduino/Libraries

5. Open Arduino software, click menu Sketch->Include Library->Manage Libraries. Install MIDI Library by Francois Best and Adafruit AW9523 Library

![c5](https://user-images.githubusercontent.com/4593629/158773259-5106c61e-e7c4-4058-86ce-c3d557acafad.jpg)
![c6](https://user-images.githubusercontent.com/4593629/158773832-44c7d6b6-0509-4fd3-877c-ded94093ca39.jpg)

6. Open Wingie2.ino. Choose port (on macOS, is should be named cu.usbserial-xxxxx or cu.SLAB_USBtoUART; on Windows, it will probably be named COMxxx). click menu Tools->Upload Speed, change it to 51200, hit upload

---

http://mengqimusic.com

Including a part of the I2C Device Library http://i2cdevlib.com/

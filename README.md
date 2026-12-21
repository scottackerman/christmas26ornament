# Christmas26: the Pocket Radio Ornament

A plug-in Christmas ornament that plays its own little radio station from a microSD card. It shuffles a library of Christmas songs, drops in "call-ins" (spoken clips) that can each have a dedicated song, plays station bumpers, and crackles with real-sounding static whenever you turn the tuning dial. Red and green light strings dance to the music, and a pair of RGB LEDs make a flickering fire glow inside the house.

The firmware runs on a Waveshare ESP32-S3-Zero and is written for the Arduino IDE.

---

## Project layout

```
README.md          this file
wiring.png         the breadboard wiring diagram (shown below)
Christmas26/       the Arduino sketch: open Christmas26.ino in the Arduino IDE
  Christmas26.ino
  config.h
  radio.cpp
audio/             the SD card's folder structure: copy its contents to the card
  songs/
  callins/
  dedications/
  bumpers/
```

Add `static.wav` (and, if you use it, `callin-bumper.wav`) at the top level of `audio/`, next to the folders.

## Contents

1. [What it does](#what-it-does)
2. [Hardware](#hardware)
3. [Pin map](#pin-map)
4. [Wiring](#wiring)
5. [Breadboard layout](#breadboard-layout)
6. [The SD card](#the-sd-card)
7. [Preparing audio files](#preparing-audio-files)
8. [Software setup and uploading](#software-setup-and-uploading)
9. [Configuration](#configuration)
10. [USB drive mode](#usb-drive-mode)
11. [Serial Monitor and error signals](#serial-monitor-and-error-signals)
12. [Troubleshooting](#troubleshooting)
13. [How the code works](#how-the-code-works)
14. [Adding and removing songs](#adding-and-removing-songs)

---

## What it does

### Controls

| Control | What it does |
|---|---|
| **Volume knob** | Turn to set the volume. Turn all the way down until it **clicks off** and the radio goes silent and dark. Click it back on and the radio restarts with static, then bumper1, and picks up the shuffle where it left off. |
| **Tuning dial** | Turn right for the **next** track, left for the **previous** one, each through a burst of static. The static lasts as long as the dial is moving. A fast flick **coasts** a few tracks. |
| **Call-in button** | Plays a **call-in right away**, after a short burst of static. Each press takes the next call-in from the rotation. |

### What you hear

- **Power-on:** a swell of static, then **bumper1**, then the shuffle.
- **Bumpers:** after every 5 songs, a bumper plays, alternating bumper1 and bumper2.
- **Static:** plays between two songs, and whenever the dial turns or the button is pressed. Bumpers, call-ins and dedications cut straight in without static.
- **Scheduled call-ins:** spread evenly through the shuffle. With 30 songs and 6 call-ins, for example, one comes about every 5 songs. Each one is preceded by **callin-bumper.wav**, if that file is on the card.
- **Spacing:** after power-on, or after **any** call-in (scheduled or from the button), the next scheduled call-in waits at least one full gap of songs. Call-ins never bunch up.
- **Dedications:** a call-in can have its own song. Put a song with the **same file name** in the `dedications` folder, and it starts the moment the call-in ends.
- **Button call-ins:**
  - These never get the callin-bumper.
  - If the call-in has no dedication, the radio goes **back to the song you interrupted**, about 2 seconds before where it stopped.
  - Turning the dial back during a button call-in also returns to the interrupted song.

### The shuffle rules

- **Every song plays once before any song repeats.** Skipping ahead with the dial counts as playing.
- **Every call-in plays once before any call-in repeats**, counting scheduled and button call-ins together. Dedications follow their call-ins.
- **Progress is remembered** through power-offs. Clicking the knob off and on, or unplugging, picks up where it left off.
- **Adding or removing files doesn't restart the round.** New songs join the part of the round still to come, deleted songs drop out, and songs already played stay played.
- **Rewinding with the dial** replays what you've already heard, on purpose. Turning back **past the start of the round** deals a fresh random order of the songs that **haven't played yet** this round.
- The first song of a new round is never the song that just ended the previous round.

### Lights

| What's playing | Red and green strings |
|---|---|
| **Songs** | Pulse with the music's loudness. Red and green **trade places** every few seconds, so one is brighter and the other dimmer. |
| **Call-ins and bumpers** | Both strings glow together, following the voice. |
| **Static** | Both strings **crackle** randomly. |
| **Silence or between tracks** | A soft idle glow. |
| **Knob clicked off** | Dark. |

Loudness is mapped in decibels with a brightness floor, so the strings are bright on loud parts but still glow softly in quiet ones.

The **fire glow** (two RGB LEDs inside the house) flickers on its own: an uneven, warm flicker with an occasional flare-up, independent of the music. Its orange color comes from the resistors on the LEDs, not from the code.

---

## Hardware

| Part | Qty | Notes |
|---|---|---|
| Waveshare ESP32-S3-Zero (8MB flash, 8MB PSRAM) | 1 | The brain. Leave GPIO21 alone, since it drives the onboard RGB LED. |
| Adafruit MicroSD Breakout Board+ (ADA254) | 1 | Powered from **5V**. It has its own 3.3V regulator and level shifter. |
| microSD card, 32GB or smaller | 1 | FAT32 (MBR). Use a name-brand card: a PNY Elite 32GB works well. Some older or no-name cards fail in the board's SPI mode even though a computer reads them fine. |
| MAX98357A I2S amplifier board | 1 | Leave its **SD** and **GAIN** pins unconnected. |
| Speaker, 4–8Ω, 2–3W | 1 | Connects to the amp's screw terminal. |
| 100µF electrolytic capacitor | 1 | Across the amp's Vin and GND. |
| 10k linear potentiometer **with built-in click switch** ("B10K with switch") | 1 | Volume knob and on/off. |
| 0.1µF ceramic capacitor ("104") | 1 | Smooths the volume reading. |
| KY-040 rotary encoder module | 1 | Tuning dial. The thread is usually M7×0.75 (search "EC11 nut"). |
| Push button (2-lead, or a 4-leg tactile) | 1 | Call-in button. |
| PN2222A NPN transistors | 3 | Red string, green string and fire. |
| 330Ω resistors | 3 | One per transistor: board pin → center leg. |
| 10k resistors | 3 | One per transistor: center leg → ground. |
| Red and green USB fairy-light strings | 2 | Single color, steady-on. |
| Resistors for the strings | as needed | In the + wire of each string if its plug's resistor was removed. Start with 100Ω. |
| 5mm RGB LEDs, common cathode, diffused | 2+ | Fire glow. |
| 220Ω and 1k resistors | 1 each per RGB LED | 220Ω on the red leg, 1k on the green leg. |
| Half-size breadboard (BusBoard BB400 or Adafruit #64) | 1 | The permanent board inside the house. |
| USB-C cable and 5V phone charger | 1 | Power goes into the Zero's own USB-C port. |

---

## Pin map

| Function | GPIO | Notes |
|---|---|---|
| Volume knob wiper | **1** | Analog input |
| Amp BCLK | **2** | |
| Knob click switch | **3** | Other switch wire to ground. Switch closed = on. |
| Amp LRC | **4** | |
| Amp DIN | **5** | |
| Dial CLK | **6** | |
| Dial DT | **7** | |
| Call-in button | **8** | Other leg to ground. Uses the built-in pull-up. |
| Red string transistor | **9** | Through 330Ω |
| SD CS | **10** | |
| SD DI (MOSI) | **11** | |
| SD CLK | **12** | |
| SD DO (MISO) | **13** | |
| Fire transistor | **43** (labeled **TX**) | Through 330Ω. It blinks briefly at startup, which is harmless. |
| Green string transistor | **44** (labeled **RX**) | Through 330Ω |

Power: the **5V** pin feeds the 5V rail, **GND** feeds the ground rails, and the **3V3** pin feeds only the volume knob's top lug and the dial's +.

---

## Wiring

All grounds are connected together: the Zero's GND, both breadboard − rails, and every part's ground.

### Audio

| From | To |
|---|---|
| Zero 5V | 5V rail |
| Zero GND | ground rail (and bridge the two − rails) |
| Amp Vin / GND | 5V rail / ground rail |
| Amp BCLK / LRC / DIN | GPIO2 / GPIO4 / GPIO5 |
| Amp SD, GAIN | nothing |
| 100µF capacitor | long leg (+) to amp Vin, striped leg (−) to amp GND |
| Speaker | amp screw terminal (neither wire to ground) |
| SD 5v / GND | 5V rail / ground rail |
| SD CS / DI / DO / CLK | GPIO10 / GPIO11 / GPIO13 / GPIO12 |
| SD 3v, CD | nothing. The "3v" pin is an **output**. |

### Controls

| From | To |
|---|---|
| Volume knob, end lug at the **"off"** end | ground |
| Volume knob, middle lug (wiper) | GPIO1 |
| Volume knob, other end lug | **3V3** (never 5V: GPIO1 can only read up to 3.3V) |
| 0.1µF capacitor | GPIO1 row to ground |
| Knob switch lugs (the two on the back housing) | one to GPIO3, one to ground |
| Dial + / GND | 3V3 / ground |
| Dial CLK / DT | GPIO6 / GPIO7 |
| Dial SW | nothing |
| Call-in button | GPIO8 and ground (two diagonal legs on a 4-leg button) |

To find the knob's "off" end: with the knob clicked off, measure from the middle lug to each end lug. The end with the **lower** reading is the off end. If the volume works backwards, swap the two end-lug wires.

### Light switches (one per channel)

Each light uses a PN2222A as a switch on its ground side. Hold the transistor flat face toward you, legs down: **E, B, C** from left to right.

| Transistor leg | Connects to |
|---|---|
| **E** (left) | ground |
| **B** (middle) | **330Ω** from the board pin (GPIO9, GPIO44/RX or GPIO43/TX), and **10k** to ground |
| **C** (right) | the light's **− side** |

- **Red / green string:** the **+ wire**, through its resistor, goes to the 5V rail. The **− wire** goes to that string's transistor **C**.
- **Fire RGB LEDs (common cathode):** for each LED, the red leg goes through **220Ω** to 5V and the green leg through **1k** to 5V. The long common leg goes to the fire transistor's **C**, and the blue leg connects to nothing.

**Rules that matter** (each one caused a real problem during the build):
- **A 330Ω must bridge two different rows:** the board-pin row and the center-leg row, or inline on the pin's wire. With both legs in one row it does nothing, and the pin drives the transistor with no current limit.
- **No plain jumper from the center leg to ground.** Only the 10k goes there.
- **The light's − side goes to C, never straight to ground.** On ground, the light stays fully on and ignores the music.
- **Measure every resistor before it goes in.** 330Ω and 10k bands look alike.

### Breadboard basics

- In each numbered row, the 5 holes on **one side** of the center gap (a–e, or f–j) are connected. Rows don't connect across the gap.
- The long + and − rails run the length of the board. Some boards split them in the middle.
- Never put 5V and 3V3 on the same rail.

---

## Breadboard layout

The half-size (30-row) board, oriented with **row 30 at the top** (the Zero's USB end), the **5V side on the left** and the 3V side on the right. A row's five holes on one side of the gap are connected, so any free hole in that row and side works. Dashed lines are wires that leave the board.

![Half-size breadboard wiring diagram](wiring.png)

### Before you plug anything in

- **Check the Zero's pin labels** against the drawing (5V, GND, 3V3, 1–6 on the left; TX, RX, 13–7 on the right). If yours differ, follow the labels: the connections are by pin name.
- **Transistors:** flat face toward the center gap. That puts **E on top**, then B, then C, with this orientation.
- **Green and fire 330Ω resistors cross the gap** in their own row (row 14 and row 11). The board signal reaches them by a jumper into the 5V side of that row. The red one runs straight down from GPIO9 (row 24) to row 17.
- **Keep these holes empty:** the outer column (a) in rows 23–18 on the 3V side, under the red 330Ω's leg; and the + rail hole beside row 27, under the 0.1µF capacitor.
- **Each 330Ω must bridge two rows**: the board-pin row to the transistor's center-leg row (or inline on the pin's wire). A resistor with both legs in one row does nothing.
- **Measure every resistor before it goes in.** 330Ω and 10k look alike; mixed-up values caused most light problems. Check center leg → ground ≈ 10k and board pin → center leg ≈ 330.
- **Strings are wired directly:** + wire through its resistor to the 5V rail, − wire to its transistor's C (never to ground). Backwards just stays dark; swap the two wires.
- **No 3V3 rail:** the volume knob's 3V3 end and the dial's + plug straight into the Zero's 3V3 row (row 28). The right + rail is unused.
- **The SD board covers the left rails at rows 8–1**, and the amp covers them at rows 21–15. Use rail holes elsewhere.
- Row 9 and rows 21–19 on the 3V side are spare, as clearance under the Zero and SD boards.

### Connection checklist

**Power**

- [ ] Zero 5V (row 30, 5V side) → jumper → 5V + rail
- [ ] Zero GND (row 29, 5V side) → jumper → left − rail
- [ ] Left − rail (bottom) → jumper → right − rail (joins the two grounds)
- [ ] USB-C cable → Zero's own USB-C port, through the house opening

**Amp (rows 21–15, 5V side)**

- [ ] Amp Vin (row 21) → jumper → 5V + rail (a free rail hole below the amp)
- [ ] Amp GND (row 20) → jumper → left − rail
- [ ] 100µF capacitor → long leg (+) in row 21, striped leg (−) in row 20
- [ ] Amp BCLK (row 16) → jumper ← Zero GPIO2 (row 26, 5V side)
- [ ] Amp LRC (row 15) → jumper ← Zero GPIO4 (row 24, 5V side)
- [ ] Amp DIN (row 17) → jumper ← Zero GPIO5 (row 23, 5V side)
- [ ] Amp SD, GAIN (rows 19, 18) → nothing
- [ ] Speaker → amp screw terminal; neither wire to ground

**microSD (rows 8–1, 3V side)**

- [ ] SD CS (row 7) → jumper ← Zero GPIO10 (row 25, 3V side)
- [ ] SD DI (row 6) → jumper ← Zero GPIO11 (row 26, 3V side)
- [ ] SD DO (row 5) → jumper ← Zero GPIO13 (row 28, 3V side)
- [ ] SD CLK (row 4) → jumper ← Zero GPIO12 (row 27, 3V side)
- [ ] SD GND (row 3) → jumper → right − rail
- [ ] SD 5v (row 1) → jumper → 5V + rail (around the SD board, to a free rail hole near row 10)
- [ ] SD CD, 3v (rows 8, 2) → nothing

**Controls (off-board wires)**

- [ ] Volume knob 3V3 end → Zero 3V3 row (row 28, 5V side)
- [ ] Volume knob middle (wiper) → Zero GPIO1 row (row 27, 5V side)
- [ ] 0.1µF capacitor → GPIO1 row (row 27) → left − rail
- [ ] Volume knob ground end → left − rail
- [ ] Knob switch wire A → Zero GPIO3 row (row 25, 5V side)
- [ ] Knob switch wire B → left − rail
- [ ] Dial + → Zero 3V3 row (row 28, 5V side)
- [ ] Dial GND → left − rail
- [ ] Dial CLK → Zero GPIO6 row (row 22, 5V side)
- [ ] Dial DT → Zero GPIO7 row (row 22, 3V side)
- [ ] Call-in button → one leg → Zero GPIO8 row (row 23, 3V side); other leg → right − rail

**Red string transistor (rows 18–16, 3V side)**

- [ ] E (row 18) → jumper → right − rail
- [ ] B (row 17) → 330Ω ← Zero GPIO9 row (row 24); 10k → right − rail
- [ ] C (row 16) → red string's − wire
- [ ] Red string's + wire → its resistor (start with 100Ω) → 5V + rail

**Green string transistor (rows 15–13, 3V side)**

- [ ] E (row 15) → jumper → right − rail
- [ ] B (row 14) → 330Ω across the gap from row 14 on the 5V side; 10k → right − rail
- [ ] Row 14, 5V side → jumper ← Zero RX/GPIO44 (row 29, 3V side)
- [ ] C (row 13) → green string's − wire
- [ ] Green string's + wire → its resistor (start with 100Ω) → 5V + rail

**Fire transistor (rows 12–10, 3V side)**

- [ ] E (row 12) → jumper → right − rail
- [ ] B (row 11) → 330Ω across the gap from row 11 on the 5V side; 10k → right − rail
- [ ] Row 11, 5V side → jumper ← Zero TX/GPIO43 (row 30, 3V side)
- [ ] C (row 10) → fire LEDs' common legs (both)
- [ ] Fire LED harness 5V → 5V + rail (220Ω/1k resistors hard-wired at the LEDs)

---

## The SD card

### Layout

```
/songs/            the song library (any number)
/callins/          spoken call-in clips
/dedications/      optional: a song for a call-in, with the SAME file name as the call-in
/bumpers/          bumper1.wav and bumper2.wav
/static.wav        about 8 seconds of radio static (loaded into memory at startup)
/callin-bumper.wav optional: plays before each scheduled call-in
```

### Format

- **FAT32** with a **Master Boot Record**, 32GB or smaller. The SD Association's **SD Card Formatter** app with **Quick format** is the easiest way. It picks the right layout automatically.
- After formatting, copy everything back **in one go**.

### File requirements

Every audio file must be:
- **WAV, plain PCM.** Not float, not the "extensible" WAV type.
- **16-bit**
- **Mono**
- **44.1kHz**

Anything else is **skipped**, and Serial Monitor says which file and why. Stick to plain characters in file names (letters, numbers, spaces, dashes, underscores). Hidden Mac files (`._name`) are ignored.

---

## Preparing audio files

All commands need **ffmpeg** (`brew install ffmpeg`). **Paste commands straight into Terminal.** If they pass through Notes or another app, quotes can become curly, and the shell hangs at `dquote>`. If that happens, press Ctrl+C and paste again.

Every conversion **levels the volume first** (`loudnorm`), so everything plays at a matching loudness, and **then trims leading silence**. Doing it in that order keeps quiet recordings from being trimmed to nothing.

### Convert a whole library (from a folder of originals)

Run this from a folder containing `songs`, `callins`, `bumpers` and `dedications` (original files, any format), plus `static.*` and `callin-bumper.*`. It builds a ready-to-copy `sdcard` folder:

```bash
LEVEL="loudnorm=I=-16:TP=-1.5:LRA=11"
TRIM="silenceremove=start_periods=1:start_duration=0.05:start_threshold=-60dB:start_silence=0.1"
rm -rf sdcard && mkdir -p sdcard
for d in songs callins bumpers dedications; do
  mkdir -p "sdcard/$d"
  find "$d" -maxdepth 1 -type f ! -name '.*' | while read -r f; do
    n=$(basename "$f")
    ffmpeg -nostdin -hide_banner -loglevel error -y -i "$f" -vn -ac 1 -ar 44100 -c:a pcm_s16le -af "$LEVEL,$TRIM" "sdcard/$d/${n%.*}.wav"
  done
done
for s in callin-bumper.*; do ffmpeg -nostdin -hide_banner -loglevel error -y -i "$s" -vn -ac 1 -ar 44100 -c:a pcm_s16le -af "$LEVEL,$TRIM" "sdcard/callin-bumper.wav"; done
for s in static.*; do ffmpeg -nostdin -hide_banner -loglevel error -y -i "$s" -vn -ac 1 -ar 44100 -c:a pcm_s16le "sdcard/static.wav"; done
```

Static is converted but never leveled or trimmed.

### Convert a folder of new downloads

Run inside the folder. It converts only audio files, into a `converted` subfolder:

```bash
mkdir -p converted
find . -maxdepth 1 -type f ! -name '.*' \( -iname '*.mp3' -o -iname '*.m4a' -o -iname '*.wav' -o -iname '*.flac' -o -iname '*.aac' -o -iname '*.aiff' -o -iname '*.ogg' -o -iname '*.opus' -o -iname '*.webm' \) | while read -r f; do
  n=$(basename "$f")
  ffmpeg -nostdin -hide_banner -loglevel error -y -i "$f" -vn -ac 1 -ar 44100 -c:a pcm_s16le -af "loudnorm=I=-16:TP=-1.5:LRA=11,silenceremove=start_periods=1:start_duration=0.05:start_threshold=-60dB:start_silence=0.1" "converted/${n%.*}.wav"
done
```

### Convert one file

```bash
ffmpeg -nostdin -hide_banner -loglevel error -y -i "name.mp3" -vn -ac 1 -ar 44100 -c:a pcm_s16le -af "loudnorm=I=-16:TP=-1.5:LRA=11,silenceremove=start_periods=1:start_duration=0.05:start_threshold=-60dB:start_silence=0.1" "name.wav"
```

To fix an existing WAV in place, make a fixed copy and then swap it in (ffmpeg can't overwrite the file it's reading):

```bash
ffmpeg -nostdin -hide_banner -loglevel error -y -i name.wav -vn -ac 1 -ar 44100 -c:a pcm_s16le -af loudnorm=I=-16:TP=-1.5:LRA=11 name-fixed.wav && mv name-fixed.wav name.wav
```

### Check that every file is the right format

Run this from the folder holding `songs`, `callins` and so on. It lists only files that **won't** play:

```bash
for f in songs/*.wav callins/*.wav dedications/*.wav bumpers/*.wav; do r=$(ffprobe -v error -select_streams a:0 -show_entries stream=codec_name,sample_rate,channels -show_entries format=duration -of csv=p=0 "$f" | tr '\n' ' '); case "$r" in *pcm_s16le,44100,1*) ;; *) echo "PROBLEM: $f -> $r";; esac; done
```

Also look for files with a duration near 0. A call-in that's empty, or in the wrong format, is skipped: the radio goes straight to its dedication, or to the next song.

---

## Software setup and uploading

### One-time setup

1. Install **Arduino IDE 2**.
2. In **Settings → Additional boards manager URLs**, add:
   `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`
3. In **Boards Manager**, install **esp32 by Espressif Systems** (3.x or newer; built and tested with 4.0.0). No other libraries are needed.

### Tools settings

| Setting | Value |
|---|---|
| Board | **ESP32S3 Dev Module** |
| USB CDC On Boot | **Enabled** (otherwise Serial Monitor shows nothing) |
| CPU Frequency | **240MHz** |
| Flash Size | **8MB** |
| PSRAM | **OPI PSRAM** |
| USB Mode | **USB-OTG (TinyUSB)** for USB drive mode, or "Hardware CDC and JTAG" without it |
| Upload Mode | **USB-OTG CDC (TinyUSB)** to match, or "UART0 / Hardware CDC" with Hardware CDC |

The sketch folder `Christmas26` holds three files: `Christmas26.ino` (a pointer only), `config.h` (build settings) and `radio.cpp` (the radio).

### Uploading

1. Unplug the charger. **Never connect the computer and a charger at the same time.**
2. Connect the computer to the Zero's USB-C port, and pick the **usbmodem** port under **Tools → Port**.
3. Click **Upload**. In TinyUSB mode the IDE resets the board into upload mode by itself.
4. When it's done, unplug and replug (or tap **RESET**) if it doesn't restart on its own.

**If it can't connect** ("No serial data received", or "port doesn't exist"):
1. Close Serial Monitor.
2. Hold **BOOT**, plug in, then release.
3. Pick the usbmodem port that's listed **now**. The name changes in upload mode.
4. Upload, then tap RESET.

You need this BOOT method for a brand-new board, and whenever you switch USB modes.

"Hard resetting via RTS pin…" at the end means the upload **finished**. Just reset the board.

---

## Configuration

### config.h

| Setting | Default | Meaning |
|---|---|---|
| `BUILD_STAGE` | `3` | **1** = audio, volume/power knob and tuning dial. **2** = adds the call-in button. **3** = adds the light strings and fire (the finished ornament). |
| `TEST_NO_KNOBS` | `0` | **1** = bench test with only the Zero, amp and SD card wired: no click switch needed, and a fixed volume. |
| `TEST_VOLUME` | `0.25` | The fixed volume (0–1) while `TEST_NO_KNOBS` is 1. |

### radio.cpp tunables (near the top)

These are the values in this version of the firmware.

**Audio and static**

| Setting | Default | Meaning |
|---|---|---|
| `FADE_MS` | 400 | Crossfade length, in milliseconds |
| `STATIC_MIN_MS` / `STATIC_MAX_MS` | 300 / 2000 | Random length of static between songs |
| `STATIC_GAIN` | 0.6 | Static loudness compared to tracks |
| `BOOT_STATIC_MS` | 800 | Static swell at power-on |
| `RESUME_REWIND_MS` | 2000 | How far back an interrupted song resumes |
| `HISTORY_MAX` | 200 | How many tracks the dial can go back |
| `BUMPER_EVERY` | 5 | Songs between bumpers |

**Tuning dial**

| Setting | Default | Meaning |
|---|---|---|
| `ENC_COUNTS_PER_DETENT` | 4 | Use 2 if one click moves two tracks, or 4 if it needs two clicks per track |
| `ENC_DIRECTION` | -1 | Flip to 1 if the dial works backwards |
| `MOMENTUM_MIN_RATE` | 8 | Clicks per second a flick needs before it coasts |
| `MOMENTUM_CARRY` | 0.6 | Coasting starts at this share of the flick's speed (lower = coasts less) |
| `MOMENTUM_DECAY` | 0.8 | Each coasting click is this much slower than the last (lower = stops sooner) |
| `MOMENTUM_STOP` | 3 | Coasting stops below this many clicks per second |
| `DIAL_SETTLE_MS` | 200 | Static continues until the dial has been still this long |

**Volume**

| Setting | Default | Meaning |
|---|---|---|
| `VOLUME_CURVE` | 2.5 | Makes a linear (B) pot feel natural. Use 1.0 for an audio (A) pot. |
| `VOLUME_MAX` | 1.0 | Volume at full knob |
| `VOLUME_DEADBAND` | 0.012 | How far the knob must move to change the volume (stops jitter) |

**Lights** (brightness values are perceptual, from 0 to 1)

| Setting | Default | Meaning |
|---|---|---|
| `LED_MAX` | 1.0 | Overall cap for everything on the strings |
| `LED_MUSIC_MAX` | 0.35 | Cap during songs, call-ins and bumpers |
| `LED_STATIC_MAX` | 0.5 | Cap for the static crackle (a bit brighter than the music) |
| `LED_OTHER` | 0.35 | During songs, the dimmer string's share |
| `LED_FLOOR` | 0.18 | Glow for very soft passages |
| `LED_IDLE` | 0.10 | Glow between tracks and in silence |
| `LED_QUIET_DB` / `LED_SILENCE_DB` | -50 / -60 | What counts as soft, and as silence |
| `LED_ATTACK_MS` / `LED_RELEASE_MS` | 10 / 200 | How fast the lights rise and fall |
| `LED_SWAP_MS` | 2400 | How long red and green take to trade places |
| `PWM_FREQ` | 20000 | Dimming frequency, set above hearing so the strings don't whine |

**Fire glow**

| Setting | Default | Meaning |
|---|---|---|
| `FIRE_BASE` | 0.55 | Average brightness |
| `FIRE_FLICKER` | 0.30 | How far each flicker swings |
| `FIRE_FLARE_ODDS` | 60 | About 1 in this many flickers is a flare-up (higher = rarer) |
| `FIRE_SMOOTH` | 0.25 | Lower = lazier flames, higher = sharper |

The fire's **color** is set by its resistors. If it's too yellow, raise green to 2.2k. If it's too red, lower green to 470Ω.

**SD card speed:** the main `SD.begin` uses **20MHz**. If a board reports "SD card not found", lower it to 10000000, then 4000000.

---

## USB drive mode

This shares the SD card with a computer over the ornament's USB-C port, with no need to remove the card.

**It only exists in firmware uploaded with Tools → USB Mode: "USB-OTG (TinyUSB)"** (and Upload Mode "USB-OTG CDC (TinyUSB)"). Firmware built with "Hardware CDC and JTAG" leaves drive mode out, so holding the button just starts the radio normally. After switching modes, upload once with the BOOT method (see Uploading).

1. Connect the ornament's USB-C to a **computer** (not a charger).
2. **Hold the call-in button and click the knob on**, or plug in with the knob already on while holding the button. Keep holding for a second.
3. The card appears as a drive. The **green string glows steady** while in drive mode.
4. Copy files in or out. Use files already converted on the computer.
5. **Eject the drive** before anything else. The green light goes out.
6. Click the knob **off, then on** to go back to the radio.

Notes:
- **It's slow:** expect around 30 seconds to a minute per song. Drive mode runs the card at 20MHz and falls back to 4MHz by itself if the card doesn't like it.
- **Always eject before clicking off.** Switching off mid-copy can corrupt the card.
- Keep the computer from **sleeping** during long copies. The screen turning off is fine. Running `caffeinate -i` in Terminal helps.
- The radio is silent while in drive mode.

---

## Serial Monitor and error signals

Open **Serial Monitor at 115200** with the computer connected, then tap RESET. At startup it prints:

```
Christmas26, build stage 3
41 songs, 7 call-ins (6 with a dedication), 2 bumpers, callin-bumper found
```

| Message | Meaning |
|---|---|
| `Bench test: no knobs needed…` | `TEST_NO_KNOBS` is 1 |
| `Skipping NAME (needs 44.1kHz mono 16-bit PCM WAV)` | Wrong format. Re-convert it. |
| `Not a WAV: NAME` | It's another file type with a .wav name |
| `Can't open NAME` | A file name or card problem |
| `No /songs folder` (or another folder) | The folder is missing or misnamed |
| `No usable /static.wav, generating noise instead` | static.wav is missing or wrong, or PSRAM isn't set to OPI |
| `SD card not found` | See Troubleshooting |
| `USB drive mode needs Tools > USB Mode…` | The button was held at power-on, but the firmware was built without TinyUSB |

**Error blink:** if the radio can't start (no SD card, too many files, or an audio failure), the **red string blinks slowly**. The message repeats in Serial Monitor.

---

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| `SD card not found` | Wiring, power, or the card | Check continuity from each SD pin to its Zero pin (CS→10, DI→11, DO→13, CLK→12, GND, 5v). DI and DO are easily swapped. Reseat the card. Try a name-brand card. Lower the SD speed. |
| `f_mount failed: (13) no valid FAT volume` | Card format, or a card that doesn't support SPI mode well | Reformat with SD Card Formatter (FAT32/MBR). If that fails, use a different card. |
| Audio wobbles in time with the SD card's light | Weak power or ground. The board may be running on power leaking backward through the SD wires. | Measure the Zero's 5V pin against ground: it should read about 5V. Check every GND connection. Look for a split rail or a bad jumper. |
| Audio stutters a little | The card pauses during reads | Raise the SD speed (20MHz helps a lot). Reformat the card and copy the files back in one go. |
| Silent, but the lights respond | Volume reads zero, or the amp isn't powered | Measure GPIO1 while turning the knob: it should sweep 0 → 3.3V. Check amp Vin is about 5V, the amp's signal wires, and the speaker terminal. |
| Volume works backwards (loud near the click) | Knob end lugs swapped | Swap the two **outer** knob wires |
| Turning the knob does nothing | `TEST_NO_KNOBS` is still 1 | Set it to 0 and upload |
| Nothing happens at power-on | The switch wires aren't on GPIO3 and ground | Check them. The board waits until the switch closes. |
| A light string stays fully on, ignoring the music | Its − side is grounded directly, or C is shorted to ground | The − side goes to C. C to ground should read OL. |
| A string or the fire stays dark | No drive signal reaching the transistor | Jumper C to ground: if it lights, recheck the 330Ω (board pin → center leg should read about 330) and the 10k (center leg → ground about 10k). If it stays dark, check the light's wiring and polarity. |
| RGB LEDs won't light | The LEDs are the other type (common anode), or a joint is open | Test with the long leg to ground and 220Ω from 5V to the red leg. If dark, swap: long leg to 5V and the resistor to ground. |
| Call-in button plays a song instead | That call-in file is broken or the wrong format | Run the format check. Re-convert or delete the bad file. |
| A call-in never plays, but its dedication does | The call-in file is empty or the wrong format | Same as above |
| Holding the button at power-on doesn't start drive mode (no steady green, no drive on the computer) | Firmware was uploaded with USB Mode "Hardware CDC and JTAG" | Set USB Mode to "USB-OTG (TinyUSB)" and Upload Mode to "USB-OTG CDC (TinyUSB)", then upload with the BOOT method. Serial Monitor confirms it with "USB drive mode needs Tools > USB Mode…". Also make sure it's plugged into a computer. |
| Dial goes the wrong way, or skips two per click | Encoder settings | `ENC_DIRECTION`, `ENC_COUNTS_PER_DETENT` |
| Meter shows OL when checking a joint | The probe isn't on bare metal, or the joint is open | Probe the bare wire or leg itself. Fairy-light wire is coated, so sand or tin it first. |
| `dquote>` in Terminal | Curly quotes from copying | Ctrl+C, then paste again directly |

**Meter tips:**
- Use **continuity (beep)** for plain wires and joints, and **Ω** to check through a resistor. Continuity won't beep through 220Ω.
- Use **DC V**, not mV, for voltages.
- Measuring resistance across a transistor's legs can give misleading low readings, because its junctions act like diodes.

---

## How the code works

- **`config.h`:** build stage and bench-test switches.
- **`radio.cpp`:** everything else. It has these parts:
  - **Startup:** waits for the knob's click, checks the call-in button for USB drive mode, mounts the SD card, scans the folders, loads `static.wav` into PSRAM, restores the saved shuffle, and starts the audio task.
  - **Audio task (core 0):** reads up to two WAV streams plus the static sample, mixes them in 256-sample blocks, and handles fades, static holds, natural track endings, dial and button requests, and dedications. It applies the volume (with a short glide, so steps don't click) and writes to the I2S amp. It also measures each block's loudness for the lights.
  - **Main loop (core 1):** polls the dial (with momentum), the button, the volume knob (smoothed, with a deadband) and the click switch. It updates the strings' brightness every 10ms, and runs the fire flicker.
  - **Playlist:**
    - A **round** is a shuffled list of every song, with evenly spaced **call-in slots**. Call-in slot *j* comes after song ⌈(j+1)·S/C⌉.
    - Each slot plays the next call-in from a **shared rotation**, which the button also draws from.
    - After power-on or any call-in, a due slot waits until a full gap of songs has passed. It does this by pulling the next song forward.
  - **History:** the dial moves through a history of what played this session. Going back past it reaches what played earlier in the round, and past the start of the round, it reshuffles the unplayed rest.
  - **Saved state:** the round, its position, the call-in rotation and the last song and call-in are saved to the board's flash (Preferences namespace `radio`, key `st3`) after every new track, as one all-or-nothing write. Entries are stored **by file-name hash**, which is how added and removed files fit into a round in progress.
  - **USB drive mode:** exposes the card's raw sectors as a USB mass-storage device (TinyUSB MSC) when the button is held at power-on.

---

## Adding and removing songs

1. Convert new files with one of the commands above.
2. Copy them to the right folder, either with USB drive mode or by moving the card to the computer.
3. For a new call-in with a song, give the song the **same file name** in `dedications`.
4. Power on and check Serial Monitor's counts.

The current round continues. New songs are mixed into the part still to come, and removed songs drop out. Call-in spacing adjusts automatically to the number of songs and call-ins. The card holds roughly **1,400 songs** at about 5MB per minute.

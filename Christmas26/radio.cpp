/*
  Christmas26 (Pocket Radio Ornament)
  Waveshare ESP32-S3-Zero (N8R8) + Adafruit ADA254 microSD breakout + MAX98357A amp
  + KY-040 encoder + switched pot + a red and a green USB fairy-light string

  Arduino IDE setup
    Boards Manager: "esp32" by Espressif Systems, version 3.x or newer
    Board: ESP32S3 Dev Module
    Tools > PSRAM: "OPI PSRAM"  (if Serial says it generated noise instead of
                                 loading static.wav, try "QSPI PSRAM")
    Tools > Flash Size: 8MB
    Tools > USB CDC On Boot: Enabled  (so Serial Monitor works over USB)
    To upload: hold BOOT while plugging in the USB cable.

  SD card (FAT32, 32GB or smaller)
    /songs          your songs
    /callins        call-in clips
    /bumpers        station bumpers: bumper1.wav plays at power-on, then they alternate every 5 songs
    /dedications    a song for a call-in: give it the same file name as its call-in
    callin-bumper.wav  plays just before each call-in that comes up in the shuffle
                       (not before call-ins from the button)
    static.wav      about 8 seconds of radio static
  Every file: WAV, 44.1 kHz, mono, 16-bit PCM.

  What it does
    - Songs play in shuffled order with no repeats until all have played.
    - Call-ins are spaced evenly through each pass of the songs.
    - Turning the dial forward/back crossfades into static (random 0.3-2 s,
      random start point, looping) and then into the next/previous track.
      A fast flick keeps coasting for a moment after you let go, and the static
      lasts as long as the dial is moving.
    - At power-on bumper1 always plays first; after every 5 songs the next
      bumper plays (bumper2, then bumper1 again, and so on).
    - When a call-in with a matching file in /dedications ends, its song starts
      right away. After a dedication song the radio goes on to the next track; a
      button call-in without one returns to the song it interrupted.
    - Static plays only between two songs, or when the dial is turned or the
      call-in button pressed. Bumpers, call-ins and dedications cut straight in.
*/

#include "config.h"

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <ESP_I2S.h>
#include <vector>
#include <algorithm>
#include <atomic>
#include <math.h>

// USB drive mode needs Tools > USB Mode: "USB-OTG (TinyUSB)". In the other
// USB mode the radio still works; only drive mode is left out.
#if defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE == 0
#include "USB.h"
#include "USBMSC.h"
#define HAS_USB_DRIVE 1
#else
#define HAS_USB_DRIVE 0
#endif

// ---------------- Pins (GPIO numbers as printed on the ESP32-S3-Zero) ----------------
// Avoids GPIO0/3/45/46 (boot straps), 19/20 (USB) and 21 (the onboard RGB LED).
#define PIN_VOLUME    1   // volume pot wiper (analog)
#define PIN_I2S_BCLK  2   // amp BCLK
#define PIN_I2S_LRC   4   // amp LRC
#define PIN_I2S_DIN   5   // amp DIN
#define PIN_ENC_A     6   // encoder CLK
#define PIN_ENC_B     7   // encoder DT
#define PIN_CALLIN    8   // call-in button (other leg to GND)
#define PIN_RED       9   // red string's NPN transistor, through a 330 ohm resistor
#define PIN_GREEN     44  // green string's NPN transistor (pin labeled RX), through 330 ohm
#define PIN_FIRE      43  // house fire-glow NPN transistor (pin labeled TX), through 330 ohm
#define PIN_SD_CS     10  // microSD breakout CS
#define PIN_SD_MOSI   11  // microSD breakout SI
#define PIN_SD_SCK    12  // microSD breakout CLK
#define PIN_SD_MISO   13  // microSD breakout SO
#define PIN_POWER     3   // volume knob's click switch (other wire to GND); closed = on

// ---------------- Tunables ----------------
const int   SAMPLE_RATE      = 44100;
const int   BLOCK            = 256;     // samples per audio block (~5.8 ms)
const int   FADE_MS          = 400;     // length of each crossfade
const int   STATIC_MIN_MS    = 300;
const int   STATIC_MAX_MS    = 2000;
const float STATIC_GAIN      = 0.6f;    // static loudness relative to tracks
const int   BOOT_STATIC_MS   = 800;     // static swell when it powers on
const int   RESUME_REWIND_MS = 2000;    // back up a little when returning to an interrupted song
const int   HISTORY_MAX      = 200;     // how far back the dial can go

const int   ENC_COUNTS_PER_DETENT = 4;  // try 2 if one click moves two tracks
const int   ENC_DIRECTION         = -1; // set to -1 if the dial feels backwards

const float MOMENTUM_MIN_RATE = 8.0f;   // clicks/sec a flick needs before it coasts
const float MOMENTUM_CARRY    = 0.6f;   // coasting starts at this share of the flick's speed
const float MOMENTUM_DECAY    = 0.8f;   // each coasting click is this much slower than the last
const float MOMENTUM_STOP     = 3.0f;   // coasting stops below this many clicks/sec
const int   DIAL_SETTLE_MS    = 200;    // static keeps going until the dial has been still this long

const int   BUMPER_EVERY = 5;           // songs between bumpers (call-ins don't count)

const float VOLUME_CURVE = 2.5f;        // linear (B) pot: 2-3 feels natural. Audio (A) pot: 1.0
const float VOLUME_MAX   = 1.0f;
const float VOLUME_DEADBAND = 0.012f;  // the knob must move this much (share of a full turn) to change volume

const int   PWM_FREQ       = 20000;     // above hearing, so the strings don't whine
const int   PWM_BITS       = 10;
const float LED_MAX        = 1.0f;      // overall brightness limit (0-1)
const float LED_MUSIC_MAX  = 0.35f;      // brightness cap for songs, call-ins and bumpers (static unaffected)
const float LED_STATIC_MAX = 0.5f;      // brightness cap for the static crackle
const float LED_OTHER      = 0.35f;     // during songs, the dimmer string's share
const float LED_QUIET_DB   = -50.0f;    // this level and below = floor brightness
const float LED_SILENCE_DB = -60.0f;    // below this = idle glow
const float LED_FLOOR      = 0.18f;     // perceived brightness for very soft passages
const float LED_IDLE       = 0.10f;     // between tracks and in silence
const float LED_GAMMA      = 2.2f;
const float LED_ATTACK_MS  = 10.0f;
const float LED_RELEASE_MS = 120.0f;    // how fast the lights drop after a beat (lower = punchier)
// Auto-range: the lights follow the music relative to its recent average loudness,
// so loud songs pulse as clearly as quiet ones.
const float LED_ADAPT      = 0.8f;      // 0 = fixed range (old behaviour), 1 = fully auto-ranged
const float LED_AVG_MS     = 2500.0f;   // how long the "recent average" looks back
const float LED_BELOW_DB   = 10.0f;     // this far under the average = dimmest
const float LED_ABOVE_DB   = 6.0f;      // this far over the average = brightest
const int   LED_FRAME_MS   = 10;
const int   LED_SWAP_MS    = 2400;      // how long red and green take to trade places

// Fire glow inside the house (stage 3). Its color is set by the resistors on the
// RGB LEDs; these only shape the flicker.
const float FIRE_BASE      = 0.55f;     // average brightness (0-1)
const float FIRE_FLICKER   = 0.30f;     // how far each flicker swings up or down
const int   FIRE_FLARE_ODDS = 60;       // about 1 in this many flickers is a flare-up
const float FIRE_SMOOTH    = 0.25f;     // 0-1: lower = lazier flames, higher = sharper

// ---------------- Shared state ----------------
enum Phase { PLAYING, FADE_OUT, STATIC_HOLD, FADE_IN };

std::atomic<float> gLevelRms{0.0f};     // loudness of the mix, before volume
std::atomic<float> gVolume{0.0f};
std::atomic<bool> gOff{false};
std::atomic<int>   gPhase{STATIC_HOLD};
std::atomic<bool>  gCallinPlaying{false};
std::atomic<uint32_t> gDialBusyUntil{0};  // millis() until which the dial counts as moving

I2SClass i2s;
Preferences prefs;

// Library ids: 0..S-1 songs, then call-ins, then bumpers, then dedication songs
std::vector<String> songs, callins, bumpers, dedications;
std::vector<int> dedicationOf;   // per call-in: index into dedications, or -1
bool libraryEmpty = true;
uint32_t librarySig = 0;

static int  numSongs()        { return (int)songs.size(); }
static int  numCallins()      { return (int)callins.size(); }
static bool isCallinId(int id){ return id >= numSongs() && id < numSongs() + numCallins(); }
static int  bumperBase()      { return numSongs() + numCallins(); }
static int  dedicationBase()  { return bumperBase() + (int)bumpers.size(); }
static bool isBumperId(int id){ return id >= bumperBase() && id < dedicationBase(); }
static bool isDedicationId(int id) { return id >= dedicationBase() && id < dedicationBase() + (int)dedications.size(); }
bool hasCallinBumper = false;   // is /callin-bumper.wav on the card?
static int  callinBumperId()  { return dedicationBase() + (int)dedications.size(); }
static bool isCallinBumperId(int id) { return hasCallinBumper && id == callinBumperId(); }
static int  dedicationFor(int id) {   // the dedication song id for a call-in, or -1
  if (!isCallinId(id)) return -1;
  int d = dedicationOf[id - numSongs()];
  return d < 0 ? -1 : dedicationBase() + d;
}
static String pathOf(int id) {
  if (isCallinBumperId(id)) return "/callin-bumper.wav";
  if (isDedicationId(id)) return "/dedications/" + dedications[id - dedicationBase()];
  if (isBumperId(id)) return "/bumpers/" + bumpers[id - bumperBase()];
  return isCallinId(id) ? "/callins/" + callins[id - numSongs()] : "/songs/" + songs[id];
}

// ---------------- Input requests (from loop to audio task) ----------------
portMUX_TYPE reqMux = portMUX_INITIALIZER_UNLOCKED;
int reqSteps = 0;     // net dial clicks
int reqCallins = 0;   // call-in button presses
// The most recent kind of input wins.

uint32_t lastPressAt = 0;
const uint32_t PRESS_GUARD_MS = 1500;   // dial clicks this soon after a press are ignored

static void requestSteps(int s) {
  if (lastPressAt && millis() - lastPressAt < PRESS_GUARD_MS) return;   // a bumped dial doesn't cancel the call-in
  portENTER_CRITICAL(&reqMux); reqCallins = 0; reqSteps += s; portEXIT_CRITICAL(&reqMux);
}
static void requestCallin() {
  lastPressAt = millis(); if (!lastPressAt) lastPressAt = 1;
  portENTER_CRITICAL(&reqMux); reqSteps = 0; reqCallins = 1; portEXIT_CRITICAL(&reqMux);   // extra presses don't skip call-ins
}
static bool hasRequest() {
  portENTER_CRITICAL(&reqMux); bool r = reqSteps != 0 || reqCallins > 0; portEXIT_CRITICAL(&reqMux);
  return r;
}
static void takeRequest(int &s, int &c) {
  portENTER_CRITICAL(&reqMux); s = reqSteps; c = reqCallins; reqSteps = 0; reqCallins = 0; portEXIT_CRITICAL(&reqMux);
}

// ---------------- Playlists ----------------
std::vector<uint16_t> seq;    // current pass: songs with call-ins spread through
int seqPos = 0;
std::vector<uint16_t> cbag;   // call-in rotation, shared by the schedule and the button
int cbagPos = 0;
int lastSong = -1, lastBtnCallin = -1;
const uint16_t CALLIN_SLOT = 0xFFFF;   // a spot in the pass where the next call-in from the rotation goes
int bootSeqPos = 0;  // where this pass stood at power-on (0 once a new pass starts)
int olderPos = -2;   // next position back in the pass when rewinding past this session (-2 = not yet)
std::vector<uint16_t> hist;   // what the dial has played, for going back
int cursor = -1;

static void shuffleVec(std::vector<uint16_t> &v) {
  for (int i = (int)v.size() - 1; i > 0; i--) std::swap(v[i], v[esp_random() % (i + 1)]);
}

// The shuffle is saved by file name (a short hash of each name), not by position in the
// folder, so adding or removing files keeps the round going: songs already played this
// round stay played, new songs join the part still to come, and deleted ones drop out.
std::vector<uint32_t> songHash, callinHash;

static uint32_t nameHash(const String &s) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < s.length(); i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
  return h ? h : 1;   // 0 marks a call-in slot
}

static void saveState() {
  std::vector<uint32_t> b;
  b.reserve(8 + seq.size() + cbag.size());
  b.push_back(3);                                  // format version
  b.push_back((uint32_t)seqPos);
  b.push_back((uint32_t)seq.size());
  for (auto id : seq) b.push_back(id == CALLIN_SLOT ? 0 : songHash[id]);
  b.push_back((uint32_t)cbagPos);
  b.push_back((uint32_t)cbag.size());
  for (auto id : cbag) b.push_back(callinHash[id - numSongs()]);
  b.push_back(lastSong >= 0 && lastSong < numSongs() ? songHash[lastSong] : 0);
  b.push_back(isCallinId(lastBtnCallin) ? callinHash[lastBtnCallin - numSongs()] : 0);
  prefs.putBytes("st3", b.data(), b.size() * sizeof(uint32_t));   // one write, so it's all-or-nothing
}

static int findSong(uint32_t h) {
  for (int i = 0; i < numSongs(); i++) if (songHash[i] == h) return i;
  return -1;
}
static int findCallin(uint32_t h) {
  for (int j = 0; j < numCallins(); j++) if (callinHash[j] == h) return numSongs() + j;
  return -1;
}

static void loadState() {
  seq.clear(); cbag.clear(); seqPos = 0; cbagPos = 0; lastSong = -1; lastBtnCallin = -1;
  size_t n = prefs.isKey("st3") ? prefs.getBytesLength("st3") : 0;
  if (n < 3 * sizeof(uint32_t) || n % sizeof(uint32_t)) return;
  std::vector<uint32_t> b(n / sizeof(uint32_t));
  prefs.getBytes("st3", b.data(), n);
  size_t k = 0;
  auto next = [&](uint32_t &v) { if (k >= b.size()) return false; v = b[k++]; return true; };
  uint32_t ver, pos, cnt, h;
  if (!next(ver) || ver != 3 || !next(pos) || !next(cnt)) return;

  // This round's order: keep what still exists, in order
  int S = numSongs(), C = numCallins();
  std::vector<bool> inPass(S, false);
  int newPos = 0;
  for (uint32_t i = 0; i < cnt; i++) {
    if (!next(h)) { seq.clear(); seqPos = 0; return; }
    int id = (h == 0) ? (int)CALLIN_SLOT : findSong(h);
    if (id < 0) continue;                              // file was removed
    if (id != CALLIN_SLOT) { if (inPass[id]) continue; inPass[id] = true; }
    seq.push_back((uint16_t)id);
    if (i < pos) newPos++;
  }
  seqPos = newPos;
  if (C == 0) seq.erase(std::remove(seq.begin() + seqPos, seq.end(), CALLIN_SLOT), seq.end());
  // Songs added since: put them somewhere in the part of this round still to come
  for (int i = 0; i < S; i++) {
    if (inPass[i]) continue;
    int span = (int)seq.size() - seqPos;
    seq.insert(seq.begin() + seqPos + (int)(esp_random() % (uint32_t)(span + 1)), (uint16_t)i);
  }

  // Call-in rotation, the same way
  uint32_t cpos, ccnt;
  std::vector<bool> inBag(C, false);
  if (next(cpos) && next(ccnt)) {
    int newC = 0;
    for (uint32_t i = 0; i < ccnt; i++) {
      if (!next(h)) break;
      int id = findCallin(h);
      if (id < 0 || inBag[id - S]) continue;
      inBag[id - S] = true;
      cbag.push_back((uint16_t)id);
      if (i < cpos) newC++;
    }
    cbagPos = newC;
  }
  if (!cbag.empty()) {   // call-ins added since: into the part of the rotation still to come
    for (int j = 0; j < C; j++) {
      if (inBag[j]) continue;
      int span = (int)cbag.size() - cbagPos;
      cbag.insert(cbag.begin() + cbagPos + (int)(esp_random() % (uint32_t)(span + 1)), (uint16_t)(S + j));
    }
  }
  if (next(h)) lastSong = findSong(h);
  if (next(h)) lastBtnCallin = findCallin(h);
}


// One pass: every song once, shuffled, with call-ins spread evenly.
// Call-in slot j goes after song ceil((j+1)*S/C); each slot plays the next call-in from the rotation.
static void buildPass() {
  int S = numSongs(), C = numCallins();
  std::vector<uint16_t> s;
  for (int i = 0; i < S; i++) s.push_back(i);
  shuffleVec(s);
  if (S > 1 && s[0] == lastSong) std::swap(s[0], s[1 + esp_random() % (S - 1)]);  // no repeat across passes
  seq.clear();
  int ci = 0;
  for (int k = 1; k <= S; k++) {
    seq.push_back(s[k - 1]);
    // call-in j goes after song ceil((j+1)*S/C): evenly spaced, and the first gap is never short
    while (ci < C && ((long)(ci + 1) * S + C - 1) / C <= k) { seq.push_back(CALLIN_SLOT); ci++; }
  }
  if (S == 0) seq.assign(C, CALLIN_SLOT);
  seqPos = 0;
  bootSeqPos = 0; olderPos = -2;   // nothing older in a brand-new pass
}

int songsSinceCallin = 0;   // songs since power-on or the last call-in of any kind

// Songs between call-ins (rounded up)
static int callinGap() {
  int S = numSongs(), C = numCallins();
  return C > 0 ? (S + C - 1) / C : 0;
}

static int nextCallin();

// A fresh random order for the rest of this round; what has played stays played.
static void reshuffleRest() {
  std::vector<uint16_t> rest;
  for (int i = seqPos; i < (int)seq.size(); i++) if (seq[i] != CALLIN_SLOT) rest.push_back(seq[i]);
  if (rest.empty()) { buildPass(); return; }
  shuffleVec(rest);
  int r = 0;
  for (int i = seqPos; i < (int)seq.size(); i++) if (seq[i] != CALLIN_SLOT) seq[i] = rest[r++];
}

static int nextFromSequence() {
  if (libraryEmpty) return -1;
  if (seqPos >= (int)seq.size()) buildPass();
  // After power-on or any call-in (including the button), hold shuffle call-ins until a
  // full gap of songs has played:
  // pull the next song forward ahead of the call-in (or start a new pass if none is left).
  if (seq[seqPos] == CALLIN_SLOT && songsSinceCallin < callinGap() && numSongs() > 0) {
    int j = seqPos + 1;
    while (j < (int)seq.size() && seq[j] == CALLIN_SLOT) j++;
    if (j < (int)seq.size()) std::rotate(seq.begin() + seqPos, seq.begin() + j, seq.begin() + j + 1);
    else buildPass();
  }
  int id = seq[seqPos++];
  if (id == CALLIN_SLOT) id = nextCallin();   // the next call-in from the shared rotation
  if (isCallinId(id)) songsSinceCallin = 0;
  else { lastSong = id; songsSinceCallin++; }
  saveState();
  return id;
}

// Next call-in from the rotation. Every call-in plays once, whether from the
// schedule or the button, before the rotation reshuffles.
static int nextCallin() {
  int S = numSongs(), C = numCallins();
  if (C == 0) return -1;
  if (cbagPos >= (int)cbag.size()) {
    // New round. The call-ins heard most recently (the last half of the old round) can't
    // come up in the first half of the new one, so nothing repeats soon after it played.
    std::vector<uint16_t> old = cbag;
    int g = C / 2;
    std::vector<bool> recent(C, false);
    if ((int)old.size() == C)
      for (int i = C - g; i < C; i++) recent[old[i] - S] = true;
    else if (isCallinId(lastBtnCallin))
      recent[lastBtnCallin - S] = true;          // no saved round: at least avoid the last one
    std::vector<uint16_t> fresh, rest;
    for (int j = 0; j < C; j++) (recent[j] ? rest : fresh).push_back(S + j);
    shuffleVec(fresh);
    int front = std::min(g, (int)fresh.size());
    cbag.assign(fresh.begin(), fresh.begin() + front);
    rest.insert(rest.end(), fresh.begin() + front, fresh.end());
    shuffleVec(rest);
    cbag.insert(cbag.end(), rest.begin(), rest.end());
    cbagPos = 0;
  }
  int id = cbag[cbagPos++];
  lastBtnCallin = id;
  saveState();
  return id;
}

// Bumpers: bumper1 first, then the next one in turn every BUMPER_EVERY songs.
int songsUntilBumper = 0;   // 0 at power-on, so the first new track is a bumper
int nextBumperIdx = -1;

static int takeBumper() {
  int B = (int)bumpers.size();
  if (nextBumperIdx < 0) {             // first time: start with bumper1
    nextBumperIdx = 0;
    for (int k = 0; k < B; k++) {
      String n = bumpers[k]; n.toLowerCase();
      if (n.startsWith("bumper1.")) { nextBumperIdx = k; break; }
    }
  }
  int id = bumperBase() + nextBumperIdx;
  nextBumperIdx = (nextBumperIdx + 1) % B;
  songsUntilBumper = BUMPER_EVERY;
  return id;
}

// Move through the dial's history; past the newest entry, pull from the sequence.
int queuedId = -1;   // a call-in waiting to play right after its callin-bumper

// Rewinding past the oldest track heard this session: keep going back through what
// played earlier in this pass (before power-on). Past the pass's start, a fresh shuffle starts.
// Returns -1 at the start of the pass (nothing older that has already played).
static int olderItem() {
  if (libraryEmpty || seq.empty()) return -1;
  if (olderPos == -2) olderPos = bootSeqPos - 1;
  while (olderPos >= 0 && olderPos < (int)seq.size() && seq[olderPos] == CALLIN_SLOT) olderPos--;
  if (olderPos < 0 || olderPos >= (int)seq.size()) return -1;
  return seq[olderPos--];
}

static int stepHistory(int steps) {
  while (steps > 0) {
    if (cursor < (int)hist.size() - 1) cursor++;
    else {
      int id;
      if (queuedId >= 0) { id = queuedId; queuedId = -1; }
      else if (!bumpers.empty() && songsUntilBumper <= 0) id = takeBumper();
      else {
        id = nextFromSequence();
        if (id < 0) return -1;
        if (!isCallinId(id)) songsUntilBumper--;
        else if (hasCallinBumper) { queuedId = id; id = callinBumperId(); }   // callin-bumper first
      }
      hist.push_back(id);
      if ((int)hist.size() > HISTORY_MAX) hist.erase(hist.begin());
      cursor = (int)hist.size() - 1;
    }
    steps--;
  }
  while (steps < 0) {
    if (cursor > 0) cursor--;
    else {
      int id = olderItem();
      if (id < 0) {
        // Back past the start of the round: deal a fresh random order of the songs that
        // haven't played yet this round, and start it (nothing repeats early)
        reshuffleRest();
        hist.clear(); cursor = -1; queuedId = -1;
        int first = nextFromSequence();
        if (first < 0) return -1;
        if (!isCallinId(first)) songsUntilBumper--;
        hist.push_back(first); cursor = 0;
        break;
      }
      hist.insert(hist.begin(), id);           // cursor stays at 0, on the new older track
      if ((int)hist.size() > HISTORY_MAX) hist.pop_back();
    }
    steps++;
  }
  return cursor >= 0 ? hist[cursor] : -1;
}

// ---------------- WAV files ----------------
struct Track { File f; uint32_t dataStart = 0, dataLen = 0, pos = 0; bool open = false; };

static uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t le16(const uint8_t *p) { return p[0] | (p[1] << 8); }

static void closeTrack(Track &t) { if (t.open) t.f.close(); t = Track(); }

static bool openWav(Track &t, const String &path, uint32_t startPos) {
  t = Track();
  t.f = SD.open(path);
  if (!t.f) { Serial.printf("Can't open %s\n", path.c_str()); return false; }
  uint8_t hdr[12];
  if (t.f.read(hdr, 12) != 12 || memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4)) {
    Serial.printf("Not a WAV: %s\n", path.c_str()); t.f.close(); return false;
  }
  bool fmtOk = false;
  uint8_t ch[8];
  while (t.f.read(ch, 8) == 8) {
    uint32_t sz = le32(ch + 4);
    if (!memcmp(ch, "fmt ", 4) && sz >= 16) {
      uint8_t fm[16];
      t.f.read(fm, 16);
      fmtOk = le16(fm) == 1 && le16(fm + 2) == 1 && le32(fm + 4) == (uint32_t)SAMPLE_RATE && le16(fm + 14) == 16;
      t.f.seek(t.f.position() + (sz - 16) + (sz & 1));
    } else if (!memcmp(ch, "data", 4)) {
      if (!fmtOk) break;
      t.dataStart = t.f.position();
      t.dataLen = sz & ~1u;
      if (startPos >= t.dataLen) startPos = 0;
      startPos &= ~1u;
      t.f.seek(t.dataStart + startPos);
      t.pos = startPos;
      t.open = true;
      return true;
    } else {
      t.f.seek(t.f.position() + sz + (sz & 1));
    }
  }
  Serial.printf("Skipping %s (needs 44.1kHz mono 16-bit PCM WAV)\n", path.c_str());
  t.f.close();
  t = Track();
  return false;
}

// Fills buf with n samples (zeros past the end). Returns samples actually read.
static int readTrack(Track &t, int16_t *buf, int n) {
  int got = 0;
  if (t.open) {
    uint32_t remain = (t.dataLen - t.pos) / 2;
    int want = (int)std::min<uint32_t>(n, remain);
    if (want > 0) got = t.f.read((uint8_t *)buf, want * 2) / 2;
    t.pos += got * 2;
  }
  for (int i = got; i < n; i++) buf[i] = 0;
  return got;
}

// ---------------- Static ----------------
int16_t *staticBuf = nullptr;
uint32_t staticLen = 0, staticPos = 0;

static void loadStatic() {
  Track t;
  if (openWav(t, "/static.wav", 0)) {
    staticBuf = (int16_t *)ps_malloc(t.dataLen);
    if (staticBuf) {
      uint32_t done = 0;
      while (done < t.dataLen) {
        int r = t.f.read((uint8_t *)staticBuf + done, std::min<uint32_t>(32768, t.dataLen - done));
        if (r <= 0) break;
        done += r;
      }
      staticLen = done / 2;
    }
    closeTrack(t);
  }
  if (staticLen < (uint32_t)SAMPLE_RATE / 10) {   // missing or unreadable: make 2 s of noise
    Serial.println("No usable /static.wav, generating noise instead (check PSRAM is set to OPI)");
    if (staticBuf) free(staticBuf);
    staticLen = SAMPLE_RATE * 2;
    staticBuf = (int16_t *)ps_malloc(staticLen * 2);
    if (!staticBuf) { staticLen = SAMPLE_RATE / 2; staticBuf = (int16_t *)malloc(staticLen * 2); }
    for (uint32_t i = 0; i < staticLen; i++) staticBuf[i] = (int16_t)((int32_t)(esp_random() & 0xFFFF) - 32768) / 4;
  }
}

static void readStatic(int16_t *buf, int n) {
  for (int i = 0; i < n; i++) {
    buf[i] = staticBuf[staticPos++];
    if (staticPos >= staticLen) staticPos = 0;   // loop back to the start
  }
}

// ---------------- Audio engine (runs on core 0) ----------------
const uint32_t FADE_SAMPLES = (uint32_t)SAMPLE_RATE * FADE_MS / 1000;

Track cur, nxt;
bool nxtReady = false;        // the next track was already picked when the last one ended
int  curId = -1, nxtId = -1;
bool curIsBtn = false, nxtIsBtn = false;   // played from the call-in button?
int  resumeId = -1;                         // song to return to after a button call-in
uint32_t resumePos = 0, curStopPos = 0;
Phase phase = STATIC_HOLD;
uint32_t phaseSamples = 0, phaseLen = 0;
bool warmup = true;

static uint32_t randomStaticSamples() {
  uint32_t ms = STATIC_MIN_MS + esp_random() % (STATIC_MAX_MS - STATIC_MIN_MS + 1);
  return (uint32_t)SAMPLE_RATE * ms / 1000;
}

static void beginTransition() {
  uint32_t rewind = (uint32_t)SAMPLE_RATE * RESUME_REWIND_MS / 1000 * 2;
  curStopPos = cur.pos > rewind ? cur.pos - rewind : 0;
  staticPos = esp_random() % staticLen;       // random point in the static sample
  phase = FADE_OUT; phaseSamples = 0; phaseLen = FADE_SAMPLES;
}

// Decide what plays next and open it into nxt.
static void chooseNext() {
  int s, c;
  takeRequest(s, c);
  for (int attempt = 0; attempt < 5 + numCallins(); attempt++) {
    int target = -1; uint32_t pos = 0; bool isBtn = false;
    if (c > 0 && numCallins() > 0 && attempt < numCallins()) {
      // Call-in button: remember the song we interrupted (unless already in a button call-in).
      // If a call-in file won't open, the next attempt tries another call-in, not a song.
      if (attempt == 0 && !curIsBtn && curId >= 0) { resumeId = curId; resumePos = curStopPos; }
      target = nextCallin();
      isBtn = true;
      songsSinceCallin = 0;   // the shuffle's next call-in waits a full gap after this one
    } else if (attempt == 0 && s != 0) {
      // Dial: back during a button call-in returns to the interrupted song
      if (curIsBtn && resumeId >= 0 && s < 0) {
        target = resumeId; pos = resumePos; s += 1;
        if (s < 0) { target = stepHistory(s); pos = 0; }
      } else if (curIsBtn && s < 0) {
        // back during a dedication song from the button: the interrupted song, from the top
        target = stepHistory(s + 1);
      } else {
        target = stepHistory(s);
      }
      resumeId = -1;
    } else if (attempt == 0 && dedicationFor(curId) >= 0) {
      // A call-in just ended: its dedication song starts right away
      target = dedicationFor(curId); isBtn = curIsBtn; resumeId = -1;
    } else if (attempt == 0 && curIsBtn && resumeId >= 0) {
      // Button call-in finished on its own: back to the interrupted song
      target = resumeId; pos = resumePos; resumeId = -1;
    } else {
      target = stepHistory(+1);
    }
    if (target < 0) return;
    if (openWav(nxt, pathOf(target), pos)) { nxtId = target; nxtIsBtn = isBtn; return; }
  }
}

float mix[BLOCK];   // the block being built

static bool isSongId(int id) { return id >= 0 && id < numSongs(); }

static void audioTask(void *) {
  static int16_t a[BLOCK], st[BLOCK], out[BLOCK];
  phase = STATIC_HOLD; phaseSamples = 0;
  phaseLen = (uint32_t)SAMPLE_RATE * BOOT_STATIC_MS / 1000;
  warmup = true;

  for (;;) {
    if (gOff) {                       // knob clicked off: send silence and don't advance
      memset(out, 0, sizeof(out));
      i2s.write((uint8_t *)out, sizeof(out));
      continue;
    }
    switch (phase) {
      case PLAYING: {
        int got = readTrack(cur, a, BLOCK);
        if (hasRequest()) {
          nxtReady = false;
          beginTransition();
        } else if (got < BLOCK) {
          // Finished on its own: pick what's next. Static only between two songs.
          int prevId = curId;
          chooseNext();
          if (!nxt.open) {
            beginTransition();
          } else if ((isSongId(prevId) || isDedicationId(prevId)) && isSongId(nxtId)) {
            nxtReady = true;
            beginTransition();
          } else {
            // Straight cut, no static: into or out of a bumper, call-in or dedication
            closeTrack(cur);
            cur = nxt; nxt = Track();
            curId = nxtId; curIsBtn = nxtIsBtn;
            gCallinPlaying = isCallinId(curId) || isBumperId(curId) || isCallinBumperId(curId);
            readTrack(cur, a + got, BLOCK - got);   // fill the rest of this block from the new track
          }
        }
        for (int i = 0; i < BLOCK; i++) mix[i] = a[i];
        break;
      }
      case FADE_OUT: {   // track -> static
        readTrack(cur, a, BLOCK);
        readStatic(st, BLOCK);
        for (int i = 0; i < BLOCK; i++) {
          float t = std::min(1.0f, (phaseSamples + i) / (float)phaseLen);
          mix[i] = a[i] * cosf(t * HALF_PI) + st[i] * STATIC_GAIN * sinf(t * HALF_PI);
        }
        phaseSamples += BLOCK;
        if (phaseSamples >= phaseLen) {
          closeTrack(cur);
          phase = STATIC_HOLD; phaseSamples = 0; phaseLen = randomStaticSamples();
        }
        break;
      }
      case STATIC_HOLD: {
        readStatic(st, BLOCK);
        for (int i = 0; i < BLOCK; i++) {
          float g = warmup ? std::min(1.0f, (phaseSamples + i) / (float)phaseLen) : 1.0f;
          mix[i] = st[i] * STATIC_GAIN * g;
        }
        phaseSamples += BLOCK;
        bool dialMoving = (int32_t)(gDialBusyUntil.load() - millis()) > 0;
        if (phaseSamples >= phaseLen && !dialMoving) {
          warmup = false;
          if (libraryEmpty) { phaseSamples = 0; break; }   // nothing on the card: just static
          if (nxtReady && hasRequest()) { closeTrack(nxt); nxtReady = false; }
          if (!nxtReady) chooseNext();      // dial turns made during the static all count
          nxtReady = false;
          gCallinPlaying = nxt.open && (isCallinId(nxtId) || isBumperId(nxtId) || isCallinBumperId(nxtId));  // talk segments glow both strings
          phase = FADE_IN; phaseSamples = 0; phaseLen = FADE_SAMPLES;
        }
        break;
      }
      case FADE_IN: {    // static -> next track
        readStatic(st, BLOCK);
        readTrack(nxt, a, BLOCK);
        for (int i = 0; i < BLOCK; i++) {
          float t = std::min(1.0f, (phaseSamples + i) / (float)phaseLen);
          mix[i] = st[i] * STATIC_GAIN * cosf(t * HALF_PI) + a[i] * sinf(t * HALF_PI);
        }
        phaseSamples += BLOCK;
        if (phaseSamples >= phaseLen) {
          cur = nxt; nxt = Track();
          curId = nxtId; curIsBtn = nxtIsBtn;
          phase = PLAYING;
        }
        break;
      }
    }

    // Loudness for the lights (before volume), then volume and output
    float sum = 0;
    for (int i = 0; i < BLOCK; i++) sum += mix[i] * mix[i];
    gLevelRms = sqrtf(sum / BLOCK);
    gPhase = phase;

    static float v = gVolume;
    v += (gVolume - v) * 0.08f;   // glide to the new volume over ~70 ms, so steps don't click
    for (int i = 0; i < BLOCK; i++) {
      float x = mix[i] * v;
      out[i] = (int16_t)(x > 32767.0f ? 32767.0f : (x < -32768.0f ? -32768.0f : x));
    }
    i2s.write((uint8_t *)out, sizeof(out));
  }
}

// ---------------- Controls (run in loop on core 1) ----------------
static const int8_t QDEC[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
uint8_t encState = 0;
int encAccum = 0;

static uint8_t readEnc() { return (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B); }

// Momentum: remember when recent clicks happened; a fast flick keeps coasting.
uint32_t clickTimes[4] = {0, 0, 0, 0};
int clickCount = 0, lastDir = 0;
bool burstChecked = true;
bool coasting = false;
float coastRate = 0;
uint32_t nextCoastAt = 0;

static void dialClick(int dir) {
  uint32_t now = millis();
  requestSteps(dir);
  gDialBusyUntil = now + DIAL_SETTLE_MS;
  coasting = false;
  if (dir != lastDir) clickCount = 0;
  lastDir = dir;
  for (int i = 3; i > 0; i--) clickTimes[i] = clickTimes[i - 1];
  clickTimes[0] = now;
  if (clickCount < 4) clickCount++;
  burstChecked = false;
}

static void updateMomentum() {
  uint32_t now = millis();
  if (!burstChecked && now - clickTimes[0] > 60) {   // the hand has let go
    burstChecked = true;
    if (clickCount >= 3 && clickTimes[0] - clickTimes[clickCount - 1] > 0) {
      float rate = (clickCount - 1) * 1000.0f / (clickTimes[0] - clickTimes[clickCount - 1]);
      if (rate >= MOMENTUM_MIN_RATE && now - clickTimes[clickCount - 1] < 400) {
        coasting = true;
        coastRate = rate * MOMENTUM_CARRY;
        nextCoastAt = now + (uint32_t)(1000.0f / coastRate);
      }
    }
    clickCount = 0;
  }
  if (coasting) {
    gDialBusyUntil = now + DIAL_SETTLE_MS;
    if ((int32_t)(now - nextCoastAt) >= 0) {
      requestSteps(lastDir);
      coastRate *= MOMENTUM_DECAY;
      if (coastRate < MOMENTUM_STOP) coasting = false;
      else nextCoastAt = now + (uint32_t)(1000.0f / coastRate);
    }
  }
}

static void pollEncoder() {
  updateMomentum();
  uint8_t s = readEnc();
  if (s == (encState & 3)) return;
  encState = ((encState << 2) | s) & 0x0F;
  encAccum += QDEC[encState];
  if (encAccum >= ENC_COUNTS_PER_DETENT)       { dialClick(+ENC_DIRECTION); encAccum = 0; }
  else if (encAccum <= -ENC_COUNTS_PER_DETENT) { dialClick(-ENC_DIRECTION); encAccum = 0; }
}

bool btnStable = HIGH, btnLast = HIGH;
uint32_t btnChangedAt = 0;

static void pollButton() {
  bool r = digitalRead(PIN_CALLIN);
  if (r != btnLast) { btnLast = r; btnChangedAt = millis(); }
  if (millis() - btnChangedAt > 25 && r != btnStable) {
    btnStable = r;
    if (btnStable == LOW && numCallins() > 0) { coasting = false; requestCallin(); }
  }
}

float volSmooth = -1, knobPos = -1;

// Reads the volume knob with averaging, smoothing and a small dead zone,
// so noise on the input doesn't make the volume waver.
static void pollVolume() {
#if TEST_NO_KNOBS
  gVolume = TEST_VOLUME; return;
#endif
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogRead(PIN_VOLUME);
  float raw = sum / (8 * 4095.0f);
  if (volSmooth < 0) { volSmooth = raw; knobPos = raw; }
  volSmooth += (raw - volSmooth) * 0.15f;
  if (fabsf(volSmooth - knobPos) > VOLUME_DEADBAND) knobPos = volSmooth;   // only real knob turns count
  float x = knobPos < 0.02f ? 0.0f : (knobPos - 0.02f) / 0.96f;
  if (x > 1.0f) x = 1.0f;
  gVolume = VOLUME_MAX * powf(x, VOLUME_CURVE);
}

// ---------------- Lights ----------------
float ledEnv = 0;
uint32_t ledFrame = 0;

static void setStrings(float red, float green) {   // 0-1 perceived brightness each
  const float maxDuty = (1 << PWM_BITS) - 1;
  red   = red   < 0 ? 0 : (red   > 1 ? 1 : red);
  green = green < 0 ? 0 : (green > 1 ? 1 : green);
  ledcWrite(PIN_RED,   (uint32_t)(powf(red   * LED_MAX, LED_GAMMA) * maxDuty + 0.5f));
  ledcWrite(PIN_GREEN, (uint32_t)(powf(green * LED_MAX, LED_GAMMA) * maxDuty + 0.5f));
}

static void setFire(float v) {                       // 0-1 perceived brightness
  const float maxDuty = (1 << PWM_BITS) - 1;
  v = v < 0 ? 0 : (v > 1 ? 1 : v);
  ledcWrite(PIN_FIRE, (uint32_t)(powf(v, LED_GAMMA) * maxDuty + 0.5f));
}

// Fire flicker: hops to a new random brightness every 40-150 ms, eases toward it,
// with a slow "breathing" drift underneath and the occasional flare-up.
static void updateFire() {
  static float level = 0, target = FIRE_BASE, drift = 0;
  static uint32_t nextHop = 0;
  uint32_t now = millis();
  if ((int32_t)(now - nextHop) >= 0) {
    float r = (esp_random() & 0xFFFF) / 65535.0f;
    target = FIRE_BASE + FIRE_FLICKER * (2 * r - 1);
    if (esp_random() % FIRE_FLARE_ODDS == 0) target = 1.0f;
    nextHop = now + 40 + esp_random() % 110;
  }
  level += (target - level) * FIRE_SMOOTH;
  drift += 0.0035f;
  setFire(level * (0.88f + 0.12f * sinf(drift)));
}

static void updateLeds() {
  // Loudness in dB -> perceived brightness with a floor -> smoothed
  float rms = gLevelRms;
  float db = rms > 1.0f ? 20.0f * log10f(rms / 32768.0f) : -120.0f;
  float target;
  if (db < LED_SILENCE_DB) target = LED_IDLE;
  else {
    float fixed = (db - LED_QUIET_DB) / (0.0f - LED_QUIET_DB);
    fixed = fixed < 0 ? 0 : (fixed > 1 ? 1 : fixed);
    // Recent average, followed only while a track plays (static doesn't skew it)
    static float avgDb = -20.0f;
    static const float avgK = 1.0f - expf(-LED_FRAME_MS / LED_AVG_MS);
    if (gPhase == PLAYING) avgDb += (db - avgDb) * avgK;
    float rel = (db - (avgDb - LED_BELOW_DB)) / (LED_BELOW_DB + LED_ABOVE_DB);
    rel = rel < 0 ? 0 : (rel > 1 ? 1 : rel);
    float n = LED_ADAPT * rel + (1.0f - LED_ADAPT) * fixed;
    target = LED_FLOOR + (1.0f - LED_FLOOR) * n;
  }
  static const float attack  = 1.0f - expf(-LED_FRAME_MS / LED_ATTACK_MS);
  static const float release = 1.0f - expf(-LED_FRAME_MS / LED_RELEASE_MS);
  ledEnv += (target - ledEnv) * (target > ledEnv ? attack : release);

  ledFrame++;
  if (gPhase == STATIC_HOLD) {
    // crackle: each string flickers on and off at random
    setStrings((esp_random() & 3) ? 0 : ledEnv * LED_STATIC_MAX, (esp_random() & 3) ? 0 : ledEnv * LED_STATIC_MAX);
  } else if (gCallinPlaying) {
    setStrings(ledEnv * LED_MUSIC_MAX, ledEnv * LED_MUSIC_MAX);   // call-ins: both together
  } else {
    // songs: red and green slowly trade places, both following the music
    float w = 0.5f + 0.5f * sinf(ledFrame * LED_FRAME_MS * TWO_PI / (2.0f * LED_SWAP_MS));
    float lo = LED_OTHER;
    float e = ledEnv * LED_MUSIC_MAX;
    setStrings(e * (lo + (1 - lo) * w), e * (lo + (1 - lo) * (1 - w)));
  }
}

static void failBlink(const char *why) {
  for (;;) {
    Serial.println(why);   // keeps repeating, so you see it whenever Serial Monitor opens
#if BUILD_STAGE >= 3
    setFire(0);
    setStrings(0.6f, 0); delay(500); setStrings(0, 0); delay(500);
#else
    delay(1000);
#endif
  }
}

// ---------------- Setup ----------------
static void scanDir(const char *dir, std::vector<String> &out) {
  File d = SD.open(dir);
  if (!d || !d.isDirectory()) { Serial.printf("No %s folder\n", dir); return; }
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String n = f.name();
    String lower = n; lower.toLowerCase();
    if (!f.isDirectory() && !n.startsWith(".") && lower.endsWith(".wav")) out.push_back(n);
    f.close();
  }
  d.close();
  std::sort(out.begin(), out.end(), [](const String &x, const String &y) { return x < y; });
}

static uint32_t computeSig() {
  uint32_t h = 2166136261u;
  auto add = [&](const String &s) {
    for (size_t i = 0; i < s.length(); i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
    h ^= 0xFF; h *= 16777619u;
  };
  for (auto &s : songs) add(s);
  add("|");
  for (auto &c : callins) add(c);
  add("v2");   // playlist format version: a change resets the saved shuffle
  return h ? h : 1;
}

// ---------------- USB drive mode ----------------
// Hold the call-in button while clicking the knob on, with the ornament's USB-C
// plugged into a computer: the SD card shows up as a USB drive. Eject it on the
// computer, then click the knob off and on to go back to the radio.
#if HAS_USB_DRIVE
USBMSC usbDrive;   // must be global: it registers itself before USB starts
volatile bool driveEjected = false;

static int32_t driveRead(uint32_t lba, uint32_t offset, void *buffer, uint32_t size) {
  uint8_t *p = (uint8_t *)buffer;
  for (uint32_t i = 0; i < size / 512; i++)
    if (!SD.readRAW(p + i * 512, lba + i)) return -1;
  return size;
}
static int32_t driveWrite(uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t size) {
  for (uint32_t i = 0; i < size / 512; i++)
    if (!SD.writeRAW(buffer + i * 512, lba + i)) return -1;
  return size;
}
static bool driveStartStop(uint8_t power, bool start, bool loadEject) {
  if (loadEject && !start) driveEjected = true;
  return true;
}

static void driveMode() {
  Serial.println("USB drive mode");
  SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  if (!SD.begin(PIN_SD_CS, SPI, 20000000)) {
    SD.end();
    if (!SD.begin(PIN_SD_CS, SPI, 4000000)) failBlink("SD card not found");
  }
  usbDrive.vendorID("Xmas26");
  usbDrive.productID("Radio SD card");
  usbDrive.productRevision("1.0");
  usbDrive.onRead(driveRead);
  usbDrive.onWrite(driveWrite);
  usbDrive.onStartStop(driveStartStop);
  usbDrive.mediaPresent(true);
  if (!usbDrive.begin(SD.numSectors(), 512)) failBlink("USB drive failed to start");
  Serial.printf("Card shared as a USB drive (%u MB)\n", (unsigned)(SD.cardSize() / (1024 * 1024)));
#if BUILD_STAGE >= 3
  setStrings(0, 0.5f);   // green glow = drive mode
#endif
  bool shownEject = false;
  for (;;) {
    if (driveEjected && !shownEject) {
      shownEject = true;
      Serial.println("Ejected: click the knob off and on to go back to the radio");
#if BUILD_STAGE >= 3
      setStrings(0, 0);
#endif
    }
    if (digitalRead(PIN_POWER) == HIGH) {   // knob clicked off
      delay(50);
      if (digitalRead(PIN_POWER) == HIGH) {
        usbDrive.mediaPresent(false);
#if BUILD_STAGE >= 3
        setStrings(0, 0);
#endif
        while (digitalRead(PIN_POWER) == HIGH) delay(20);
        delay(50);
        ESP.restart();
      }
    }
    delay(20);
  }
}
#endif

void setup() {
  Serial.begin(115200);
  delay(200);
#if BUILD_STAGE >= 3
  // Hold the light switches off while waiting for the knob (TX/RX idle high otherwise)
  for (int pin : {PIN_RED, PIN_GREEN, PIN_FIRE}) { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); }
#endif
  pinMode(PIN_POWER, INPUT_PULLUP);
#if !TEST_NO_KNOBS
  while (digitalRead(PIN_POWER) == HIGH) delay(20);   // wait for the knob to click on
#endif

#if BUILD_STAGE >= 3
  ledcAttach(PIN_RED, PWM_FREQ, PWM_BITS);
  ledcAttach(PIN_GREEN, PWM_FREQ, PWM_BITS);
  ledcAttach(PIN_FIRE, PWM_FREQ, PWM_BITS);
  setStrings(0, 0);
  setFire(0);
#endif
  Serial.printf("Christmas26, build stage %d\n", BUILD_STAGE);
#if TEST_NO_KNOBS
  Serial.printf("Bench test: no knobs needed, fixed volume %.2f\n", (double)TEST_VOLUME);
#endif

  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);
  pinMode(PIN_CALLIN, INPUT_PULLUP);
  delay(5);
  if (digitalRead(PIN_CALLIN) == LOW) {   // button held while switching on
#if HAS_USB_DRIVE
    driveMode();   // doesn't return
#else
    Serial.println("USB drive mode needs Tools > USB Mode: USB-OTG (TinyUSB). Starting the radio.");
#endif
  }
  analogReadResolution(12);
  encState = readEnc();

  SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  // 20MHz: faster reads leave more slack for the audio (drop to 10000000 if the card isn't found)
  if (!SD.begin(PIN_SD_CS, SPI, 20000000)) failBlink("SD card not found");
  hasCallinBumper = SD.exists("/callin-bumper.wav");
  scanDir("/songs", songs);
  scanDir("/callins", callins);
  scanDir("/bumpers", bumpers);
  scanDir("/dedications", dedications);
  dedicationOf.assign(callins.size(), -1);
  for (size_t j = 0; j < callins.size(); j++) {
    String base = callins[j]; base.toLowerCase();
    for (size_t k = 0; k < dedications.size(); k++) {
      String d = dedications[k]; d.toLowerCase();
      if (d == base) { dedicationOf[j] = k; break; }
    }
  }
  if (songs.size() + callins.size() > 60000) failBlink("Too many files");
  libraryEmpty = songs.empty() && callins.empty();
  int paired = 0;
  for (int d : dedicationOf) if (d >= 0) paired++;
  Serial.printf("%d songs, %d call-ins (%d with a dedication), %d bumpers, callin-bumper %s\n",
                numSongs(), numCallins(), paired, (int)bumpers.size(), hasCallinBumper ? "found" : "not found");

  librarySig = computeSig();
  for (auto &n : songs) songHash.push_back(nameHash(n));
  for (auto &n : callins) callinHash.push_back(nameHash(n));
  prefs.begin("radio", false);
  loadState();
  if (!seq.empty() || !cbag.empty()) saveState();   // keep any adjustment for added or removed files
  bootSeqPos = seqPos;
  loadStatic();
  pollVolume();

  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_LRC, PIN_I2S_DIN);
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO))
    failBlink("I2S failed to start");

  xTaskCreatePinnedToCore(audioTask, "audio", 8192, nullptr, 10, nullptr, 0);
}

void loop() {
  static uint32_t lastLed = 0, lastVol = 0, offSince = 0;
  if (!TEST_NO_KNOBS && digitalRead(PIN_POWER) == HIGH) {   // knob clicked off
    if (!offSince) offSince = millis() | 1;
    if (millis() - offSince > 50) {               // off for 50 ms, so it's not switch bounce
      gOff = true;
#if BUILD_STAGE >= 3
      setStrings(0, 0);
      setFire(0);
#endif
      while (digitalRead(PIN_POWER) == HIGH) delay(20);
      delay(50);
      ESP.restart();                              // clicked back on: start fresh with bumper1
    }
  } else offSince = 0;
  pollEncoder();
#if BUILD_STAGE >= 2
  pollButton();
#endif
  uint32_t now = millis();
  if (now - lastVol >= 20) { lastVol = now; pollVolume(); }
#if BUILD_STAGE >= 3
  if (now - lastLed >= (uint32_t)LED_FRAME_MS) { lastLed = now; updateLeds(); updateFire(); }
#endif
  delay(1);
}

#pragma once
// Christmas26 settings
// ---------------- Build stage ----------------
// Build and test in three stages. Set this, upload, and wire only that stage's parts.
//   1 = audio: SD card, amp, speaker, volume knob + power switch, tuning dial
//   2 = adds the call-in button
//   3 = adds the red and green light strings (the finished ornament)
#define BUILD_STAGE 3

// ---------------- Bench test without the knobs ----------------
// 1 = run with only the Zero, amp and SD card wired: no on/off click needed,
//     and a fixed volume instead of the volume knob. Set back to 0 once the knobs are wired.
#define TEST_NO_KNOBS 0
#define TEST_VOLUME   0.25   // 0-1, the fixed volume while TEST_NO_KNOBS is 1

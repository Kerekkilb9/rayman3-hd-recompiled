// See scene_skip.h.
#include "scene_skip.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>

#include <rex/cvar.h>
#include <rex/r3hd_live.h>

#include "app_bridge.h"
#include "guest_access.h"

void Native120FastForward(bool on);  // tools/m2_host/m2_trace.cpp: every pass of the main loop simulates one step

namespace r3plume::scene_skip {
namespace {

constexpr uint32_t kScene = 0x82876194;  // 1 = scene, -1 = its black bars are closing, 0 = play (sub_8210D9B8)
constexpr uint32_t kPause = 0x82875F2C;
constexpr uint32_t kLevel = 0x82C06221;
constexpr uint32_t kClockMs = 0x82C06220 + 0x6C, kStepMs = 0x82C06220 + 0x70;  // clock of the title and its last step
constexpr uint32_t kVoicePrefix = 0x82009864;  // names of voice events begin with it (sub_8212F378 compares 7 characters)
constexpr uint16_t kButtonB = 0x2000;

constexpr double kHintAfter = 1.0, kHintFor = 3.0, kFade = 0.25, kHold = 0.8, kLetGo = 0.3;
constexpr double kLongest = 30.0;  // a scene that does not end: go on watching it
constexpr auto kShowEvery = std::chrono::milliseconds(33);

using Clock = std::chrono::steady_clock;

std::mutex g_mu;  // g_pads, g_look
struct Pad {
  uint16_t buttons = 0;
  Clock::time_point at{};
};
Pad g_pads[4];
Look g_look;
std::atomic<bool> g_hideB{false};
std::atomic<bool> g_skipping{false};
int32_t g_voice = -2;  // number of the last voice (title's thread)

uint32_t Word(uint32_t addr) {
  const unsigned char* p = r3host::Translate(addr);
  return p ? (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3] : 0;
}
void SetWord(uint32_t addr, uint32_t v) {
  auto* p = const_cast<unsigned char*>(r3host::Translate(addr));
  if (!p) return;
  for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (24 - 8 * i));
}

bool Enabled() {
  static r3hd_live::Cached<bool> on;
  return r3port::g_plumeOn && on.Get([] { return r3hd_live::Env("R3HD_CUTSCENE_SKIP").text() == "on"; });
}

// The sound is off while the title runs through a scene, and a moment longer for sounds that have just begun.
void Mute(bool mute) {
  static bool muted = false;
  if (mute == muted) return;
  if (mute && rex::cvar::GetFlagByName("audio_mute") == "true") return;  // the player's own choice
  muted = mute;
  rex::cvar::SetFlagByName("audio_mute", mute ? "true" : "false");
}

}  // namespace

bool Rules::Step(const Input& in) {
  const double dt = std::clamp(in.now - last_, 0.0, 0.1);
  last_ = in.now;
  const bool watch = in.enabled && in.scene;
  if (!watch) {
    sceneAt_ = hintUntil_ = -1;
    skipping_ = gaveUp_ = false;
    look_.progress = 0;
    wasHeld_ = in.held;  // held since before the scene: has to be let go first
  } else {
    if (sceneAt_ < 0) {
      sceneAt_ = in.now;
      hintUntil_ = in.now + kHintAfter + kHintFor;
    }
    if (skipping_ && (in.paused || in.now - skipAt_ > kLongest)) {
      skipping_ = false;
      gaveUp_ = !in.paused;
    }
    if (!in.held) wasHeld_ = false;
    const bool holds = in.held && !wasHeld_ && !in.paused && !gaveUp_;
    if ((in.pressed && in.now - sceneAt_ > 0.1) || holds) hintUntil_ = in.now + kHintFor;
    if (!skipping_) {
      look_.progress = float(std::clamp(look_.progress + (holds ? dt / kHold : -dt / kLetGo), 0.0, 1.0));
      if (look_.progress >= 1) {
        skipping_ = true;
        skipAt_ = in.now;
      }
    }
  }
  const auto fade = [&](float& v, bool on) { v = float(std::clamp(v + (on ? dt : -dt) / kFade, 0.0, 1.0)); };
  const bool asked = look_.progress > 0 || (in.pressed && watch);
  fade(look_.hint, watch && !in.paused && !gaveUp_ && !skipping_ && in.now < hintUntil_ &&
                       (asked || in.now - sceneAt_ > kHintAfter || look_.hint > 0));
  if (skipping_) look_.dark = 1;
  else fade(look_.dark, false);
  return skipping_;
}

uint16_t Buttons(uint32_t user, uint16_t buttons) {
  if (user >= 4) return buttons;
  {
    std::lock_guard<std::mutex> l(g_mu);
    g_pads[user] = {buttons, Clock::now()};
  }
  return g_hideB.load(std::memory_order_relaxed) ? uint16_t(buttons & ~kButtonB) : buttons;
}

bool Skipping() { return g_skipping.load(std::memory_order_relaxed); }

Look Current() {
  std::lock_guard<std::mutex> l(g_mu);
  return g_look;
}

bool BeforePresent(const std::function<void(int32_t)>& stopSound) {
  static Rules rules;
  static uint16_t before = 0;
  static bool was = false;
  static uint32_t steps = 0;
  static Clock::time_point shown{}, ended{}, began{};
  static uint32_t clockAt = 0;
  const auto now = Clock::now();

  uint16_t buttons = 0;
  {
    std::lock_guard<std::mutex> l(g_mu);
    for (const Pad& p : g_pads)
      if (now - p.at < std::chrono::milliseconds(700)) buttons |= p.buttons;
  }
  Rules::Input in;
  in.now = std::chrono::duration<double>(now.time_since_epoch()).count();
  in.enabled = Enabled();
  const auto* level = reinterpret_cast<const char*>(r3host::Translate(kLevel));
  in.scene = Word(kScene) == 1 && level && *level;
  in.paused = Word(kPause) != 0;
  in.held = (buttons & kButtonB) != 0;
  in.pressed = (buttons & ~before) != 0;
  before = buttons;
  const bool skip = rules.Step(in);

  // B is held to skip, so the title must not take it for something else. After the scene it gets B when it was let go.
  if (in.enabled && in.scene) g_hideB = true;
  else if (!in.held || !in.enabled) g_hideB = false;

  if (skip != was) {
    was = skip;
    steps = 0;
    g_skipping = skip;
    Native120FastForward(skip);
    if (skip) {
      Mute(true);
      if (g_voice >= 0) stopSound(g_voice);
      g_voice = -2;
      began = now;
      clockAt = Word(kClockMs);
      REXLOG_INFO("R3PLUME scene skip: begins in {}", level);
    } else {
      ended = now;
      REXLOG_INFO("R3PLUME scene skip: {:.1f} s of the scene in {:.1f} s", double(Word(kClockMs) - clockAt) / 1000.0,
                  std::chrono::duration<double>(now - began).count());
    }
  } else if (skip) {
    // Every step counts for 1/60 s, however little time it took: the title adds the time that really passed.
    const uint32_t step = Word(kStepMs), want = ++steps % 3 ? 17 : 16;
    if (step < want) {
      SetWord(kClockMs, Word(kClockMs) + want - step);
      SetWord(kStepMs, want);
    }
  } else if (now - ended > std::chrono::milliseconds(400)) {
    Mute(false);
  }

  Look look = rules.look();
  look.playstation = r3hd_live::Peek("R3HD_BUTTON_PROMPTS_EFFECTIVE") == "playstation";
  {
    std::lock_guard<std::mutex> l(g_mu);
    g_look = look;
  }
  if (skip && now - shown < kShowEvery) return false;
  shown = now;
  return true;
}

}  // namespace r3plume::scene_skip

// Plays a sound event (r6 = event, its name at +20) and returns a number for it, -2 = none. Voices are left out while the
// title runs through a scene: they would still be heard after it, and a scene that waits for the end of one goes on.
REX_EXTERN(__imp__sub_821443D8);
REX_HOOK_RAW(sub_821443D8) {
  using namespace r3plume::scene_skip;
  const uint32_t event = ctx.r6.u32;
  const auto* name = event > 0x10000 && event < 0xFFFF0000 ? r3host::Translate(Word(event + 20)) : nullptr;
  const auto* prefix = name ? r3host::Translate(kVoicePrefix) : nullptr;
  const bool voice = prefix && std::strncmp(reinterpret_cast<const char*>(name), reinterpret_cast<const char*>(prefix), 7) == 0;
  if (voice && Skipping()) {
    ctx.r3.s64 = -2;
    return;
  }
  __imp__sub_821443D8(ctx, base);
  if (voice) g_voice = ctx.r3.s32;
}

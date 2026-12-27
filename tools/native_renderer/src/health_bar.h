// The frames of the two health bars (Rayman's and that of a boss) fit together.
//
// The title builds a frame from pieces of one 512x512 texture: a cap with the wooden board and a short piece of the two
// rails, a middle that is stretched, and the round end. In the texture the rails of the cap are not at the height of the
// others (Rayman: 1.4 texels too high, boss: 0.55 too low) and a little thicker, so there was a step in both rails. Now the
// cap ends right behind its rivets, the middle begins there, and the cap is moved to the height of the middle. The
// red or yellow filling also stopped two texels before the end of its round tip, with a gap to the frame.
//
// Only vertices are changed, so textures of mods work as well. The pieces are recognized by their texture coordinates,
// a table in the title's data at 0x82838B28.
#pragma once

#include <cmath>
#include <cstddef>

namespace r3plume {

struct HudVertex {  // as in the title's buffer: 36 bytes
  float x, y, z, w;
  unsigned color;
  float u, v;
  float unused[2];
};
static_assert(sizeof(HudVertex) == 36);

namespace health_bar {
constexpr float kTexel = 1.0f / 512.0f;
constexpr float kCapLeft = 200, kCapRight = 282, kCapCut = 247;  // columns of the texture; the cut is behind the rivets
constexpr float kMiddleLeft = 202, kMiddleRight = 214;
constexpr float kTipLeft = 132, kTipRight = 152, kTipEnd = 154;
constexpr float kTipReach = 155;  // where the end of the tip is drawn, so that it touches the frame
struct Frame {
  float capLow, capHigh, middleLow;  // rows of the texture, which is upside down
  float shift;  // rows from the rails of the middle to those of the cap
};
constexpr Frame kFrames[2] = {{80, 150, 4, 1.4f}, {350, 412, 274, -0.55f}};  // Rayman, boss

inline bool Is(float coordinate, float texel) { return std::abs(coordinate - texel * kTexel) < 0.2f * kTexel; }

// The two sides of a quad: true if its four corners have only these two columns and `low` as the lowest row.
inline bool Piece(const HudVertex* q, float left, float right, float low) {
  int lefts = 0, lows = 0;
  for (int i = 0; i < 4; ++i) {
    if (Is(q[i].u, left)) ++lefts;
    else if (!Is(q[i].u, right)) return false;
    lows += Is(q[i].v, low);
  }
  return lefts == 2 && lows == 2;
}
}  // namespace health_bar

// `count` vertices of one draw, four per quad. True if something was changed.
inline bool FixHealthBar(HudVertex* v, size_t count) {
  using namespace health_bar;
  bool changed = false;
  for (size_t i = 0; i + 4 <= count; i += 4) {
    HudVertex* q = v + i;
    // The round tip of the filling, rows 6-38 (red) or 266-298 (yellow).
    if (Piece(q, kTipLeft, kTipRight, 6) || Piece(q, kTipLeft, kTipRight, 266)) {
      float left = 0, right = 0;
      for (int k = 0; k < 4; ++k) (Is(q[k].u, kTipLeft) ? left : right) = q[k].x;
      for (int k = 0; k < 4; ++k) {
        if (!Is(q[k].u, kTipRight)) continue;
        q[k].x = left + (right - left) * (kTipReach - kTipLeft) / (kTipRight - kTipLeft);
        q[k].u = kTipEnd * kTexel;
      }
      changed = true;
      continue;
    }
    for (const Frame& f : kFrames) {
      if (!Piece(q, kCapLeft, kCapRight, f.capLow)) continue;
      float left = 0, right = 0;
      for (int k = 0; k < 4; ++k) (Is(q[k].u, kCapLeft) ? left : right) = q[k].x;
      const float cut = left + (right - left) * (kCapCut - kCapLeft) / (kCapRight - kCapLeft);
      bool joined = false;
      for (size_t j = 0; j + 4 <= count; j += 4) {  // the middle that begins where the cap ended
        HudVertex* m = v + j;
        if (!Piece(m, kMiddleLeft, kMiddleRight, f.middleLow)) continue;
        for (int k = 0; k < 4; ++k) {
          if (std::abs(m[k].x - right) > 1e-4f) continue;
          m[k].x = cut;
          joined = true;
        }
      }
      if (!joined) break;  // built in another way: leave it alone
      for (int k = 0; k < 4; ++k) {
        if (Is(q[k].u, kCapRight)) {
          q[k].x = cut;
          q[k].u = kCapCut * kTexel;
        }
        q[k].v += f.shift * kTexel;
      }
      changed = true;
      break;
    }
  }
  return changed;
}

}  // namespace r3plume

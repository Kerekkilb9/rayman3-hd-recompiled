// Decodes Xenos textures from guest memory to RGBA8.
//
// Texture fetch constant (xe_gpu_texture_fetch_t, fields from the lowest bit):
//   d0: type:2 sign:8 clamp:9 rf:1 dim:2 pitch:9 (x32 texels) tiled:1
//   d1: format:6 endian:2 request:2 stacked:1 clamp_policy:1 base:20 (x4 KB)
//   d2: (2D) width-1:13 height-1:13
//   d3: num_format:1 swizzle:12 exp_adjust:6 mag:2 min:2 mip:2 aniso:3 ...
//   d5: border:2 ... dimension:2 (bits 9-10) packed_mips:1 mip_address:20
// The data is big-endian and also swapped according to `endian` (1 = 8in16, 2 = 8in32, 3 = 16in32).

#include "texture_decode.h"

#include <algorithm>
#include <cstring>

namespace r3plume {
namespace {

constexpr uint32_t kFmt8 = 2, kFmt1555 = 3, kFmt565 = 4, kFmt8888 = 6, kFmt88 = 10, kFmt4444 = 15;
constexpr uint32_t kFmtDXT1 = 18, kFmtDXT3 = 19, kFmtDXT5 = 20;

uint32_t Bits(uint32_t v, int lo, int n) { return (v >> lo) & ((1u << n) - 1u); }

void Swap(uint8_t* p, size_t n, uint32_t endian) {
  if (endian == 1) {
    for (size_t i = 0; i + 1 < n; i += 2) std::swap(p[i], p[i + 1]);
  } else if (endian == 2) {
    for (size_t i = 0; i + 3 < n; i += 4) {
      std::swap(p[i], p[i + 3]);
      std::swap(p[i + 1], p[i + 2]);
    }
  } else if (endian == 3) {
    for (size_t i = 0; i + 3 < n; i += 4) {
      std::swap(p[i], p[i + 2]);
      std::swap(p[i + 1], p[i + 3]);
    }
  }
}

void Rgb565(uint16_t c, uint8_t out[3]) {
  out[0] = uint8_t(((c >> 11) & 31) * 255 / 31);
  out[1] = uint8_t(((c >> 5) & 63) * 255 / 63);
  out[2] = uint8_t((c & 31) * 255 / 31);
}

// Colors of a DXT block (after the swap: little-endian as on a PC).
void ColorBlock(const uint8_t* b, uint8_t px[16][4], bool dxt1) {
  uint16_t c0 = uint16_t(b[0] | (b[1] << 8)), c1 = uint16_t(b[2] | (b[3] << 8));
  uint8_t pal[4][4];
  Rgb565(c0, pal[0]);
  Rgb565(c1, pal[1]);
  pal[0][3] = pal[1][3] = 255;
  if (!dxt1 || c0 > c1) {
    for (int k = 0; k < 3; ++k) {
      pal[2][k] = uint8_t((2 * pal[0][k] + pal[1][k]) / 3);
      pal[3][k] = uint8_t((pal[0][k] + 2 * pal[1][k]) / 3);
    }
    pal[2][3] = pal[3][3] = 255;
  } else {
    for (int k = 0; k < 3; ++k) {
      pal[2][k] = uint8_t((pal[0][k] + pal[1][k]) / 2);
      pal[3][k] = 0;
    }
    pal[2][3] = 255;
    pal[3][3] = 0;
  }
  uint32_t idx = uint32_t(b[4]) | (uint32_t(b[5]) << 8) | (uint32_t(b[6]) << 16) | (uint32_t(b[7]) << 24);
  for (int i = 0; i < 16; ++i) std::memcpy(px[i], pal[(idx >> (2 * i)) & 3], 4);
}

void AlphaDXT5(const uint8_t* b, uint8_t px[16][4]) {
  uint8_t a[8] = {b[0], b[1]};
  if (a[0] > a[1]) {
    for (int i = 1; i < 7; ++i) a[i + 1] = uint8_t(((7 - i) * a[0] + i * a[1]) / 7);
  } else {
    for (int i = 1; i < 5; ++i) a[i + 1] = uint8_t(((5 - i) * a[0] + i * a[1]) / 5);
    a[6] = 0;
    a[7] = 255;
  }
  uint64_t bits = 0;
  for (int i = 0; i < 6; ++i) bits |= uint64_t(b[2 + i]) << (8 * i);
  for (int i = 0; i < 16; ++i) px[i][3] = a[(bits >> (3 * i)) & 7];
}

void AlphaDXT3(const uint8_t* b, uint8_t px[16][4]) {
  for (int i = 0; i < 16; ++i) {
    uint8_t v = uint8_t((b[i / 2] >> ((i & 1) * 4)) & 15);
    px[i][3] = uint8_t(v * 17);
  }
}

// Textures with packed mips whose shorter side has 16 texels or less keep even level 0 in the 32x32 tile of the mip
// tail: not at (0, 0) but beside it, 16 rows down if wider than high, otherwise 16 columns to the right (as
// GetPackedMipOffset in Xenia, level 0). Reading from (0, 0) gave the smaller levels, e.g. garbage alpha on the 16x16
// planks of the board stage.
void BaseOffset(const XenosTextureInfo& t, uint32_t& ox, uint32_t& oy) {
  ox = oy = 0;
  if (!t.packedMips) return;
  auto log2c = [](uint32_t v) { uint32_t l = 0; while ((1u << l) < v) ++l; return l; };
  const uint32_t lw = log2c(t.width), lh = log2c(t.height);
  if (std::min(lw, lh) > 4) return;
  if (lw > lh) oy = 16; else ox = 16;
}

}  // namespace

XenosTextureInfo ParseTextureFetch(const uint32_t f[6]) {
  XenosTextureInfo t;
  t.pitch = Bits(f[0], 22, 9) * 32;
  t.tiled = Bits(f[0], 31, 1) != 0;
  t.format = Bits(f[1], 0, 6);
  t.endian = Bits(f[1], 6, 2);
  t.base = Bits(f[1], 12, 20) << 12;
  t.width = Bits(f[2], 0, 13) + 1;
  t.height = Bits(f[2], 13, 13) + 1;
  t.swizzle = Bits(f[3], 1, 12);
  t.dimension = Bits(f[5], 9, 2);
  t.packedMips = Bits(f[5], 11, 1) != 0;
  return t;
}

bool CanDecode(const XenosTextureInfo& t) {
  if (t.tiled || t.dimension != 1 || !t.base || t.width > 4096 || t.height > 4096) return false;
  switch (t.format) {
    case kFmt8: case kFmt1555: case kFmt565: case kFmt8888: case kFmt88: case kFmt4444:
    case kFmtDXT1: case kFmtDXT3: case kFmtDXT5:
      return true;
  }
  return false;
}

uint32_t TextureBytes(const XenosTextureInfo& t) {
  const bool dxt = t.format == kFmtDXT1 || t.format == kFmtDXT3 || t.format == kFmtDXT5;
  const uint32_t blockW = dxt ? 4 : 1;
  const uint32_t blockBytes = t.format == kFmtDXT1 ? 8 : dxt ? 16
                              : (t.format == kFmt8888 ? 4 : (t.format == kFmt8 ? 1 : 2));
  const uint32_t pitch = t.pitch ? t.pitch : t.width;
  uint32_t ox, oy;
  BaseOffset(t, ox, oy);
  return (pitch / blockW) * blockBytes * ((t.height + oy + blockW - 1) / blockW);
}

bool DecodeTexture(const XenosTextureInfo& t, const GuestRead& read, std::vector<uint8_t>& rgba) {
  if (!CanDecode(t)) return false;
  const bool dxt = t.format == kFmtDXT1 || t.format == kFmtDXT3 || t.format == kFmtDXT5;
  const uint32_t blockW = dxt ? 4 : 1;
  const uint32_t blockBytes = t.format == kFmtDXT1 ? 8 : dxt ? 16
                              : (t.format == kFmt8888 ? 4 : (t.format == kFmt8 ? 1 : 2));
  const uint32_t pitch = t.pitch ? t.pitch : t.width;
  const uint32_t rowBytes = (pitch / blockW) * blockBytes;
  const uint32_t rows = (t.height + blockW - 1) / blockW;
  uint32_t ox, oy;
  BaseOffset(t, ox, oy);
  if (ox + t.width > pitch) ox = 0;  // should not happen
  const size_t skip = size_t(oy / blockW) * rowBytes + size_t(ox / blockW) * blockBytes;
  std::vector<uint8_t> raw(size_t(rowBytes) * rows);
  if (raw.empty() || !read(t.base + uint32_t(skip), raw.data(), raw.size())) return false;
  Swap(raw.data(), raw.size(), t.endian);

  rgba.resize(size_t(t.width) * t.height * 4);
  if (dxt) std::fill(rgba.begin(), rgba.end(), uint8_t(255));
  // k_8: every component is the value; swizzle at once (component 0-3 -> value, 4 -> 0, 5 -> 255).
  uint32_t k8Mask = 0, k8Or = 0;
  for (int c = 0; c < 4; ++c) {
    const uint32_t s = (t.swizzle >> (3 * c)) & 7;
    if (s < 4) k8Mask |= 0xFFu << (8 * c);
    else if (s == 5) k8Or |= 0xFFu << (8 * c);
  }
  uint8_t comp[4];
  for (uint32_t by = 0; by < rows; ++by) {
    const uint8_t* row = raw.data() + size_t(by) * rowBytes;
    if (dxt) {
      for (uint32_t bx = 0; bx < (t.width + 3) / 4; ++bx) {
        const uint8_t* b = row + bx * blockBytes;
        uint8_t px[16][4];
        if (t.format == kFmtDXT1) {
          ColorBlock(b, px, true);
        } else {
          ColorBlock(b + 8, px, false);
          if (t.format == kFmtDXT5) AlphaDXT5(b, px); else AlphaDXT3(b, px);
        }
        for (int i = 0; i < 16; ++i) {
          uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
          if (x < t.width && y < t.height) std::memcpy(&rgba[(size_t(y) * t.width + x) * 4], px[i], 4);
        }
      }
      continue;
    }
    if (t.format == kFmt8) {  // fast path (planes of Bink movies: about 1.4 million texels per frame)
      uint8_t* o = &rgba[size_t(by) * t.width * 4];
      for (uint32_t x = 0; x < t.width; ++x) {
        const uint32_t v = (row[x] * 0x01010101u & k8Mask) | k8Or;
        std::memcpy(o + 4 * x, &v, 4);
      }
      continue;
    }
    for (uint32_t x = 0; x < t.width; ++x) {
      const uint8_t* p = row + x * blockBytes;
      uint16_t v16 = uint16_t(p[0] | (blockBytes > 1 ? p[1] << 8 : 0));
      switch (t.format) {
        case kFmt8888: comp[0] = p[0]; comp[1] = p[1]; comp[2] = p[2]; comp[3] = p[3]; break;
        case kFmt88: comp[0] = p[0]; comp[1] = p[1]; comp[2] = 0; comp[3] = 255; break;
        case kFmt8: comp[0] = comp[1] = comp[2] = comp[3] = p[0]; break;
        case kFmt565: { uint8_t c[3]; Rgb565(v16, c); comp[0] = c[2]; comp[1] = c[1]; comp[2] = c[0]; comp[3] = 255; break; }
        case kFmt1555: comp[0] = uint8_t((v16 & 31) * 255 / 31); comp[1] = uint8_t(((v16 >> 5) & 31) * 255 / 31);
                       comp[2] = uint8_t(((v16 >> 10) & 31) * 255 / 31); comp[3] = (v16 >> 15) ? 255 : 0; break;
        default:  // 4444
          comp[0] = uint8_t((v16 & 15) * 17); comp[1] = uint8_t(((v16 >> 4) & 15) * 17);
          comp[2] = uint8_t(((v16 >> 8) & 15) * 17); comp[3] = uint8_t(((v16 >> 12) & 15) * 17);
      }
      uint8_t* o = &rgba[(size_t(by) * t.width + x) * 4];
      std::memcpy(o, comp, 4);
    }
  }
  // Swizzle of the channels (3 bits each for x, y, z, w: 0-3 = component, 4 = 0, 5 = 1). DXT textures usually have
  // 0x688 (no change); for 8888 the order depends on it.
  if (t.swizzle != 0x688 && t.format != kFmt8) {
    for (size_t i = 0; i < rgba.size(); i += 4) {
      uint8_t src[4] = {rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]};
      for (int c = 0; c < 4; ++c) {
        uint32_t s = (t.swizzle >> (3 * c)) & 7;
        rgba[i + c] = s < 4 ? src[s] : (s == 4 ? 0 : 255);
      }
    }
  }
  return true;
}

}  // namespace r3plume

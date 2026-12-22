// Decodes Xenos textures from guest memory to RGBA8.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

namespace r3plume {

// Reads guest memory: (address, destination, length) -> success.
using GuestRead = std::function<bool(uint32_t, void*, size_t)>;

struct XenosTextureInfo {
  uint32_t format = 0, endian = 0, width = 0, height = 0, pitch = 0;  // pitch in texels
  uint32_t base = 0, swizzle = 0x688;
  bool tiled = false;
  uint32_t dimension = 0;
  bool packedMips = false;  // d5 bit 11: small levels packed into one 32x32 tile
};

// Reads the 6 dwords of a texture fetch constant (host byte order).
XenosTextureInfo ParseTextureFetch(const uint32_t fetch[6]);

// Whether this format and layout is supported (linear 2D: DXT1/3/5, 8888, 8_8, 8, 565, 4444).
bool CanDecode(const XenosTextureInfo& t);

// Bytes of level 0 in guest memory (rows of `pitch`).
uint32_t TextureBytes(const XenosTextureInfo& t);

// Decodes level 0 to RGBA8 (rows of width * 4 bytes, no padding).
bool DecodeTexture(const XenosTextureInfo& t, const GuestRead& read, std::vector<uint8_t>& rgba);

}  // namespace r3plume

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

// Copies the bytes of level 0 from guest memory. Has to happen at the draw; decoding them can wait.
bool ReadTexture(const XenosTextureInfo& t, const GuestRead& read, std::vector<uint8_t>& raw);

// Decodes what ReadTexture returned to RGBA8 (rows of width * 4 bytes, no padding). Any thread. The vectors can be used
// again for the next texture, which saves the page faults of new ones; the same for BuildMips.
void DecodeTexture(const XenosTextureInfo& t, const std::vector<uint8_t>& raw, std::vector<uint8_t>& rgba);

// Mip chain (levels 1..n) from level 0 in RGBA8. Any thread.
void BuildMips(uint32_t width, uint32_t height, const std::vector<uint8_t>& rgba, std::vector<std::vector<uint8_t>>& levels);

}  // namespace r3plume

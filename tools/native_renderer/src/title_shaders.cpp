// See title_shaders.h.
#include "title_shaders.h"

#include <cstdlib>
#include <cstring>

#include "gpu_backend.h"
#include "platform.h"

#ifdef R3NR_EMBED_TITLE_SHADERS
#include "game_blobs.inc"
#include "shaders/r3RedPs.hlsl.dxil.h"
#include "shaders/r3ShadowApply.hlsl.dxil.h"
#endif

namespace r3plume {
namespace {

#ifdef R3NR_EMBED_TITLE_SHADERS
#define R3_UCODE
#include "game_shaders.inc"
#undef R3_UCODE

TitleShaderSet BuiltIn() {
  TitleShaderSet s;
#define R3VS(n, uc, ucs, blob, bs, skip) TitleShader{n, uc, ucs, {blob, bs}, skip, {}}
  s.vs = {
#include "game_shaders.inc"
  };
#undef R3VS
#define R3PS(n, uc, ucs, blob, bs, mask, solid, ss) TitleShader{n, uc, ucs, {blob, bs}, mask, {solid, ss}}
  s.ps = {
#include "game_shaders.inc"
  };
#undef R3PS
  s.shadowApply = {r3ShadowApplyBlobDXIL, sizeof(r3ShadowApplyBlobDXIL)};
  s.red = {r3RedPsBlobDXIL, sizeof(r3RedPsBlobDXIL)};
  return s;
}
#endif

// Layout: see make_shader_pack.py. All numbers are little-endian; every block starts at a multiple of 4.
constexpr uint32_t kPackVersion = 1;

TitleShaderSet FromPack() {
  TitleShaderSet s;
  const char* env = std::getenv("R3HD_NATIVE_SHADERS");
  const std::filesystem::path path = env && *env ? std::filesystem::path(env) : platform::CacheFolder() / "native_renderer_shaders.bin";
  static std::vector<uint32_t> words;  // lives as long as the program
  std::error_code ec;
  const uintmax_t size = std::filesystem::file_size(path, ec);
  std::FILE* f = ec ? nullptr : platform::Open(path, "rb");
  if (!f) {
    s.error = "no shader pack at " + path.string() + " (tools/native_renderer/make_shader_pack.py)";
    return s;
  }
  words.resize(size_t(size / 4));
  const bool read = std::fread(words.data(), 4, words.size(), f) == words.size();
  std::fclose(f);
  const auto bad = [&] {
    s = {};
    s.error = "the shader pack is damaged or too old: " + path.string();
    return s;
  };
  if (!read || words.size() < 8 || std::memcmp(words.data(), "R3SP", 4) != 0 || words[1] != kPackVersion) return bad();
  size_t at = 8;  // [2] number of shaders, [3] 0, [4..7] key of the sources (for the launcher)
  const auto take = [&](uint32_t bytes) -> const uint8_t* {
    const size_t n = (size_t(bytes) + 3) / 4;
    if (n > words.size() - at) return nullptr;
    const auto* p = reinterpret_cast<const uint8_t*>(words.data() + at);
    at += n;
    return p;
  };
  for (uint32_t i = 0; i < words[2]; ++i) {
    if (words.size() - at < 5) return bad();
    const uint32_t kind = words[at], extra = words[at + 1], nameSize = words[at + 2], ucodeSize = words[at + 3], codeSize = words[at + 4];
    at += 5;
    const uint8_t *name = take(nameSize), *ucode = take(ucodeSize), *code = take(codeSize);
    if (!name || !ucode || !code || !nameSize || name[nameSize - 1] != 0) return bad();
    const ShaderCode c{codeSize ? code : nullptr, codeSize};
    const auto* n = reinterpret_cast<const char*>(name);
    if (kind == 0) s.vs.push_back({n, ucode, ucodeSize, c, extra, {}});
    else if (kind == 1) s.ps.push_back({n, ucode, ucodeSize, c, extra, {}});
    else if (kind == 3 && !s.ps.empty() && !std::strcmp(n, s.ps.back().name)) s.ps.back().solid = c;
    else if (!std::strcmp(n, "r3_shadow_apply")) s.shadowApply = c;
    else if (!std::strcmp(n, "r3_red")) s.red = c;
  }
  if (s.vs.empty() || s.ps.empty() || !s.shadowApply.data || !s.red.data) return bad();
  return s;
}

}  // namespace

const TitleShaderSet& TitleShaders() {
#ifdef R3NR_EMBED_TITLE_SHADERS
  static const TitleShaderSet set = UseVulkan() ? FromPack() : BuiltIn();
#else
  static const TitleShaderSet set = FromPack();
#endif
  return set;
}

}  // namespace r3plume

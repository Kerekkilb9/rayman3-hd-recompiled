// See level_geometry.h.
#include "level_geometry.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <unordered_map>

namespace r3plume {
namespace {

constexpr uint32_t kMaxElements = 512;

bool ReadFile(const std::filesystem::path& path, std::vector<uint8_t>& out) {
#ifdef _WIN32
  FILE* f = _wfopen(path.c_str(), L"rb");
#else
  FILE* f = std::fopen(path.c_str(), "rb");
#endif
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  const long size = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  out.resize(size > 0 ? size_t(size) : 0);
  const bool ok = !out.empty() && std::fread(out.data(), 1, out.size(), f) == out.size();
  std::fclose(f);
  return ok;
}

// One level file and its table of pointer fields. Offsets are raw file offsets; a stored pointer counts from byte 4.
struct File {
  std::vector<uint8_t> b;
  std::unordered_map<uint32_t, int32_t> slots;  // pointer field -> file that it points into
  std::vector<uint32_t> fields;  // the same fields, sorted
  int32_t id = 0;

  bool Has(uint64_t at, uint64_t n) const { return at + n <= b.size(); }
  uint16_t U16(uint32_t o) const { return Has(o, 2) ? uint16_t(b[o] << 8 | b[o + 1]) : uint16_t(0); }
  uint32_t U32(uint32_t o) const {
    return Has(o, 4) ? uint32_t(b[o]) << 24 | uint32_t(b[o + 1]) << 16 | uint32_t(b[o + 2]) << 8 | b[o + 3] : 0u;
  }
  float F32(uint32_t o) const {
    const uint32_t v = U32(o);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
  }
  std::optional<std::pair<int32_t, uint32_t>> Link(uint32_t o) const {
    const auto it = slots.find(o);
    if (it == slots.end() || !Has(o, 4)) return std::nullopt;
    return std::make_pair(it->second, U32(o) + 4);
  }
  std::optional<uint32_t> Ptr(uint32_t o) const {  // only into this file
    const auto t = Link(o);
    if (!t || t->first != id || t->second >= b.size()) return std::nullopt;
    return t->second;
  }

  bool Open(const std::filesystem::path& lvl, const std::filesystem::path& ptr, int32_t fileId) {
    std::vector<uint8_t> p;
    if (!ReadFile(lvl, b) || !ReadFile(ptr, p) || p.size() < 4) return false;
    id = fileId;
    auto word = [&](size_t at) { return uint32_t(p[at]) << 24 | uint32_t(p[at + 1]) << 16 | uint32_t(p[at + 2]) << 8 | p[at + 3]; };
    const uint32_t n = word(0);
    if (n > (p.size() - 4) / 8) return false;
    slots.reserve(n);
    for (uint32_t i = 0; i < n; ++i) slots[word(4 + 8 * size_t(i) + 4) + 4] = int32_t(word(4 + 8 * size_t(i)));
    for (const auto& [field, target] : slots) fields.push_back(field);
    std::sort(fields.begin(), fields.end());
    return true;
  }
};

using Matrix = std::array<double, 16>;  // rows
constexpr Matrix kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

Matrix WorldMatrix(const File& f, uint32_t object) {
  Matrix w = kIdentity;
  std::optional<uint32_t> so = object;
  for (int depth = 0; so && depth < 32; ++depth) {
    if (const auto mp = f.Ptr(*so + 0x20); mp && f.Has(*mp, 0x44)) {
      Matrix r{};
      for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
          for (int k = 0; k < 4; ++k) r[4 * i + j] += double(f.F32(*mp + 4 + 4 * (4 * k + i))) * w[4 * k + j];  // stored by columns
      w = r;
    }
    so = f.Ptr(*so + 0x1C);
  }
  return w;
}

// GAMEDATAbin/<level>; the title writes the name in different cases.
std::filesystem::path FindLevel(const std::filesystem::path& game, const std::string& level) {
  std::error_code ec;
  for (const auto& dir : std::filesystem::directory_iterator(game / "GAMEDATAbin", ec)) {
    std::string name = dir.path().filename().string();
    if (name.size() == level.size() && std::equal(name.begin(), name.end(), level.begin(), [](unsigned char a, unsigned char b) {
          return std::tolower(a) == std::tolower(b);
        }))
      return dir.path();
  }
  return {};
}

}  // namespace

bool ReadLevelGeometry(const std::filesystem::path& game, const std::string& level, LevelGeometry& out) {
  const std::filesystem::path dir = FindLevel(game, level);
  if (dir.empty()) return false;
  const std::string name = dir.filename().string();
  File f;
  if (!f.Open(dir / (name + ".lvl"), dir / (name + ".ptr"), 1)) return false;
  // Materials can lie in the files that a level shares with others.
  File fix, transit;
  fix.Open(dir.parent_path() / "fix.lvl", dir.parent_path() / "fix.ptr", 0);
  transit.Open(dir / "transit.lvl", dir / "transit.ptr", 2);
  const auto opaque = [&](uint32_t element) {  // byte 0x6C of the material: 2 = opaque, 8 = alpha test, 1 / 3 = blended
    const auto mat = f.Link(element);
    if (!mat) return true;
    const File& file = mat->first == 1 ? f : mat->first == 0 ? fix : transit;
    if (!file.Has(mat->second, 0x6D)) return true;
    const uint8_t mode = file.b[mat->second + 0x6C];
    return mode != 8 && mode != 1 && mode != 3;
  };

  out = {};
  out.source = 14695981039346656037ull;
  for (size_t i = 0; i + 8 <= f.b.size(); i += 8) {
    uint64_t v;
    std::memcpy(&v, f.b.data() + i, 8);
    out.source = (out.source ^ v) * 1099511628211ull;
    out.source ^= out.source >> 29;
  }
  std::vector<std::array<double, 3>> world;
  for (const uint32_t field : f.fields) {
    if (field % 4 || field < 4) continue;
    const uint32_t so = field - 4;
    if (!f.Has(so, 0x24)) continue;
    if (const uint32_t type = f.U32(so); type != 0x20 && type != 0x40) continue;
    const auto data = f.Ptr(so + 4);
    const auto physical = data ? f.Ptr(*data) : std::nullopt;
    const auto visual = physical ? f.Ptr(*physical) : std::nullopt;
    if (!visual || f.U16(*visual + 6) != 0 || f.U16(*visual + 4) < 1) continue;
    const auto lods = f.Ptr(*visual + 0xC);
    const auto go = lods ? f.Ptr(*lods) : std::nullopt;  // LOD 0, the most detailed
    if (!go) continue;
    const uint32_t nv = f.U16(*go + 0x24), ne = f.U16(*go + 0x26);
    const auto vo = f.Ptr(*go), types = f.Ptr(*go + 0x10), els = f.Ptr(*go + 0x14);
    if (!nv || !ne || ne > kMaxElements || !vo || !types || !els || !f.Has(*vo, 12ull * nv)) continue;

    const Matrix w = WorldMatrix(f, so);
    world.resize(nv);
    bool finite = true;
    for (uint32_t i = 0; i < nv; ++i) {
      const double v[3] = {f.F32(*vo + 12 * i), f.F32(*vo + 12 * i + 4), f.F32(*vo + 12 * i + 8)};
      for (int r = 0; r < 3; ++r) {
        world[i][r] = w[4 * r] * v[0] + w[4 * r + 1] * v[1] + w[4 * r + 2] * v[2] + w[4 * r + 3];
        finite = finite && std::isfinite(world[i][r]) && std::abs(world[i][r]) < 1e6;
      }
    }
    if (!finite) continue;

    const uint32_t object = uint32_t(out.objects.size());
    bool any = false;
    for (uint32_t i = 0; i < ne; ++i) {
      if (f.U16(*types + 2 * i) != 1) continue;  // 1 = triangles
      const auto el = f.Ptr(*els + 4 * i);
      if (!el) continue;
      const uint32_t nt = f.U16(*el + 4);
      const auto tri = f.Ptr(*el + 0xC);
      if (!nt || !tri || !f.Has(*tri, 6ull * nt)) continue;
      bool valid = true;
      for (uint32_t k = 0; k < 3 * nt && valid; ++k) valid = f.U16(*tri + 2 * k) < nv;
      if (!valid) continue;
      LevelGeometry::Element e;
      e.object = object;
      e.firstTriangle = uint32_t(out.triangles.size());
      e.triangles = nt;
      const auto corner = [&](int k) { return *vo + 12u * f.U16(*tri + 2 * k); };
      e.key = MeshKey(f.b.data() + corner(0), f.b.data() + corner(1), f.b.data() + corner(2));
      for (int c = 0; c < 9; ++c) e.first[c] = f.F32(corner(c / 3) + 4 * (c % 3));
      const uint8_t solid = opaque(*el);
      for (uint32_t t = 0; t < nt; ++t) {
        std::array<float, 9> p;
        for (int c = 0; c < 9; ++c) p[c] = float(world[f.U16(*tri + 6 * t + 2 * (c / 3))][c % 3]);
        out.triangles.push_back(p);
        out.occluder.push_back(solid);
      }
      out.elements.push_back(e);
      any = true;
    }
    if (!any) continue;
    LevelObject o;
    for (int i = 0; i < 12; ++i) o.world[i] = float(w[i]);
    o.identity = w == kIdentity;
    out.objects.push_back(o);
  }
  return !out.elements.empty();
}

}  // namespace r3plume

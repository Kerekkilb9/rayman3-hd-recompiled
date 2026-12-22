// Baked ambient occlusion: how much of the surroundings each piece of a level's surface sees, computed once with rays and
// kept in a sparse grid in the coordinates of the world. No Direct3D here.
//
// The grid: a voxel has six values, one per axis direction, each the average openness of the surfaces that face this way
// and pass near the voxel. So both sides of a thin wall stay apart. A surface with normal n reads the three directions it
// faces, weighted with n * n. Voxels are stored in bricks of 8 x 8 x 8, whose last layer repeats the first one of the next
// brick, so the GPU can filter inside a brick. Only bricks with some occlusion exist; everywhere else the value is 1.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>

#include "level_geometry.h"

namespace r3plume {

constexpr float kAoVoxel = 0.5f;  // units of the title (Rayman is about 2 high)
constexpr int kAoBrick = 8, kAoCells = kAoBrick - 1;  // voxels per axis stored / covered by a brick
constexpr uint32_t kAoBrickBytes = kAoBrick * kAoBrick * kAoBrick * 2 * 4;  // RGBA8: +x +y +z, then a second block -x -y -z

struct BakedAo {
  std::vector<uint32_t> keys;  // per brick: AoBrickKey of its position
  std::vector<uint8_t> texels;  // per brick: kAoBrickBytes, x fastest, then y, z
  std::vector<uint8_t> moving;  // per object of the level: 1 = it moves in the game and was left out
};

// Position of a brick (in bricks) in 10 bits per axis. 0xFFFFFFFF = outside of the range that can be stored.
constexpr uint32_t AoBrickKey(int x, int y, int z) {
  const unsigned a = unsigned(x + 512), b = unsigned(y + 512), c = unsigned(z + 512);
  return (a | b | c) > 1023 ? 0xFFFFFFFFu : a | (b << 10) | (c << 20);
}

// `moving`: objects to leave out, by index. `prepare` runs first on every thread. False if `cancel` was set.
bool BakeOcclusion(const LevelGeometry& level, const std::vector<uint8_t>& moving, unsigned threads,
                   const std::function<void()>& prepare, const std::atomic<bool>& cancel, BakedAo& out);

bool SaveBakedAo(const std::filesystem::path& file, uint64_t source, const BakedAo& ao);
bool LoadBakedAo(const std::filesystem::path& file, uint64_t source, BakedAo& ao);  // false if missing, damaged or of another source

}  // namespace r3plume

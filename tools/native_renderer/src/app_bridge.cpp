// See app_bridge.h.
#include "app_bridge.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/g6p210_aspect.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/gpu_plugin.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/presenter.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

#include "renderer.h"

REXCVAR_DEFINE_STRING(r3hd_renderer, "xenos", "Plume", "Renderer: xenos = emulated GPU, plume = native renderer")
    .allowed({"xenos", "plume"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(plume_aa, true, "Plume", "Edge anti-aliasing (SMAA, HUD untouched)");
REXCVAR_DEFINE_INT32(plume_anisotropy, 16, "Plume", "Anisotropic filtering, 1 = off").range(1, 16);
REXCVAR_DEFINE_BOOL(plume_game_filtering, false, "Plume", "Texture filtering exactly as on the console");
REXCVAR_DEFINE_BOOL(plume_soft_particles, true, "Plume", "Soft particles");
REXCVAR_DEFINE_BOOL(plume_shadows, true, "Plume", "Character shadows");
REXCVAR_DEFINE_INT32(plume_ao, 0, "Plume", "Ambient occlusion: 0 = off, 1 = medium, 2 = high, 3 = ultra, 4 = baked").range(0, 4);
REXCVAR_DEFINE_INT32(plume_ao_strength, 100, "Plume", "Ambient occlusion: strength in percent").range(0, 200);
REXCVAR_DEFINE_BOOL(plume_gamma, true, "Plume", "The game's gamma curve");
REXCVAR_DEFINE_BOOL(plume_vsync, true, "Plume", "V-Sync");
REXCVAR_DEFINE_INT32(plume_resolution_scale, 1, "Plume", "3D resolution: 1280x720 times N, 0 = window size").range(0, 8);

namespace r3port {

bool g_plumeOn = false;

bool DebugMode() {
  static const bool on = [] {
    const char* v = std::getenv("R3HD_NATIVE_DEBUG");
    return v && v[0] == '1';
  }();
  return on;
}

namespace {

constexpr const char* kSettings[] = {"plume_aa",      "plume_anisotropy", "plume_game_filtering", "plume_soft_particles",
                                     "plume_shadows", "plume_gamma",      "plume_vsync",          "plume_resolution_scale",
                                     "plume_ao",      "plume_ao_strength"};
// The settings above that are numbers; the others are switches.
constexpr const char* kNumbers[] = {"plume_anisotropy", "plume_resolution_scale", "plume_ao", "plume_ao_strength"};

int ParseValue(std::string_view v) {
  if (v == "true") return 1;
  if (v == "false") return 0;
  return std::atoi(std::string(v).c_str());
}

int CurrentValue(std::string_view n) {
  if (n == "plume_aa") return REXCVAR_GET(plume_aa);
  if (n == "plume_anisotropy") return REXCVAR_GET(plume_anisotropy);
  if (n == "plume_game_filtering") return REXCVAR_GET(plume_game_filtering);
  if (n == "plume_soft_particles") return REXCVAR_GET(plume_soft_particles);
  if (n == "plume_shadows") return REXCVAR_GET(plume_shadows);
  if (n == "plume_ao") return REXCVAR_GET(plume_ao);
  if (n == "plume_ao_strength") return REXCVAR_GET(plume_ao_strength);
  if (n == "plume_gamma") return REXCVAR_GET(plume_gamma);
  if (n == "plume_vsync") return REXCVAR_GET(plume_vsync);
  return REXCVAR_GET(plume_resolution_scale);
}

// Values of the settings in config/settings/registry.json.
constexpr const char* kAoLevels[] = {"off", "medium", "high", "ultra", "baked"};  // ambient_occlusion -> plume_ao

void ApplySetting(const char* name, int value) {
  SetSetting(name, value);  // so that the settings overlay of the runtime shows it
  r3plume::SetHostOption(name, value);
}

// render_scale: auto, 1, 1.5, 2 or 3. UI thread, and Configure before it.
std::string g_renderScale;
void ApplyRenderScale(const std::string& value) {
  g_renderScale = value;
  if (value == "auto") {
    r3plume::SetHostOption("plume_resolution_auto", 1);
    return;
  }
  ApplySetting("plume_resolution_scale", std::clamp(std::atoi(value.c_str()), 1, 8));
  r3plume::SetHostOption("plume_resolution_1080", value == "1.5");
}

void ApplyAmbientOcclusion(const std::string& value) {
  const auto it = std::find(std::begin(kAoLevels), std::end(kAoLevels), value);
  ApplySetting("plume_ao", it == std::end(kAoLevels) ? 0 : int(it - std::begin(kAoLevels)));
}

// With "Frame Generation" play.ps1 chooses V-Sync, because even pacing needs it.
bool FrameGeneration() {
  const char* v = std::getenv("R3HD_EXP_FRAMEGEN");
  return v && *v;
}

struct RecTexture final : rex::ui::ImmediateTexture {
  RecTexture(uint32_t w, uint32_t h) : ImmediateTexture(w, h) {}
  std::shared_ptr<OverlayTexture> data;
};

// Does not draw but records the ImGui draw list; the renderer thread executes it.
class RecDrawer final : public rex::ui::ImmediateDrawer {
 public:
  std::unique_ptr<rex::ui::ImmediateTexture> CreateTexture(uint32_t width, uint32_t height,
                                                           rex::ui::ImmediateTextureFilter, bool,
                                                           const uint8_t* data) override {
    if (!width || !height) return nullptr;
    auto t = std::make_unique<RecTexture>(width, height);
    t->data = std::make_shared<OverlayTexture>();
    t->data->id = ++next_id_;
    t->data->width = width;
    t->data->height = height;
    t->data->rgba.resize(size_t(width) * height * 4);
    if (data) std::memcpy(t->data->rgba.data(), data, t->data->rgba.size());
    return t;
  }

  void Begin(rex::ui::UIDrawContext& context, float width, float height) override {
    ImmediateDrawer::Begin(context, width, height);
    frame_ = std::make_shared<OverlayFrame>();
    frame_->pixelW = context.render_target_width();
    frame_->pixelH = context.render_target_height();
    frame_->width = width > 0 ? width : float(frame_->pixelW);
    frame_->height = height > 0 ? height : float(frame_->pixelH);
  }

  void BeginDrawBatch(const rex::ui::ImmediateDrawBatch& batch) override {
    static_assert(sizeof(OverlayVertex) == sizeof(rex::ui::ImmediateVertex));
    batch_ = batch;
    base_ = uint32_t(frame_->vertices.size());
    const auto* v = reinterpret_cast<const OverlayVertex*>(batch.vertices);
    frame_->vertices.insert(frame_->vertices.end(), v, v + batch.vertex_count);
  }

  void Draw(const rex::ui::ImmediateDraw& draw) override {
    if (draw.primitive_type != rex::ui::ImmediatePrimitiveType::kTriangles || draw.count <= 0) return;
    OverlayItem item;
    const float sx = float(frame_->pixelW) / frame_->width, sy = float(frame_->pixelH) / frame_->height;
    item.clip[2] = int32_t(frame_->pixelW);
    item.clip[3] = int32_t(frame_->pixelH);
    if (draw.scissor) {
      item.clip[0] = std::max(0, int32_t(draw.scissor_left * sx));
      item.clip[1] = std::max(0, int32_t(draw.scissor_top * sy));
      item.clip[2] = std::min(item.clip[2], int32_t(draw.scissor_right * sx + 0.5f));
      item.clip[3] = std::min(item.clip[3], int32_t(draw.scissor_bottom * sy + 0.5f));
      if (item.clip[2] <= item.clip[0] || item.clip[3] <= item.clip[1]) return;
    }
    item.firstIndex = uint32_t(frame_->indices.size());
    item.indexCount = uint32_t(draw.count);
    for (int i = 0; i < draw.count; ++i) {
      const int at = draw.index_offset + i;
      if (batch_.indices && at >= batch_.index_count) return;
      frame_->indices.push_back(base_ + uint32_t(draw.base_vertex) + (batch_.indices ? batch_.indices[at] : uint32_t(at)));
    }
    if (draw.texture) item.texture = static_cast<RecTexture*>(draw.texture)->data;
    frame_->items.push_back(std::move(item));
  }

  void EndDrawBatch() override { batch_ = {}; }

  std::shared_ptr<OverlayFrame> Take() { return std::move(frame_); }

 private:
  uint64_t next_id_ = 0;
  uint32_t base_ = 0;
  rex::ui::ImmediateDrawBatch batch_{};
  std::shared_ptr<OverlayFrame> frame_;
};

// Only the UI thread changes these (under the lock); the renderer thread reads them under the lock.
std::mutex g_mu;
rex::ui::Window* g_window = nullptr;
rex::ui::WindowedAppContext* g_context = nullptr;
rex::ui::ImGuiDrawer* g_imgui = nullptr;
RecDrawer* g_drawer = nullptr;
void* g_hwnd = nullptr;
bool g_requested = false;
std::chrono::steady_clock::time_point g_requestedAt{};
std::shared_ptr<const OverlayFrame> g_latest;

void BuildOverlay() {  // UI thread
  std::shared_ptr<OverlayFrame> frame;
  if (g_imgui && g_drawer && g_window) {
    g_drawer->Take();
    const uint32_t w = g_window->GetActualPhysicalWidth(), h = g_window->GetActualPhysicalHeight();
    if (w && h) {
      rex::ui::AppUIDrawContext context(w, h);
      g_imgui->Draw(context);
      if (g_drawer) frame = g_drawer->Take();
      if (frame && frame->items.empty()) frame.reset();
    }
  }
  std::lock_guard<std::mutex> l(g_mu);
  g_latest = std::move(frame);
  g_requested = false;
}

}  // namespace

void Configure(rex::RuntimeConfig& config) {
  std::string renderer = REXCVAR_GET(r3hd_renderer);
  if (const char* env = std::getenv("R3HD_RENDERER"); env && *env && !rex::cvar::HasNonDefaultValue("r3hd_renderer"))
    renderer = env;
  if (renderer != "plume" || config.graphics) {
    REXLOG_INFO("R3PLUME renderer=xenos");
    return;
  }
  config.graphics = rex::system::LoadGpuPlugin("xenos", "null");
  if (!config.graphics) {
    REXLOG_ERROR("R3PLUME null GPU backend not available, the emulated renderer stays");
    return;
  }
  for (const char* name : kSettings) {
    if (rex::cvar::HasNonDefaultValue(name)) r3plume::SetHostOption(name, CurrentValue(name));
    rex::cvar::RegisterChangeCallback(
        name, [](std::string_view n, std::string_view v) { r3plume::SetHostOption(n, ParseValue(v)); });
  }
  // "V-Sync" and "Rendering resolution" of PC Settings are applied by the emulated renderer's own code, so play.ps1
  // passes them to the native one separately. "Ambient Occlusion" exists only here.
  if (const char* v = std::getenv("R3HD_NATIVE_VSYNC"); v && *v) {
    ApplySetting("plume_vsync", std::strcmp(v, "off") != 0);
  }
  if (const char* v = std::getenv("R3HD_NATIVE_SCALE"); v && *v) ApplyRenderScale(v);
  if (const char* v = std::getenv("R3HD_NATIVE_AO"); v && *v) ApplyAmbientOcclusion(v);
  g_plumeOn = true;
  REXLOG_WARN("R3PLUME renderer=plume (native, no GPU emulation)");
}

std::unique_ptr<rex::ui::ImmediateDrawer> CreateDrawer(rex::ui::Window* window, rex::ui::WindowedAppContext& context) {
  if (!g_plumeOn || !window) return nullptr;
  auto drawer = std::make_unique<RecDrawer>();
  std::lock_guard<std::mutex> l(g_mu);
  g_window = window;
  g_context = &context;
  g_drawer = drawer.get();
  g_hwnd = window->GetNativeWindowHandle();
  return drawer;
}

void AttachOverlays(rex::ui::ImGuiDrawer* drawer) {
  std::lock_guard<std::mutex> l(g_mu);
  g_imgui = g_drawer ? drawer : nullptr;
}

std::map<std::string, std::string> LiveSettings() {
  if (!g_plumeOn) return {};
  std::map<std::string, std::string> out;
  out["ambient_occlusion"] = kAoLevels[std::clamp(REXCVAR_GET(plume_ao), 0, 4)];
  out["render_scale"] = g_renderScale.empty() ? std::to_string(REXCVAR_GET(plume_resolution_scale)) : g_renderScale;
  if (!FrameGeneration()) out["display_vsync"] = REXCVAR_GET(plume_vsync) ? "on" : "off";
  return out;
}

void SetLiveSetting(const std::string& key, const std::string& value) {
  if (key == "ambient_occlusion") ApplyAmbientOcclusion(value);
  else if (key == "render_scale") ApplyRenderScale(value);
  else if (key == "display_vsync") ApplySetting("plume_vsync", value == "on");
}

std::filesystem::path GameFolder() {
  const rex::Runtime* runtime = rex::Runtime::instance();
  return runtime ? runtime->game_data_root() : std::filesystem::path();
}

void Shutdown() {
  std::lock_guard<std::mutex> l(g_mu);
  g_imgui = nullptr;
  g_drawer = nullptr;
  g_context = nullptr;
  g_window = nullptr;
  g_latest.reset();
}

void* GameWindow() {
  std::lock_guard<std::mutex> l(g_mu);
  return g_hwnd;
}

void SetSurface(uint32_t width, uint32_t height) { R3HDAspectUpdateSurface(width, height); }

float AspectY() { return R3HDAspectProjectionYScale(); }

float SurfaceAspectY(uint32_t width, uint32_t height) {
  static const g6p210::Mode mode = g6p210::ParseMode(std::getenv("R3HD_ASPECT_RATIO"));
  return g6p210::ComputeYScale(mode, width, height, false);
}

bool SetSetting(const char* name, int value) {
  const bool number = std::any_of(std::begin(kNumbers), std::end(kNumbers), [&](const char* n) { return !std::strcmp(name, n); });
  return rex::cvar::SetFlagByName(name, number ? std::to_string(value) : std::string(value ? "true" : "false"));
}

std::shared_ptr<const OverlayFrame> Overlay() {
  std::lock_guard<std::mutex> l(g_mu);
  const auto now = std::chrono::steady_clock::now();
  if (g_context && g_imgui && !g_requested && now - g_requestedAt >= std::chrono::milliseconds(8)) {
    g_requestedAt = now;
    g_requested = g_context->CallInUIThreadDeferred(BuildOverlay);
  }
  return g_latest;
}

}  // namespace r3port

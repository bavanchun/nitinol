#pragma once

#include "render/core/renderer.h"
#include "render/layer_cache.h"
#include "render/text/cairo_glyph_renderer.h"
#include "render/text/cairo_text_renderer.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class GlSharedContext;
class LayerNode;
class Node;
class RenderBackend;
class RenderFramebuffer;
class RenderTarget;
enum class RenderGraphicsResetStatus;
struct Mat3;

class RenderContext {
public:
  RenderContext();
  ~RenderContext();

  RenderContext(const RenderContext&) = delete;
  RenderContext& operator=(const RenderContext&) = delete;

  void initialize(GlSharedContext& shared);
  void cleanup();
  void prepareForGraphicsReset();
  void restoreAfterGraphicsReset(GlSharedContext& shared);
  void finishGraphicsResetRecovery() noexcept { m_graphicsResetPending = false; }

  // overlay renders after sceneRoot in surface coordinates, for content that must cover the whole scene.
  void renderScene(RenderTarget& target, Node* sceneRoot, Node* overlay = nullptr);
  // Renders a scene into an offscreen framebuffer instead of a surface, with the context current
  // surfacelessly. logicalWidth x logicalHeight maps onto the whole framebuffer; renderScale is the
  // content scale used to rasterize text. Used by headless tests; leaves the framebuffer bound.
  // Returns false when the context could not be made current.
  bool renderSceneToFramebuffer(
      RenderFramebuffer& framebuffer, Node* sceneRoot, float logicalWidth, float logicalHeight, float renderScale
  );
  // Returns false if the surface could not be made current (e.g. teardown);
  // best-effort callers may ignore it, render paths must skip the frame.
  bool makeCurrent(RenderTarget& target);
  void releaseSurfaceLayers(const RenderTarget& target);
  void setTextFontFamily(std::string family);
  // Default multiplier for every text size, for targets without their own (RenderTarget::setTextScale).
  // Clamped by clampTextScale(). Bumps the text metrics generation.
  void setTextScale(float scale);
  float textScale() const noexcept { return m_textScale; }
  // Clamps a text scale to [0.5, 3]; non-finite values become 1.
  static float clampTextScale(float scale) noexcept;
  void setTextBaseDirection(bool rtl);
  void notifyFontConfigChanged();

  // Request that uploaded text- and icon-glyph textures be dropped and
  // re-rasterized. The drop is deferred to the next renderScene so it runs with
  // the context current. Used to recover from GPU memory loss across
  // suspend/resume.
  void invalidateGlyphTexturesNextFrame() noexcept {
    ++m_glyphTextureGeneration;
    m_glyphTexturesDirty = true;
  }
  void invalidateGpuResourcesNextFrame() noexcept;

  // Offscreen layer resources (LayerNode). Entries of destroyed nodes are released every frame.
  const LayerCache& layerCache() const noexcept { return m_layerCache; }

  RenderBackend& backend() noexcept { return *m_backend; }
  const RenderBackend& backend() const noexcept { return *m_backend; }

  // Texture/text-generation access for ScaledRenderer views and graphics-lifecycle owners.
  TextureManager& textureManager();
  void setAsyncTextureCache(AsyncTextureCache* cache) noexcept { m_asyncTextureCache = cache; }
  AsyncTextureCache* asyncTextureCache() const noexcept { return m_asyncTextureCache; }
  std::uint64_t textMetricsGeneration() const noexcept { return m_textMetricsGeneration; }

private:
  friend class ScaledRenderer;

  // Scale-parameterized measurement/text ops. ScaledRenderer forwards here with
  // an explicit scale; no call mutates any shared render scale.
  TextMetrics measureTextScaled(
      float scale, std::string_view text, float fontSize, const TextFont& font, float maxWidth, int maxLines,
      TextAlign align, TextEllipsize ellipsize, bool useMarkup
  );
  TextMetrics measureFontScaled(float scale, float fontSize, const TextFont& font);
  void measureTextCursorStopsScaled(
      float scale, std::string_view text, float fontSize, const std::vector<std::size_t>& byteOffsets,
      std::vector<float>& outStops, const TextFont& font
  );
  void measureTextCursorStopsWrappedScaled(
      float scale, std::string_view text, float fontSize, const std::vector<std::size_t>& byteOffsets, float maxWidth,
      std::vector<TextCursorStop>& outStops, const TextFont& font
  );
  void measureTextCharSpansScaled(
      float scale, std::string_view text, float fontSize, const std::vector<std::size_t>& byteOffsets,
      std::vector<TextCharSpan>& outSpans, const TextFont& font
  );
  TextMetrics measureGlyphScaled(float scale, char32_t codepoint, float fontSize);

  bool makeCurrentNoSurface();
  void handleGraphicsReset(RenderGraphicsResetStatus status);
  void renderNode(
      float renderScale, const Node* node, const Mat3& parentTransform, float parentOpacity, float sw, float sh,
      float bw, float bh, float clipLeft, float clipTop, float clipRight, float clipBottom, bool hasClip,
      bool ignoreNodeOpacity, bool parentPaintContained
  );
  void renderLayer(
      float renderScale, const LayerNode* layer, const Mat3& worldTransform, float opacity, float sw, float sh,
      float bw, float bh, float boundsLeft, float boundsTop, float boundsRight, float boundsBottom, float clipLeft,
      float clipTop, float clipRight, float clipBottom, bool hasClip, bool paintContained
  );
  // Draws the layer's children (never its mask) in zIndex order, as renderNode would for a plain node.
  void renderLayerChildren(
      float renderScale, const LayerNode* layer, const Mat3& worldTransform, float opacity, float sw, float sh,
      float bw, float bh, float clipLeft, float clipTop, float clipRight, float clipBottom, bool hasClip,
      bool paintContained
  );
  void bindTarget(const RenderFramebuffer* framebuffer, std::uint32_t width, std::uint32_t height);

  // Framebuffer the scene is drawing into: nullptr for the surface. Layers push their own.
  struct TargetState {
    const RenderFramebuffer* framebuffer = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
  };

  // Pushes a target on the stack for its lifetime and pops it again, also when an exception unwinds. The
  // surface constructor additionally records the surface the layers belong to, restoring the previous one.
  class TargetScope {
  public:
    TargetScope(RenderContext& context, TargetState state);
    TargetScope(RenderContext& context, TargetState state, const RenderTarget* surface);
    ~TargetScope();
    TargetScope(const TargetScope&) = delete;
    TargetScope& operator=(const TargetScope&) = delete;

  private:
    RenderContext& m_context;
    std::size_t m_depth;
    const RenderTarget* m_previousSurface;
  };

  std::unique_ptr<RenderBackend> m_backend;
  CairoTextRenderer m_textRenderer;
  CairoGlyphRenderer m_glyphRenderer;
  std::string m_textFontFamily = "sans-serif";
  float m_textScale = 1.0F;
  // Text scale of the target being drawn; valid only during renderScene.
  float m_frameTextScale = 1.0F;
  bool m_textBaseDirRtl = false;
  std::uint64_t m_textMetricsGeneration = 1;
  std::uint64_t m_gpuResourceGeneration = 0;
  std::uint64_t m_glyphTextureGeneration = 0;
  bool m_glyphTexturesDirty = false;
  bool m_graphicsResetPending = false;
  GlSharedContext* m_shared = nullptr;
  AsyncTextureCache* m_asyncTextureCache = nullptr;
  LayerCache m_layerCache;
  std::vector<TargetState> m_targetStack;
  const RenderTarget* m_layerSurface = nullptr;
};

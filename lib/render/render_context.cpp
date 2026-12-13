#include "render/render_context.h"

#include "core/files/resource_paths.h"
#include "core/log.h"
#include "core/ui_phase.h"
#include "render/backend/render_backend.h"
#include "render/core/texture_handle.h"
#include "render/core/texture_manager.h"
#include "render/gl_shared_context.h"
#include "render/programs/layer_composite_program.h"
#include "render/render_target.h"
#include "render/scene/custom_draw_node.h"
#include "render/scene/glyph_node.h"
#include "render/scene/image_node.h"
#include "render/scene/layer_node.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"
#include "render/scene/spinner_node.h"
#include "render/scene/text_node.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

namespace {

  constexpr Logger kLog("render");
  constexpr float kSlowRenderOperationDebugMs = 50.0F;
  constexpr float kSlowRenderOperationWarnMs = 1000.0F;
  constexpr float kPaintCullSlack = 16.0F;
  constexpr float kAxisAlignedEpsilon = 0.0001F;

  bool isAxisAligned(const Mat3& transform) {
    return std::abs(transform.m[1]) <= kAxisAlignedEpsilon && std::abs(transform.m[3]) <= kAxisAlignedEpsilon;
  }

  float snapToBufferPixel(float value, float scale) {
    const float safeScale = std::max(1.0F, scale);
    return std::round(value * safeScale) / safeScale;
  }

} // namespace

namespace {

  float elapsedSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
  }

  template <typename... Args> void logSlowRenderOperation(float ms, std::format_string<Args...> fmt, Args&&... args) {
    if (ms >= kSlowRenderOperationWarnMs) {
      kLog.warn(fmt, std::forward<Args>(args)...);
    } else if (ms >= kSlowRenderOperationDebugMs) {
      kLog.debug(fmt, std::forward<Args>(args)...);
    }
  }

  RenderScissor
  scissorForClip(float sw, float sh, float bw, float bh, float left, float top, float right, float bottom) {
    const float scaleX = sw > 0.0F ? bw / sw : 1.0F;
    const float scaleY = sh > 0.0F ? bh / sh : 1.0F;
    const auto clampX = [bw](std::int32_t value) {
      return std::clamp(value, std::int32_t{0}, static_cast<std::int32_t>(std::ceil(bw)));
    };
    const auto clampY = [bh](std::int32_t value) {
      return std::clamp(value, std::int32_t{0}, static_cast<std::int32_t>(std::ceil(bh)));
    };

    // Round clip edges independently in buffer space. Rounding the size after
    // flooring the origin can drop the final column/row for fractional origins.
    const std::int32_t x0 = clampX(static_cast<std::int32_t>(std::floor(left * scaleX)));
    const std::int32_t x1 = clampX(static_cast<std::int32_t>(std::ceil(right * scaleX)));
    const std::int32_t y0 = clampY(static_cast<std::int32_t>(std::floor((sh - bottom) * scaleY)));
    const std::int32_t y1 = clampY(static_cast<std::int32_t>(std::ceil((sh - top) * scaleY)));
    return RenderScissor{
        .x = x0,
        .y = y0,
        .width = std::max(std::int32_t{0}, x1 - x0),
        .height = std::max(std::int32_t{0}, y1 - y0),
    };
  }

  Mat3 nodeLocalTransform(const Node* node) {
    const float cx = node->transformOriginX();
    const float cy = node->transformOriginY();
    return Mat3::translation(node->x() + node->translateX(), node->y() + node->translateY())
        * Mat3::translation(cx, cy)
        * Mat3::rotation(node->rotation())
        * Mat3::scale(node->scaleX(), node->scaleY())
        * Mat3::translation(-cx, -cy);
  }

} // namespace

RenderContext::RenderContext() = default;

RenderContext::~RenderContext() { cleanup(); }

void RenderContext::initialize(GlSharedContext& shared) {
  cleanup();
  m_shared = &shared;
  m_backend = createDefaultRenderBackend();
  m_backend->initialize(shared);

  // Pango handles font fallback via Fontconfig automatically — no explicit chain.
  m_backend->textureManager().probeExtensions();
  m_textRenderer.initialize(m_backend.get(), &m_backend->textureManager());
  m_glyphRenderer.initialize(
      paths::libraryAssetPath("fonts/noctalia-tabler.ttf").string(), m_backend.get(), &m_backend->textureManager()
  );
  m_textRenderer.setFontFamily(m_textFontFamily);
  m_textRenderer.setBaseDirection(m_textBaseDirRtl);
  ++m_textMetricsGeneration;
  m_graphicsResetPending = false;
}

void RenderContext::restoreAfterGraphicsReset(GlSharedContext& shared) {
  if (m_backend == nullptr) {
    throw std::runtime_error("cannot restore an uninitialized render context");
  }
  m_shared = &shared;
  m_backend->initialize(shared);
  m_backend->textureManager().probeExtensions();
  invalidateGpuResourcesNextFrame();
}

void RenderContext::prepareForGraphicsReset() {
  if (m_backend == nullptr) {
    return;
  }

  m_textRenderer.abandonGlyphTextures();
  m_glyphRenderer.abandonGlyphTextures();
  m_layerCache.abandonAll();
  m_backend->abandonAfterGraphicsReset();
}

bool RenderContext::makeCurrentNoSurface() {
  if (m_backend == nullptr || m_graphicsResetPending) {
    return false;
  }
  return m_backend->makeCurrentNoSurface();
}

bool RenderContext::makeCurrent(RenderTarget& target) {
  return m_backend != nullptr && !m_graphicsResetPending && m_backend->makeCurrent(target);
}

void RenderContext::setTextFontFamily(std::string family) {
  if (family.empty()) {
    family = "sans-serif";
  }
  if (m_textFontFamily == family) {
    return;
  }
  makeCurrentNoSurface();
  m_textFontFamily = std::move(family);
  m_textRenderer.setFontFamily(m_textFontFamily);
  ++m_textMetricsGeneration;
}

float RenderContext::clampTextScale(float scale) noexcept {
  return std::isfinite(scale) ? std::clamp(scale, 0.5F, 3.0F) : 1.0F;
}

void RenderContext::setTextScale(float scale) {
  scale = clampTextScale(scale);
  if (m_textScale == scale) {
    return;
  }
  m_textScale = scale;
  ++m_textMetricsGeneration;
}

void RenderContext::setTextBaseDirection(bool rtl) {
  if (m_textBaseDirRtl == rtl) {
    return;
  }
  makeCurrentNoSurface();
  m_textBaseDirRtl = rtl;
  m_textRenderer.setBaseDirection(rtl);
  ++m_textMetricsGeneration;
}

void RenderContext::notifyFontConfigChanged() {
  m_textRenderer.notifyFontConfigChanged();
  ++m_textMetricsGeneration;
}

RenderContext::TargetScope::TargetScope(RenderContext& context, TargetState state)
    : m_context(context), m_depth(context.m_targetStack.size()), m_previousSurface(context.m_layerSurface) {
  m_context.m_targetStack.push_back(state);
}

RenderContext::TargetScope::TargetScope(RenderContext& context, TargetState state, const RenderTarget* surface)
    : TargetScope(context, state) {
  m_context.m_layerSurface = surface;
}

RenderContext::TargetScope::~TargetScope() {
  m_context.m_targetStack.resize(m_depth);
  m_context.m_layerSurface = m_previousSurface;
}

void RenderContext::renderScene(RenderTarget& target, Node* sceneRoot, Node* overlay) {
  if (m_backend == nullptr || m_graphicsResetPending) {
    return;
  }
  const auto totalStart = std::chrono::steady_clock::now();
  if (!m_backend->beginFrame(target)) {
    return;
  }
  m_layerCache.collect();
  const float renderScale = target.contentScale();
  m_frameTextScale = target.textScale().value_or(m_textScale);

  for (Node* root : {sceneRoot, overlay}) {
    if (root != nullptr && m_gpuResourceGeneration != 0 && root->gpuResourceGeneration() != m_gpuResourceGeneration) {
      root->invalidateGpuResources(target.renderer(), m_gpuResourceGeneration);
    }
  }

  if (m_glyphTexturesDirty) {
    m_textRenderer.invalidateGlyphTextures();
    m_glyphRenderer.invalidateGlyphTextures();
    m_glyphTexturesDirty = false;
  }

  const auto drawStart = std::chrono::steady_clock::now();
  {
    UiPhaseScope renderPhase(UiPhase::Render);
    const auto sw = static_cast<float>(target.logicalWidth());
    const auto sh = static_cast<float>(target.logicalHeight());
    const auto bw = static_cast<float>(target.bufferWidth());
    const auto bh = static_cast<float>(target.bufferHeight());
    const TargetScope scope(*this, {nullptr, target.bufferWidth(), target.bufferHeight()}, &target);
    for (const Node* root : {sceneRoot, overlay}) {
      if (root != nullptr) {
        renderNode(renderScale, root, Mat3::identity(), 1.0F, sw, sh, bw, bh, 0.0F, 0.0F, sw, sh, false, false, false);
      }
    }
  }
  float ms = elapsedSince(drawStart);
  logSlowRenderOperation(
      ms, "scene draw took {:.1F}ms ({}x{} logical, {}x{} buffer)", ms, target.logicalWidth(), target.logicalHeight(),
      target.bufferWidth(), target.bufferHeight()
  );

  m_backend->endFrame(target);
  const RenderGraphicsResetStatus resetStatus = m_backend->graphicsResetStatus();
  ms = elapsedSince(totalStart);
  logSlowRenderOperation(ms, "renderScene took {:.1F}ms total", ms);
  if (resetStatus != RenderGraphicsResetStatus::NoError) {
    handleGraphicsReset(resetStatus);
  }
}

void RenderContext::releaseSurfaceLayers(const RenderTarget& target) {
  if (m_layerCache.detachTarget(target) && makeCurrentNoSurface()) {
    m_layerCache.collect();
  }
}

bool RenderContext::renderSceneToFramebuffer(
    RenderFramebuffer& framebuffer, Node* sceneRoot, float logicalWidth, float logicalHeight, float renderScale
) {
  if (m_backend == nullptr
      || m_graphicsResetPending
      || !framebuffer.valid()
      || !std::isfinite(logicalWidth)
      || logicalWidth <= 0.0F
      || !std::isfinite(logicalHeight)
      || logicalHeight <= 0.0F
      || !std::isfinite(renderScale)
      || renderScale <= 0.0F
      || !m_backend->makeCurrentNoSurface()) {
    return false;
  }
  m_layerCache.collect();
  m_frameTextScale = m_textScale;
  if (m_glyphTexturesDirty) {
    m_textRenderer.invalidateGlyphTextures();
    m_glyphRenderer.invalidateGlyphTextures();
    m_glyphTexturesDirty = false;
  }

  const auto bw = static_cast<float>(framebuffer.width());
  const auto bh = static_cast<float>(framebuffer.height());
  UiPhaseScope renderPhase(UiPhase::Render);
  const TargetScope scope(*this, {&framebuffer, framebuffer.width(), framebuffer.height()});
  bindTarget(&framebuffer, framebuffer.width(), framebuffer.height());
  m_backend->setBlendMode(RenderBlendMode::PremultipliedAlpha);
  m_backend->disableScissor();
  m_backend->clear(rgba(0.0F, 0.0F, 0.0F, 0.0F));
  if (sceneRoot != nullptr) {
    renderNode(
        renderScale, sceneRoot, Mat3::identity(), 1.0F, logicalWidth, logicalHeight, bw, bh, 0.0F, 0.0F, logicalWidth,
        logicalHeight, false, false, false
    );
  }
  return true;
}

TextMetrics RenderContext::measureTextScaled(
    float scale, std::string_view text, float fontSize, const TextFont& font, float maxWidth, int maxLines,
    TextAlign align, TextEllipsize ellipsize, bool useMarkup
) {
  auto m = m_textRenderer.measure(scale, text, fontSize, font, maxWidth, maxLines, align, ellipsize, useMarkup);
  return TextMetrics{
      .width = m.width,
      .left = m.left,
      .right = m.right,
      .top = m.top,
      .bottom = m.bottom,
      .inkTop = m.inkTop,
      .inkBottom = m.inkBottom,
      .inkLeft = m.inkLeft,
      .inkRight = m.inkRight,
      .lineCount = m.lineCount,
      .alignOffsetX = m.alignOffsetX
  };
}

TextMetrics RenderContext::measureFontScaled(float scale, float fontSize, const TextFont& font) {
  auto m = m_textRenderer.measureFont(scale, fontSize, font);
  return TextMetrics{
      .width = m.width,
      .left = m.left,
      .right = m.right,
      .top = m.top,
      .bottom = m.bottom,
      .inkTop = m.inkTop,
      .inkBottom = m.inkBottom,
      .inkLeft = m.inkLeft,
      .inkRight = m.inkRight,
      .capHeight = m.capHeight,
      .lineAscent = m.lineAscent,
      .lineDescent = m.lineDescent
  };
}

void RenderContext::measureTextCursorStopsScaled(
    float scale, std::string_view text, float fontSize, const std::vector<std::size_t>& byteOffsets,
    std::vector<float>& outStops, const TextFont& font
) {
  m_textRenderer.measureCursorStops(scale, text, fontSize, byteOffsets, outStops, font);
}

void RenderContext::measureTextCursorStopsWrappedScaled(
    float scale, std::string_view text, float fontSize, const std::vector<std::size_t>& byteOffsets, float maxWidth,
    std::vector<TextCursorStop>& outStops, const TextFont& font
) {
  m_textRenderer.measureCursorStopsWrapped(scale, text, fontSize, byteOffsets, maxWidth, outStops, font);
}

void RenderContext::measureTextCharSpansScaled(
    float scale, std::string_view text, float fontSize, const std::vector<std::size_t>& byteOffsets,
    std::vector<TextCharSpan>& outSpans, const TextFont& font
) {
  m_textRenderer.measureCharSpans(scale, text, fontSize, byteOffsets, outSpans, font);
}

TextMetrics RenderContext::measureGlyphScaled(float scale, char32_t codepoint, float fontSize) {
  auto m = m_glyphRenderer.measureGlyph(scale, codepoint, fontSize);
  return TextMetrics{
      .width = m.width,
      .left = m.left,
      .right = m.right,
      .top = m.top,
      .bottom = m.bottom,
      .inkTop = m.top,
      .inkBottom = m.bottom,
      .inkLeft = m.left,
      .inkRight = m.right
  };
}

TextureManager& RenderContext::textureManager() {
  makeCurrentNoSurface();
  return m_backend->textureManager();
}

void RenderContext::invalidateGpuResourcesNextFrame() noexcept {
  ++m_gpuResourceGeneration;
  invalidateGlyphTexturesNextFrame();
}

void RenderContext::handleGraphicsReset(RenderGraphicsResetStatus status) {
  if (m_graphicsResetPending) {
    return;
  }
  m_graphicsResetPending = true;
  m_shared->reportGraphicsReset(status, "render");
}

void RenderContext::renderNode(
    float renderScale, const Node* node, const Mat3& parentTransform, float parentOpacity, float sw, float sh, float bw,
    float bh, float clipLeft, float clipTop, float clipRight, float clipBottom, bool hasClip, bool ignoreNodeOpacity,
    bool parentPaintContained
) {
  if (!node->visible()) {
    return;
  }

  const Mat3 worldTransform = parentTransform * nodeLocalTransform(node);
  const float effectiveOpacity = ignoreNodeOpacity ? parentOpacity : parentOpacity * node->opacity();
  float boundsLeft = 0.0F;
  float boundsTop = 0.0F;
  float boundsRight = 0.0F;
  float boundsBottom = 0.0F;
  Node::transformedBounds(node, worldTransform, boundsLeft, boundsTop, boundsRight, boundsBottom);

  const bool paintContained = parentPaintContained || node->paintContained();
  if (paintContained
      && hasClip
      && node->type() != NodeType::RenderProxy
      && node->width() > 0.0F
      && node->height() > 0.0F
      && (boundsRight + kPaintCullSlack <= clipLeft
          || boundsLeft - kPaintCullSlack >= clipRight
          || boundsBottom + kPaintCullSlack <= clipTop
          || boundsTop - kPaintCullSlack >= clipBottom)) {
    return;
  }

  if (hasClip) {
    m_backend->setScissor(scissorForClip(sw, sh, bw, bh, clipLeft, clipTop, clipRight, clipBottom));
  } else {
    m_backend->disableScissor();
  }

  switch (node->type()) {
  case NodeType::Rect: {
    const auto* rect = static_cast<const RectNode*>(node);
    auto style = rect->style();
    style.fill.a *= effectiveOpacity;
    style.border.a *= effectiveOpacity;
    for (auto& stop : style.gradientStops) {
      stop.color.a *= effectiveOpacity;
    }
    m_backend->drawRect(sw, sh, node->width(), node->height(), style, worldTransform);
    break;
  }
  case NodeType::Text: {
    const auto* text = static_cast<const TextNode*>(node);
    if (!text->text().empty()) {
      const TextFont& font = text->font();
      if (text->hasShadow()) {
        auto shadowColor = text->shadowColor();
        shadowColor.a *= effectiveOpacity;
        const Mat3 shadowTransform = worldTransform * Mat3::translation(text->shadowOffsetX(), text->shadowOffsetY());
        m_textRenderer.draw(
            renderScale, sw, sh, 0.0F, 0.0F, text->text(), text->fontSize() * m_frameTextScale, shadowColor,
            shadowTransform, font, text->maxWidth(), text->maxLines(), text->textAlign(), text->ellipsize(),
            text->useMarkup(), {bw / sw, bh / sh}
        );
      }
      auto color = text->color();
      color.a *= effectiveOpacity;
      m_textRenderer.draw(
          renderScale, sw, sh, 0.0F, 0.0F, text->text(), text->fontSize() * m_frameTextScale, color, worldTransform,
          font, text->maxWidth(), text->maxLines(), text->textAlign(), text->ellipsize(), text->useMarkup(),
          {bw / sw, bh / sh}
      );
    }
    break;
  }
  case NodeType::Image: {
    const auto* img = static_cast<const ImageNode*>(node);
    if (img->textureId() != 0) {
      // Rotated or skewed transforms keep their fractional origin; snapping them jumps whole pixels per frame.
      Mat3 imageTransform = worldTransform;
      if (isAxisAligned(imageTransform)) {
        // Snap to the target's real pixel grid (buffer / logical), as text does. Inside a layer that grid is the
        // surface's grid shifted by whole pixels, so layered and direct images land on the same pixels.
        imageTransform.m[6] = snapToBufferPixel(imageTransform.m[6], sw > 0.0F ? bw / sw : renderScale);
        imageTransform.m[7] = snapToBufferPixel(imageTransform.m[7], sh > 0.0F ? bh / sh : renderScale);
      }
      m_backend->drawImage(
          RenderImageDraw{
              .texture = img->textureId(),
              .surfaceWidth = sw,
              .surfaceHeight = sh,
              .width = node->width(),
              .height = node->height(),
              .tint = img->tint(),
              .saturation = img->saturation(),
              .monochromeTint = img->monochromeTint(),
              .alphaMaskTint = img->alphaMaskTint(),
              .opacity = effectiveOpacity,
              .radius = img->radius(),
              .borderColor = img->borderColor(),
              .borderWidth = img->borderWidth(),
              .fitMode = static_cast<RenderImageFitMode>(img->fitMode()),
              .textureWidth = static_cast<float>(img->textureWidth()),
              .textureHeight = static_cast<float>(img->textureHeight()),
              .transform = imageTransform,
              .scrim = img->scrim(),
          }
      );
    }
    break;
  }
  case NodeType::Glyph: {
    const auto* icon = static_cast<const GlyphNode*>(node);
    if (icon->codepoint() != 0) {
      if (icon->hasShadow()) {
        auto shadowColor = icon->shadowColor();
        shadowColor.a *= effectiveOpacity;
        const Mat3 shadowTransform = worldTransform * Mat3::translation(icon->shadowOffsetX(), icon->shadowOffsetY());
        m_glyphRenderer.drawGlyph(
            renderScale, sw, sh, 0.0F, 0.0F, icon->codepoint(), icon->fontSize(), shadowColor, shadowTransform
        );
      }
      auto color = icon->color();
      color.a *= effectiveOpacity;
      m_glyphRenderer.drawGlyph(
          renderScale, sw, sh, 0.0F, 0.0F, icon->codepoint(), icon->fontSize(), color, worldTransform
      );
    }
    break;
  }
  case NodeType::Spinner: {
    const auto* spinner = static_cast<const SpinnerNode*>(node);
    auto style = spinner->style();
    style.color.a *= effectiveOpacity;
    m_backend->drawSpinner(sw, sh, node->width(), node->height(), style, worldTransform);
    break;
  }
  case NodeType::RenderProxy: {
    const auto* proxy = static_cast<const RenderProxyNode*>(node);
    const Node* source = proxy->source();
    bool sourceContainsProxy = false;
    for (const Node* current = node; current != nullptr; current = current->parent()) {
      if (current == source) {
        sourceContainsProxy = true;
        break;
      }
    }
    if (source != nullptr && !sourceContainsProxy) {
      const Mat3 sourceParent = worldTransform
          * Mat3::translation(-(source->x() + source->translateX()), -(source->y() + source->translateY()));
      renderNode(
          renderScale, source, sourceParent, effectiveOpacity, sw, sh, bw, bh, clipLeft, clipTop, clipRight, clipBottom,
          hasClip, true, false
      );
    }
    return;
  }
  case NodeType::CustomDraw:
    static_cast<const CustomDrawNode*>(node)->draw(
        *m_backend,
        CustomDrawContext{
            .surfaceWidth = sw,
            .surfaceHeight = sh,
            .pixelScaleX = sw > 0.0F ? bw / sw : 1.0F,
            .pixelScaleY = sh > 0.0F ? bh / sh : 1.0F,
            .transform = worldTransform,
            .opacity = effectiveOpacity,
            .width = node->width(),
            .height = node->height(),
        }
    );
    break;
  case NodeType::Layer:
    renderLayer(
        renderScale, static_cast<const LayerNode*>(node), worldTransform, effectiveOpacity, sw, sh, bw, bh, boundsLeft,
        boundsTop, boundsRight, boundsBottom, clipLeft, clipTop, clipRight, clipBottom, hasClip, paintContained
    );
    return;
  case NodeType::Base:
    break;
  }

  // Fast path: children are already in zIndex order (the common case — most
  // callers never touch zIndex, or set it identically across siblings). Skip
  // allocating/sorting a side vector and iterate the child list directly.
  // Only fall back to the sorted copy when there's an actual out-of-order
  // pair, which removes a per-node heap allocation from every rendered frame.
  const auto& children = node->children();
  bool childrenSorted = true;
  for (std::size_t i = 1; i < children.size(); ++i) {
    if (children[i]->zIndex() < children[i - 1]->zIndex()) {
      childrenSorted = false;
      break;
    }
  }

  std::vector<const Node*> orderedChildren;
  if (!childrenSorted) {
    orderedChildren.reserve(children.size());
    for (const auto& child : children) {
      orderedChildren.push_back(child.get());
    }
    std::ranges::stable_sort(orderedChildren, [](const Node* a, const Node* b) { return a->zIndex() < b->zIndex(); });
  }

  float childClipLeft = clipLeft;
  float childClipTop = clipTop;
  float childClipRight = clipRight;
  float childClipBottom = clipBottom;
  bool childHasClip = hasClip;

  if (node->clipChildren()) {
    childClipLeft = hasClip ? std::max(childClipLeft, boundsLeft) : boundsLeft;
    childClipTop = hasClip ? std::max(childClipTop, boundsTop) : boundsTop;
    childClipRight = hasClip ? std::min(childClipRight, boundsRight) : boundsRight;
    childClipBottom = hasClip ? std::min(childClipBottom, boundsBottom) : boundsBottom;
    childHasClip = true;
  }

  if (childHasClip && (childClipRight <= childClipLeft || childClipBottom <= childClipTop)) {
    return;
  }

  if (childrenSorted) {
    for (const auto& child : children) {
      renderNode(
          renderScale, child.get(), worldTransform, effectiveOpacity, sw, sh, bw, bh, childClipLeft, childClipTop,
          childClipRight, childClipBottom, childHasClip, false, paintContained
      );
    }
  } else {
    for (const auto* child : orderedChildren) {
      renderNode(
          renderScale, child, worldTransform, effectiveOpacity, sw, sh, bw, bh, childClipLeft, childClipTop,
          childClipRight, childClipBottom, childHasClip, false, paintContained
      );
    }
  }
}

void RenderContext::bindTarget(const RenderFramebuffer* framebuffer, std::uint32_t width, std::uint32_t height) {
  if (framebuffer != nullptr) {
    m_backend->bindFramebuffer(*framebuffer);
  } else {
    m_backend->bindDefaultFramebuffer();
  }
  m_backend->setViewport(width, height);
}

void RenderContext::renderLayerChildren(
    float renderScale, const LayerNode* layer, const Mat3& worldTransform, float opacity, float sw, float sh, float bw,
    float bh, float clipLeft, float clipTop, float clipRight, float clipBottom, bool hasClip, bool paintContained
) {
  std::vector<const Node*> ordered;
  ordered.reserve(layer->children().size());
  for (const auto& child : layer->children()) {
    if (child.get() != layer->mask()) {
      ordered.push_back(child.get());
    }
  }
  std::ranges::stable_sort(ordered, [](const Node* a, const Node* b) { return a->zIndex() < b->zIndex(); });
  for (const Node* child : ordered) {
    renderNode(
        renderScale, child, worldTransform, opacity, sw, sh, bw, bh, clipLeft, clipTop, clipRight, clipBottom, hasClip,
        false, paintContained
    );
  }
}

void RenderContext::renderLayer(
    float renderScale, const LayerNode* layer, const Mat3& worldTransform, float opacity, float sw, float sh, float bw,
    float bh, float boundsLeft, float boundsTop, float boundsRight, float boundsBottom, float clipLeft, float clipTop,
    float clipRight, float clipBottom, bool hasClip, bool paintContained
) {
  constexpr float kPixelEpsilon = 0.001F;
  const float scaleX = sw > 0.0F ? bw / sw : 1.0F;
  const float scaleY = sh > 0.0F ? bh / sh : 1.0F;
  // Snap to the target's buffer pixels. Validate before converting to integral GL coordinates.
  const double left = std::floor(static_cast<double>(boundsLeft) * scaleX + kPixelEpsilon);
  const double top = std::floor(static_cast<double>(boundsTop) * scaleY + kPixelEpsilon);
  const double right = std::ceil(static_cast<double>(boundsRight) * scaleX - kPixelEpsilon);
  const double bottom = std::ceil(static_cast<double>(boundsBottom) * scaleY - kPixelEpsilon);
  const int maxSize = m_backend->maxTextureSize();
  if (opacity <= 0.0F) {
    return;
  }
  const auto releaseTextures = [&] {
    if (layer->m_cache != nullptr && layer->m_cache->ownerId == m_layerCache.id()) {
      layer->m_cache->releaseFramebuffers();
      layer->m_cache->valid = false;
    }
  };
  if (!(layer->width() > 0.0F && layer->height() > 0.0F && right > left && bottom > top)) {
    releaseTextures();
    return;
  }

  // Without an offscreen target a layer with neither mask nor blur can still draw its children straight
  // into the current target. A masked or blurred layer stays skipped: drawing its children would expose
  // content the mask is meant to hide.
  const auto drawWithoutTarget = [&](const char* reason) {
    releaseTextures();
    const bool canFallBack = layer->mask() == nullptr && layer->blurRadius() <= 0.0F;
    if (!layer->m_targetFailureReported) {
      layer->m_targetFailureReported = true;
      kLog.warn(
          "layer {:.0F}x{:.0F} has no offscreen target ({}); {}", layer->width(), layer->height(), reason,
          canFallBack ? "drawing its children directly" : "skipping it"
      );
    }
    if (!canFallBack) {
      return;
    }
    float childClipLeft = clipLeft;
    float childClipTop = clipTop;
    float childClipRight = clipRight;
    float childClipBottom = clipBottom;
    bool childHasClip = hasClip;
    if (layer->clipChildren()) {
      childClipLeft = hasClip ? std::max(childClipLeft, boundsLeft) : boundsLeft;
      childClipTop = hasClip ? std::max(childClipTop, boundsTop) : boundsTop;
      childClipRight = hasClip ? std::min(childClipRight, boundsRight) : boundsRight;
      childClipBottom = hasClip ? std::min(childClipBottom, boundsBottom) : boundsBottom;
      childHasClip = true;
    }
    if (childHasClip && (childClipRight <= childClipLeft || childClipBottom <= childClipTop)) {
      return;
    }
    renderLayerChildren(
        renderScale, layer, worldTransform, opacity, sw, sh, bw, bh, childClipLeft, childClipTop, childClipRight,
        childClipBottom, childHasClip, paintContained
    );
  };

  if (!(left >= std::numeric_limits<std::int32_t>::min()
        && top >= std::numeric_limits<std::int32_t>::min()
        && right <= std::numeric_limits<std::int32_t>::max()
        && bottom <= std::numeric_limits<std::int32_t>::max()
        && right - left <= maxSize
        && bottom - top <= maxSize)) {
    drawWithoutTarget("larger than the maximum texture size");
    return;
  }
  const auto x0 = static_cast<std::int32_t>(left);
  const auto y0 = static_cast<std::int32_t>(top);
  const auto width = static_cast<std::uint32_t>(right - left);
  const auto height = static_cast<std::uint32_t>(bottom - top);

  const auto restoreClip = [&] {
    if (hasClip) {
      m_backend->setScissor(scissorForClip(sw, sh, bw, bh, clipLeft, clipTop, clipRight, clipBottom));
    } else {
      m_backend->disableScissor();
    }
  };

  // Layer-local logical space: the texture's pixel grid is the target's grid shifted to (x0, y0), so the
  // children rasterize at the same scale and sub-pixel phase as they would directly in the target.
  const float layerSw = static_cast<float>(width) / scaleX;
  const float layerSh = static_cast<float>(height) / scaleY;
  const Mat3 layerTransform =
      Mat3::translation(-static_cast<float>(x0) / scaleX, -static_cast<float>(y0) / scaleY) * worldTransform;

  const auto phase = [](float pixels) { return std::round(pixels * 256.0F) / 256.0F; };
  LayerCacheKey key;
  key.width = width;
  key.height = height;
  key.transform = {
      layerTransform.m[0],
      layerTransform.m[1],
      layerTransform.m[3],
      layerTransform.m[4],
      phase(layerTransform.m[6] * scaleX),
      phase(layerTransform.m[7] * scaleY),
  };
  key.pixelScaleX = scaleX;
  key.pixelScaleY = scaleY;
  key.renderScale = renderScale;
  key.textScale = m_frameTextScale;
  key.textMetricsGeneration = m_textMetricsGeneration;
  key.glyphTextureGeneration = m_glyphTextureGeneration;
  key.hasMask = layer->mask() != nullptr;
  key.clipChildren = layer->clipChildren();
  if (key.clipChildren) {
    // The children are clipped to the layer's fractional bounds, which the snapped size does not capture.
    key.clipWidth = phase(layer->width() * scaleX);
    key.clipHeight = phase(layer->height() * scaleY);
  }
  key.blurRadius = std::min(layer->blurRadius() * std::max(scaleX, scaleY), 40.0F);

  LayerCacheEntry& entry = *m_layerCache.acquire(layer->m_cache);
  entry.target = m_layerSurface;
  const bool needsRender = !entry.valid
      || entry.key != key
      || !layer->m_cacheEnabled
      || layer->m_contentStale
      || layer->subtreeDirty()
      || entry.content == nullptr
      || !entry.content->valid()
      || (key.hasMask && (entry.mask == nullptr || !entry.mask->valid()));

  if (needsRender) {
    const auto w = key.width;
    const auto h = key.height;
    const auto ensure = [&](std::unique_ptr<RenderFramebuffer>& fb) {
      if (fb != nullptr && fb->valid() && fb->width() == w && fb->height() == h) {
        return true;
      }
      fb.reset();
      fb = m_backend->createFramebuffer(w, h);
      return fb != nullptr;
    };
    if (!key.hasMask) {
      entry.mask.reset();
    }
    const bool blurs = key.blurRadius > 0.0F;
    if (!blurs) {
      entry.scratch.reset();
    }
    if (!ensure(entry.content) || (key.hasMask && !ensure(entry.mask)) || (blurs && !ensure(entry.scratch))) {
      entry.valid = false;
      const auto& previous = m_targetStack.back();
      bindTarget(previous.framebuffer, previous.width, previous.height);
      restoreClip();
      drawWithoutTarget("framebuffer allocation failed");
      return;
    }

    const TargetState previous = m_targetStack.empty() ? TargetState{} : m_targetStack.back();
    const auto drawInto = [&](RenderFramebuffer& fb, const auto& draw) {
      const TargetScope scope(*this, {&fb, w, h});
      bindTarget(&fb, w, h);
      m_backend->setBlendMode(RenderBlendMode::PremultipliedAlpha);
      m_backend->disableScissor();
      m_backend->clear(rgba(0.0F, 0.0F, 0.0F, 0.0F));
      draw();
    };

    drawInto(*entry.content, [&] {
      float lLeft = 0.0F;
      float lTop = 0.0F;
      float lRight = 0.0F;
      float lBottom = 0.0F;
      Node::transformedBounds(layer, layerTransform, lLeft, lTop, lRight, lBottom);
      renderLayerChildren(
          renderScale, layer, layerTransform, 1.0F, layerSw, layerSh, static_cast<float>(w), static_cast<float>(h),
          lLeft, lTop, lRight, lBottom, layer->clipChildren(), paintContained
      );
    });
    if (blurs) {
      // Two separable passes through the scratch texture. The blur program flips rows once per pass, so
      // the pair restores the orientation. Blending is off: each pass overwrites its target.
      drawInto(*entry.scratch, [&] {
        m_backend->setBlendMode(RenderBlendMode::Disabled);
        m_backend->drawFramebufferBlur(entry.content->colorTexture(), w, h, 1.0F, 0.0F, key.blurRadius);
      });
      drawInto(*entry.content, [&] {
        m_backend->setBlendMode(RenderBlendMode::Disabled);
        m_backend->drawFramebufferBlur(entry.scratch->colorTexture(), w, h, 0.0F, 1.0F, key.blurRadius);
      });
    }
    if (key.hasMask) {
      drawInto(*entry.mask, [&] {
        renderNode(
            renderScale, layer->mask(), layerTransform, 1.0F, layerSw, layerSh, static_cast<float>(w),
            static_cast<float>(h), 0.0F, 0.0F, layerSw, layerSh, false, false, false
        );
      });
    }

    bindTarget(
        previous.framebuffer, previous.width != 0 ? previous.width : static_cast<std::uint32_t>(bw),
        previous.height != 0 ? previous.height : static_cast<std::uint32_t>(bh)
    );
    entry.key = key;
    entry.valid = true;
    ++entry.renderCount;
    layer->m_contentStale = false;
    layer->m_targetFailureReported = false;
    layer->m_dirtyConsumed = layer->subtreeDirty();
  }

  m_backend->setBlendMode(RenderBlendMode::PremultipliedAlpha);
  restoreClip();
  auto& composite = m_backend->extension<LayerCompositeProgram>();
  composite.ensureInitialized();
  const LayerMaskMode maskMode = !key.hasMask
      ? LayerMaskMode::None
      : (layer->maskInverted() ? LayerMaskMode::InvertedAlpha : LayerMaskMode::Alpha);
  const std::uint32_t targetWidth = m_targetStack.empty() ? static_cast<std::uint32_t>(bw) : m_targetStack.back().width;
  const std::uint32_t targetHeight =
      m_targetStack.empty() ? static_cast<std::uint32_t>(bh) : m_targetStack.back().height;
  composite.draw(
      entry.content->colorTexture(), entry.mask != nullptr ? entry.mask->colorTexture() : TextureId{}, maskMode,
      opacity, layer->brightness(),
      LayerCompositeRect{
          .x = x0, .y = y0, .width = static_cast<std::int32_t>(width), .height = static_cast<std::int32_t>(height)
      },
      targetWidth, targetHeight
  );
}

void RenderContext::cleanup() {
  // Release layer framebuffers before the backend that owns their textures.
  if (m_backend != nullptr && !m_backend->makeCurrentNoSurface()) {
    m_layerCache.abandonAll();
  } else {
    m_layerCache.destroyAll();
  }

  // Text renderers first — they destroy GL textures and need a current context.
  m_textRenderer.cleanup();
  m_glyphRenderer.cleanup();

  if (m_backend != nullptr) {
    m_backend->cleanup();
    m_backend.reset();
  }
}

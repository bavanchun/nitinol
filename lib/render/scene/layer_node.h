#pragma once

#include "render/scene/node.h"

#include <cstdint>
#include <memory>

struct LayerCacheEntry;

// Renders its children into an offscreen texture and composites that texture back as one quad
// (Qt's `layer.enabled`). The texture covers the node's transformed bounds, snapped outward to
// whole buffer pixels, at the target's buffer scale; children outside the bounds are clipped.
//
// - Group opacity: the node's opacity() applies once to the composited result, not per child.
// - Mask (Qt's OpacityMask): an optional subtree, rendered into its own texture with the same
//   transform as the children. Its alpha multiplies the layer; with setMaskInverted(true) the
//   layer is multiplied by 1 - alpha instead (knockout). The mask is owned by the layer and laid
//   out in the layer's local coordinates, but it is never painted directly and never hit-tested.
// - Caching: the textures are kept across frames and re-rendered only when the subtree (or the
//   mask) is paint-dirty, or the layer's size, buffer scale, sub-pixel position or transform
//   changed. Moving the layer, or an ancestor, by whole buffer pixels reuses the textures.
// - No offscreen target (bounds beyond the maximum texture size, or allocation failure): the failure is
//   logged once, a layer without mask and blur draws its children directly into the current target, and
//   a masked or blurred layer is skipped.
// - Nesting works: a LayerNode inside another renders into its own texture, then composites into
//   the outer layer's texture.
class LayerNode : public Node {
public:
  LayerNode();
  ~LayerNode() override;

  // Installs (or with nullptr removes) the mask subtree and returns it. The previous mask is destroyed.
  Node* setMask(std::unique_ptr<Node> mask);
  Node* mask() const noexcept { return m_mask; }

  // Knockout: the layer keeps only the pixels the mask does not cover.
  void setMaskInverted(bool inverted);
  bool maskInverted() const noexcept { return m_maskInverted; }

  // Gaussian blur of the layer's content (logical pixels, at most 40 buffer pixels), applied before the
  // mask. The blur stays inside the layer's bounds: content is not spread beyond them.
  void setBlurRadius(float radius);
  float blurRadius() const noexcept { return m_blurRadius; }

  // Brightness of the composited layer in [-1, 1] (Qt MultiEffect's `brightness`): the colour moves towards white
  // (positive) or black (negative) by |brightness| of the layer's alpha, so transparent pixels stay transparent.
  // Applied while compositing, after the blur and mask; changing it does not re-render the subtree.
  void setBrightness(float brightness);
  float brightness() const noexcept { return m_brightness; }

  // With the cache disabled the subtree is re-rendered every frame. For content that changes
  // without marking itself paint-dirty. Disable caching on enclosing layers as well.
  // The cache only sees paint-dirty marks inside the layer's own subtree. RenderProxyNode content (it paints
  // a subtree elsewhere in the scene) and CustomDrawNode content that changes without marking itself dirty
  // are not tracked, so a cached layer containing either goes stale: disable the cache for such layers.
  void setCacheEnabled(bool enabled);
  bool cacheEnabled() const noexcept { return m_cacheEnabled; }

  // Forces the next frame to re-render the subtree.
  void invalidateLayer();

  Node* addChild(std::unique_ptr<Node> child) override;
  Node* insertChildAt(std::size_t index, std::unique_ptr<Node> child) override;
  std::unique_ptr<Node> removeChild(Node* child) override;

  // True when a descendant (or the mask) changed since the last clearDirty(). Dirtiness propagates to
  // every ancestor, so a dirty descendant always shows up on a direct child; the layer's own position,
  // opacity and inversion are applied during composite.
  bool subtreeDirty() const noexcept;

  // True once the layer could not get an offscreen target (too large, or allocation failed) and said so
  // in the log; reset by the next successful render (diagnostics and tests).
  bool targetFailureReported() const noexcept { return m_targetFailureReported; }

  // How many times the subtree was rendered into the cached textures (diagnostics and tests).
  std::uint64_t layerRenderCount() const noexcept;
  // Bytes of GPU texture memory the layer currently holds (content, mask and blur scratch).
  std::size_t layerTextureBytes() const noexcept;

protected:
  void onClearDirty() override;

private:
  friend class RenderContext;

  Node* m_mask = nullptr;
  bool m_maskInverted = false;
  float m_blurRadius = 0.0F;
  float m_brightness = 0.0F;
  bool m_cacheEnabled = true;

  // Render-side state; written by RenderContext while drawing.
  mutable std::shared_ptr<LayerCacheEntry> m_cache;
  // Set when the subtree changed but the frame that cleared the dirty flags did not paint the
  // layer (an ancestor was hidden or culled), so the cached texture is stale.
  mutable bool m_contentStale = true;
  // True when the last paint consumed a dirty subtree; the following clearDirty() is then expected.
  mutable bool m_dirtyConsumed = false;
  // Set when the missing offscreen target was logged, so a persistent failure logs once, not per frame.
  mutable bool m_targetFailureReported = false;
};

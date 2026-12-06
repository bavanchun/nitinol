#include "render/scene/layer_node.h"

#include "render/layer_cache.h"

#include <utility>

LayerNode::LayerNode() : Node(NodeType::Layer) {}

// The cache entry's GL objects are released by the owning RenderContext's LayerCache (collect()),
// with its context current; dropping this reference is all a node may do without a context.
LayerNode::~LayerNode() = default;

Node* LayerNode::setMask(std::unique_ptr<Node> mask) {
  if (m_mask != nullptr) {
    Node* previous = m_mask;
    m_mask = nullptr;
    (void)Node::removeChild(previous);
  }
  if (mask == nullptr) {
    markPaintDirty();
    return nullptr;
  }
  mask->setParticipatesInLayout(false);
  mask->setHitTestVisible(false);
  m_mask = addChild(std::move(mask));
  markPaintDirty();
  return m_mask;
}

void LayerNode::setMaskInverted(bool inverted) {
  if (m_maskInverted == inverted) {
    return;
  }
  m_maskInverted = inverted;
  markPaintDirty();
}

void LayerNode::setBlurRadius(float radius) {
  radius = radius > 0.0F ? radius : 0.0F;
  if (m_blurRadius == radius) {
    return;
  }
  m_blurRadius = radius;
  markPaintDirty();
}

void LayerNode::setCacheEnabled(bool enabled) {
  if (m_cacheEnabled == enabled) {
    return;
  }
  m_cacheEnabled = enabled;
  markPaintDirty();
}

void LayerNode::invalidateLayer() {
  m_contentStale = true;
  markPaintDirty();
}

std::unique_ptr<Node> LayerNode::removeChild(Node* child) {
  if (child != nullptr && child == m_mask) {
    m_mask = nullptr;
  }
  return Node::removeChild(child);
}

std::uint64_t LayerNode::layerRenderCount() const noexcept { return m_cache != nullptr ? m_cache->renderCount : 0; }

std::size_t LayerNode::layerTextureBytes() const noexcept {
  return m_cache != nullptr ? m_cache->framebufferBytes() : 0;
}

bool LayerNode::subtreeDirty() const noexcept {
  for (const auto& child : children()) {
    if (child->paintDirty()) {
      return true;
    }
  }
  return false;
}

void LayerNode::onClearDirty() {
  if (subtreeDirty() && !m_dirtyConsumed) {
    m_contentStale = true;
  }
  m_dirtyConsumed = false;
}

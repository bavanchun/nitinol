#include "render/scene/layer_node.h"

#include "render/layer_cache.h"

#include <algorithm>
#include <cmath>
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
    invalidateLayer();
    return nullptr;
  }
  mask->setParticipatesInLayout(false);
  mask->setHitTestVisible(false);
  mask->setExcludeSubtreeFromTabOrder(true);
  m_mask = Node::addChild(std::move(mask));
  invalidateLayer();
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

void LayerNode::setBrightness(float brightness) {
  if (std::isnan(brightness)) {
    return;
  }
  brightness = std::clamp(brightness, -1.0F, 1.0F);
  if (m_brightness == brightness) {
    return;
  }
  m_brightness = brightness;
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
  m_dirtyConsumed = false;
  markPaintDirty();
}

Node* LayerNode::addChild(std::unique_ptr<Node> child) {
  Node* added = Node::addChild(std::move(child));
  invalidateLayer();
  return added;
}

Node* LayerNode::insertChildAt(std::size_t index, std::unique_ptr<Node> child) {
  Node* added = Node::insertChildAt(index, std::move(child));
  invalidateLayer();
  return added;
}

std::unique_ptr<Node> LayerNode::removeChild(Node* child) {
  auto removed = Node::removeChild(child);
  if (removed != nullptr) {
    if (child == m_mask) {
      m_mask = nullptr;
    }
    invalidateLayer();
  }
  return removed;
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

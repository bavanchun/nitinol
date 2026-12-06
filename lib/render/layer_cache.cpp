#include "render/layer_cache.h"

#include <algorithm>
#include <atomic>

namespace {

  std::atomic<std::uint64_t> g_nextLayerCacheId{1};

  std::size_t bytesOf(const std::unique_ptr<RenderFramebuffer>& framebuffer) noexcept {
    if (framebuffer == nullptr || !framebuffer->valid()) {
      return 0;
    }
    return static_cast<std::size_t>(framebuffer->width()) * framebuffer->height() * 4U;
  }

  void abandonFramebuffer(std::unique_ptr<RenderFramebuffer>& framebuffer) noexcept {
    if (framebuffer != nullptr) {
      framebuffer->abandon();
      framebuffer.reset();
    }
  }

} // namespace

void LayerCacheEntry::releaseFramebuffers() noexcept {
  content.reset();
  mask.reset();
  scratch.reset();
  valid = false;
}

void LayerCacheEntry::abandonFramebuffers() noexcept {
  abandonFramebuffer(content);
  abandonFramebuffer(mask);
  abandonFramebuffer(scratch);
  valid = false;
}

std::size_t LayerCacheEntry::framebufferBytes() const noexcept {
  return bytesOf(content) + bytesOf(mask) + bytesOf(scratch);
}

LayerCache::LayerCache() : m_id(g_nextLayerCacheId.fetch_add(1)) {}

std::shared_ptr<LayerCacheEntry>& LayerCache::acquire(std::shared_ptr<LayerCacheEntry>& slot) {
  if (slot == nullptr || slot->ownerId != m_id) {
    slot = std::make_shared<LayerCacheEntry>();
    slot->ownerId = m_id;
    m_entries.push_back(slot);
  }
  return slot;
}

void LayerCache::collect() {
  std::erase_if(m_entries, [](std::shared_ptr<LayerCacheEntry>& entry) {
    if (entry->ownerId != 0 && entry.use_count() > 1) {
      return false;
    }
    entry->releaseFramebuffers();
    return true;
  });
}

bool LayerCache::detachTarget(const RenderTarget& target) {
  bool detached = false;
  for (auto& entry : m_entries) {
    if (entry->target == &target) {
      entry->target = nullptr;
      entry->ownerId = 0;
      detached = true;
    }
  }
  return detached;
}

void LayerCache::destroyAll() {
  for (auto& entry : m_entries) {
    entry->releaseFramebuffers();
    // Detached: the node's next frame acquires a fresh, tracked entry.
    entry->ownerId = 0;
  }
  m_entries.clear();
}

void LayerCache::abandonAll() noexcept {
  for (auto& entry : m_entries) {
    entry->abandonFramebuffers();
    entry->ownerId = 0;
  }
  m_entries.clear();
}

std::size_t LayerCache::framebufferBytes() const noexcept {
  std::size_t total = 0;
  for (const auto& entry : m_entries) {
    total += entry->framebufferBytes();
  }
  return total;
}

#pragma once

#include "render/backend/render_backend.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Everything a cached LayerNode render depends on besides its subtree's paint-dirty state. A frame
// whose key equals the stored one, with a clean subtree, composites the cached textures as they are.
struct LayerCacheKey {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  // World transform of the layer relative to its framebuffer origin, as the six affine terms.
  std::array<float, 6> transform{};
  float pixelScaleX = 1.0F;
  float pixelScaleY = 1.0F;
  float renderScale = 1.0F;
  float textScale = 1.0F;
  std::uint64_t textMetricsGeneration = 0;
  std::uint64_t glyphTextureGeneration = 0;
  bool hasMask = false;
  bool clipChildren = false;
  // Fractional layer size in buffer pixels, only with clipChildren (the clip edge follows it).
  float clipWidth = 0.0F;
  float clipHeight = 0.0F;
  // Gaussian radius in buffer pixels (0 = none).
  float blurRadius = 0.0F;

  bool operator==(const LayerCacheKey&) const = default;
};

// GPU resources of one LayerNode for one RenderContext. The node and the LayerCache share
// ownership; the GL objects are only ever created and deleted by the LayerCache's context.
struct LayerCacheEntry {
  std::uint64_t ownerId = 0;
  const RenderTarget* target = nullptr;
  std::unique_ptr<RenderFramebuffer> content;
  std::unique_ptr<RenderFramebuffer> mask;
  // Ping-pong target of the blur passes; only held while the layer blurs.
  std::unique_ptr<RenderFramebuffer> scratch;
  LayerCacheKey key;
  bool valid = false;
  // Number of times the subtree was rendered into the framebuffers (diagnostics and tests).
  std::uint64_t renderCount = 0;

  void releaseFramebuffers() noexcept;
  void abandonFramebuffers() noexcept;
  std::size_t framebufferBytes() const noexcept;
};

// Owns every LayerCacheEntry a RenderContext created. Entries whose node was destroyed are
// released by collect(), which runs with the context current at the start of each frame.
class LayerCache {
public:
  LayerCache();
  ~LayerCache() = default;

  LayerCache(const LayerCache&) = delete;
  LayerCache& operator=(const LayerCache&) = delete;

  std::uint64_t id() const noexcept { return m_id; }

  // Returns the node's entry for this cache, replacing an entry another cache created.
  std::shared_ptr<LayerCacheEntry>& acquire(std::shared_ptr<LayerCacheEntry>& slot);
  // Deletes the GL objects of entries no node references any more. The context must be current.
  void collect();
  // Detaches entries for a destroyed surface. The next collect() frees their GL objects.
  bool detachTarget(const RenderTarget& target);
  // Deletes every entry's GL objects (nodes keep empty entries). The context must be current.
  void destroyAll();
  // Forgets every entry's GL objects without GL calls, after a graphics reset.
  void abandonAll() noexcept;

  std::size_t entryCount() const noexcept { return m_entries.size(); }
  std::size_t framebufferBytes() const noexcept;

private:
  std::uint64_t m_id = 0;
  std::vector<std::shared_ptr<LayerCacheEntry>> m_entries;
};

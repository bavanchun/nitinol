// Headless pixel tests for LayerNode: EGL_MESA_platform_surfaceless + the real GLES backend.
// Exits 77 (meson: skipped) when no surfaceless EGL/GLES context can be created.

#include "render/backend/gles_framebuffer.h"
#include "render/backend/render_backend.h"
#include "render/layer_cache.h"
#include "render/core/texture_manager.h"
#include "render/gl_shared_context.h"
#include "render/render_context.h"
#include "render/render_target.h"
#include "render/scene/custom_draw_node.h"
#include "render/scene/image_node.h"
#include "render/scene/layer_node.h"
#include "render/scene/rect_node.h"
#include "render/scene/text_node.h"
#include "tests/layer_spike_scenes.h"
#include "tests/test_check.h"

#include <GLES2/gl2.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace {

  struct Pixel {
    float r = 0.0F;
    float g = 0.0F;
    float b = 0.0F;
    float a = 0.0F;
  };

  struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> data;
    // Premultiplied RGBA at (x, y) counted from the top-left.
    Pixel at(std::uint32_t x, std::uint32_t y) const {
      const std::size_t i = (static_cast<std::size_t>(height - 1U - y) * width + x) * 4U;
      return {data[i] / 255.0F, data[i + 1] / 255.0F, data[i + 2] / 255.0F, data[i + 3] / 255.0F};
    }
  };

  bool near(float a, float b, float tol = 0.03F) { return std::abs(a - b) <= tol; }

  std::unique_ptr<RectNode> rect(float x, float y, float w, float h, Color fill, float radius = 0.0F) {
    auto node = std::make_unique<RectNode>();
    RoundedRectStyle style;
    style.fill = fill;
    style.radius = Radii(radius);
    node->setStyle(style);
    node->setPosition(x, y);
    node->setSize(w, h);
    return node;
  }

  struct Harness {
    GlSharedContext shared;
    RenderContext context;
    std::unique_ptr<RenderFramebuffer> framebuffer;

    bool init() {
      try {
        shared.initializeSurfaceless();
      } catch (const std::exception& e) {
        std::fprintf(stderr, "skipping: %s\n", e.what());
        return false;
      }
      context.initialize(shared);
      std::printf("GLES renderer: %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
      return true;
    }

    // Renders `root` (logical size w x h) at `scale` and reads the buffer back.
    Image render(Node& root, float w, float h, float scale) {
      const auto bw = static_cast<std::uint32_t>(std::ceil(w * scale));
      const auto bh = static_cast<std::uint32_t>(std::ceil(h * scale));
      if (framebuffer == nullptr || framebuffer->width() != bw || framebuffer->height() != bh) {
        framebuffer = context.backend().createFramebuffer(bw, bh);
      }
      TEST_CHECK(framebuffer != nullptr);
      TEST_CHECK(context.renderSceneToFramebuffer(*framebuffer, &root, w, h, scale));
      Image image{bw, bh, std::vector<std::uint8_t>(static_cast<std::size_t>(bw) * bh * 4U)};
      glReadPixels(
          0, 0, static_cast<GLsizei>(bw), static_cast<GLsizei>(bh), GL_RGBA, GL_UNSIGNED_BYTE, image.data.data()
      );
      TEST_CHECK(glGetError() == GL_NO_ERROR);
      root.clearDirty();
      return image;
    }
  };

  const Color kRed = rgba(1.0F, 0.0F, 0.0F, 1.0F);
  const Color kGreen = rgba(0.0F, 1.0F, 0.0F, 1.0F);

  void opacityCase(Harness& h) {
    Node root;
    root.setSize(40, 20);
    auto layer = std::make_unique<LayerNode>();
    layer->setSize(40, 20);
    layer->setOpacity(0.5F);
    layer->addChild(rect(0, 0, 30, 20, kRed));
    layer->addChild(rect(10, 0, 30, 20, kRed)); // overlaps x 10..30
    root.addChild(std::move(layer));
    const Image img = h.render(root, 40, 20, 1.0F);
    // Group opacity: the overlap is 0.5, not 1 - 0.5 * 0.5 = 0.75 as per-child opacity would give.
    for (const std::uint32_t x : {5U, 20U, 35U}) {
      const Pixel p = img.at(x, 10);
      TEST_CHECK(near(p.a, 0.5F));
      TEST_CHECK(near(p.r, 0.5F)); // premultiplied
    }
  }

  void roundedClipCase(Harness& h, float scale) {
    Node root;
    root.setSize(60, 40);
    auto layer = spike::makeRoundedClip(40, 20, 10, rect(0, 0, 40, 20, kRed));
    layer->setPosition(10, 10);
    root.addChild(std::move(layer));
    const Image img = h.render(root, 60, 40, scale);
    const auto px = [&](float x, float y) {
      return img.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
    };
    TEST_CHECK(px(10.5F, 10.5F).a < 0.05F); // corner is cut away
    TEST_CHECK(px(49.5F, 29.5F).a < 0.05F);
    TEST_CHECK(px(10.5F, 29.5F).a < 0.05F);
    TEST_CHECK(near(px(30.0F, 20.0F).a, 1.0F)); // centre keeps the content
    TEST_CHECK(near(px(30.0F, 20.0F).r, 1.0F));
    TEST_CHECK(near(px(20.5F, 20.0F).a, 1.0F)); // left edge midpoint is inside the pill
    TEST_CHECK(px(5.0F, 5.0F).a == 0.0F);       // outside the layer
  }

  void knockoutCase(Harness& h, float scale) {
    Node root;
    root.setSize(100, 20);
    auto layer = spike::makeKnockoutProgress(100, 20, 10, 0.5F, kRed);
    const Image glyph = h.render(*layer->mask(), 100, 20, scale);
    root.addChild(std::move(layer));
    const Image img = h.render(root, 100, 20, scale);
    root.insertChildAt(0, rect(0, 0, 100, 20, kGreen));
    const Image backdrop = h.render(root, 100, 20, scale);
    const auto px = [&](float x, float y) {
      return img.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
    };
    TEST_CHECK(near(px(40, 10).a, 1.0F));
    TEST_CHECK(near(px(40, 10).r, 1.0F));
    TEST_CHECK(near(px(15, 10).a, 1.0F));
    TEST_CHECK(px(70, 10).a < 0.02F);
    TEST_CHECK(px(0.5F, 0.5F).a < 0.05F);

    int solidGlyphPixels = 0;
    int antialiasedPixels = 0;
    for (auto x = static_cast<std::uint32_t>(18 * scale); x < static_cast<std::uint32_t>(38 * scale); ++x) {
      for (std::uint32_t y = 0; y < img.height; ++y) {
        const float coverage = glyph.at(x, y).a;
        solidGlyphPixels += coverage > 0.98F;
        antialiasedPixels += coverage > 0.05F && coverage < 0.95F;
        TEST_CHECK(near(img.at(x, y).a, 1.0F - coverage));
        TEST_CHECK(near(img.at(x, y).r, 1.0F - coverage));
        TEST_CHECK(near(backdrop.at(x, y).g, coverage));
        TEST_CHECK(near(backdrop.at(x, y).a, 1.0F));
      }
    }
    TEST_CHECK(solidGlyphPixels > 0);
    TEST_CHECK(antialiasedPixels > 0);
  }

  void scissorCase(Harness& h) {
    Node root;
    root.setSize(60, 20);
    auto clip = std::make_unique<Node>();
    clip->setSize(30, 20);
    clip->setClipChildren(true);
    auto layer = std::make_unique<LayerNode>();
    layer->setSize(60, 20);
    layer->setMask(rect(0, 0, 60, 20, kRed));
    layer->addChild(rect(0, 0, 60, 20, kRed));
    clip->addChild(std::move(layer));
    clip->addChild(rect(25, 5, 20, 10, kGreen));
    root.addChild(std::move(clip));
    root.addChild(rect(50, 5, 10, 10, kGreen));
    for (int frame = 0; frame < 2; ++frame) {
      const Image img = h.render(root, 60, 20, 1.0F);
      TEST_CHECK(near(img.at(10, 10).r, 1.0F));
      TEST_CHECK(near(img.at(27, 10).g, 1.0F));
      TEST_CHECK(img.at(40, 10).a == 0.0F);
      TEST_CHECK(near(img.at(55, 10).g, 1.0F));
    }
  }

  float maxPixelDifference(const Image& a, const Image& b) {
    TEST_CHECK(a.width == b.width && a.height == b.height);
    float worst = 0.0F;
    for (std::uint32_t y = 0; y < a.height; ++y) {
      for (std::uint32_t x = 0; x < a.width; ++x) {
        const Pixel pa = a.at(x, y);
        const Pixel pb = b.at(x, y);
        const float d = std::max({std::abs(pa.a - pb.a), std::abs(pa.r - pb.r), std::abs(pa.g - pb.g)});
        worst = std::max(worst, d);
      }
    }
    return worst;
  }

  // Measured max alpha difference on Mesa radeonsi: 0.1020, so the bound sits just above it.
  constexpr float kTransformedEdgeTolerance = 0.11F;

  void transformedScissorCase(Harness& h) {
    Node root;
    auto clip = std::make_unique<Node>();
    clip->setPosition(3.25F, 4.5F);
    clip->setSize(31, 25);
    clip->setClipChildren(true);

    auto layer = std::make_unique<LayerNode>();
    layer->setPosition(12.5F, 2.25F);
    layer->setSize(27, 24);
    layer->setRotation(0.5F);
    layer->setScale(1.1F, 0.8F);
    layer->addChild(rect(2, 4, 23, 16, kRed));
    Node* layerNode = clip->addChild(std::move(layer));
    root.addChild(std::move(clip));

    const Image composite = h.render(root, 51, 37, 1.5F);
    auto direct = std::make_unique<Node>();
    direct->setPosition(layerNode->x(), layerNode->y());
    direct->setSize(layerNode->width(), layerNode->height());
    direct->setRotation(layerNode->rotation());
    direct->setScale(layerNode->scaleX(), layerNode->scaleY());
    direct->addChild(rect(2, 4, 23, 16, kRed));
    Node* parent = layerNode->parent();
    (void)parent->removeChild(layerNode);
    parent->addChild(std::move(direct));
    const Image reference = h.render(root, 51, 37, 1.5F);

    TEST_CHECK(composite.at(44, 28).a > 0.98F);
    TEST_CHECK(composite.at(54, 29).a == 0.0F);
    // Separate rasterizations (different FBO dimensions, 2x2 quad dFdx/dFdy) can shift the AA ramp of a
    // rotated edge. Pixels next to an edge get the looser bound; everything else must match tightly.
    const auto nearEdge = [&](std::uint32_t x, std::uint32_t y) {
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          const auto nx = static_cast<std::int64_t>(x) + dx;
          const auto ny = static_cast<std::int64_t>(y) + dy;
          if (nx < 0 || ny < 0 || nx >= reference.width || ny >= reference.height) {
            continue;
          }
          const float a = reference.at(static_cast<std::uint32_t>(nx), static_cast<std::uint32_t>(ny)).a;
          if (a > 0.02F && a < 0.98F) {
            return true;
          }
        }
      }
      return false;
    };
    float worstEdge = 0.0F;
    float worstInterior = 0.0F;
    for (std::uint32_t y = 0; y < reference.height; ++y) {
      for (std::uint32_t x = 0; x < reference.width; ++x) {
        const float diff = std::abs(composite.at(x, y).a - reference.at(x, y).a);
        float& worst = nearEdge(x, y) ? worstEdge : worstInterior;
        worst = std::max(worst, diff);
      }
    }
    std::printf("transformedScissor max alpha difference: edge %.4f, interior %.4f\n", worstEdge, worstInterior);
    TEST_CHECK(worstInterior <= 0.03F);
    TEST_CHECK(worstEdge <= kTransformedEdgeTolerance);
  }

  // The same comparison without rotation, with every edge on a whole buffer pixel and the layer origin on an odd
  // pixel. Coverage is then 0 or 1 on both paths, so any offset in the layer path (half a pixel or more) shows up
  // far above the bound.
  void axisAlignedTransformedCase(Harness& h) {
    Node root;
    auto clip = std::make_unique<Node>();
    clip->setPosition(3.5F, 4.5F);
    clip->setSize(31, 25);
    clip->setClipChildren(true);
    auto layer = std::make_unique<LayerNode>();
    layer->setPosition(12.5F, 2.5F);
    layer->setSize(27, 24);
    layer->setScale(1.5F, 0.5F);
    layer->setTransformOrigin(0.0F, 0.0F);
    layer->addChild(rect(2, 4, 23, 16, kRed));
    Node* layerNode = clip->addChild(std::move(layer));
    root.addChild(std::move(clip));
    const Image composite = h.render(root, 51, 37, 2.0F);

    auto direct = std::make_unique<Node>();
    direct->setPosition(layerNode->x(), layerNode->y());
    direct->setSize(layerNode->width(), layerNode->height());
    direct->setScale(layerNode->scaleX(), layerNode->scaleY());
    direct->setTransformOrigin(0.0F, 0.0F);
    direct->addChild(rect(2, 4, 23, 16, kRed));
    Node* parent = layerNode->parent();
    (void)parent->removeChild(layerNode);
    parent->addChild(std::move(direct));
    const Image reference = h.render(root, 51, 37, 2.0F);

    const float worst = maxPixelDifference(composite, reference);
    std::printf("axisAlignedTransformed max difference: %.4f\n", worst);
    TEST_CHECK(composite.at(50, 25).a > 0.98F);
    TEST_CHECK(composite.at(2, 2).a == 0.0F);
    TEST_CHECK(worst <= 0.02F);
  }

  void cacheCase(Harness& h) {
    Node root;
    root.setSize(80, 40);
    auto layerOwner = spike::makeRoundedClip(40, 20, 10, rect(0, 0, 40, 20, kRed));
    LayerNode* layer = layerOwner.get();
    Node* content = layer->children().front().get() == layer->mask() ? layer->children().back().get()
                                                                     : layer->children().front().get();
    layer->setPosition(10, 10);
    root.addChild(std::move(layerOwner));

    h.render(root, 80, 40, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 1);
    TEST_CHECK(layer->layerTextureBytes() == 2U * 40U * 20U * 4U); // content + mask
    h.render(root, 80, 40, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 1); // clean frame: composited from the cache
    layer->setOpacity(0.5F);
    layer->setMaskInverted(true);
    const Image inverted = h.render(root, 80, 40, 1.0F);
    TEST_CHECK(near(inverted.at(10, 10).a, 0.5F));
    TEST_CHECK(inverted.at(30, 20).a == 0.0F);
    TEST_CHECK(layer->layerRenderCount() == 1);
    layer->setOpacity(1.0F);
    layer->setMaskInverted(false);
    layer->setPosition(25, 14); // whole-pixel move: reused
    h.render(root, 80, 40, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 1);
    layer->setPosition(25.5F, 14); // sub-pixel phase changes the raster
    h.render(root, 80, 40, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 2);
    content->markPaintDirty();
    h.render(root, 80, 40, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 3);
    layer->setSize(50, 30); // resize: texture re-created at the new size
    h.render(root, 80, 40, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 4);
    TEST_CHECK(layer->layerTextureBytes() == 2U * 51U * 30U * 4U);
    h.render(root, 80, 40, 2.0F); // scale change
    TEST_CHECK(layer->layerRenderCount() == 5);
    layer->setCacheEnabled(false);
    h.render(root, 80, 40, 2.0F);
    h.render(root, 80, 40, 2.0F);
    TEST_CHECK(layer->layerRenderCount() == 7);
    layer->setCacheEnabled(true);
    layer->setMask(nullptr); // mask removed: its texture is released
    h.render(root, 80, 40, 2.0F);
    TEST_CHECK(layer->layerTextureBytes() == 100U * 60U * 4U);
    const auto beforeGlyphRefresh = layer->layerRenderCount();
    h.context.invalidateGlyphTexturesNextFrame();
    h.render(root, 80, 40, 2.0F);
    TEST_CHECK(layer->layerRenderCount() == beforeGlyphRefresh + 1);
  }

  void clipSizeCase(Harness& h) {
    // 40.2 and 40.7 both snap to 41 buffer pixels, but the clip is computed from the fractional bounds, so
    // with clipChildren a sub-pixel size change must re-render the layer.
    Node root;
    root.setSize(60, 20);
    auto layerOwner = std::make_unique<LayerNode>();
    LayerNode* layer = layerOwner.get();
    layer->setSize(40.2F, 10);
    layer->setClipChildren(true);
    layer->addChild(rect(0, 0, 60, 10, kRed));
    root.addChild(std::move(layerOwner));
    const Image before = h.render(root, 60, 20, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 1);
    TEST_CHECK(near(before.at(40, 5).a, 1.0F));
    TEST_CHECK(before.at(41, 5).a == 0.0F);
    layer->setSize(40.7F, 10);
    const Image after = h.render(root, 60, 20, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 2);
    TEST_CHECK(near(after.at(40, 5).a, 1.0F));
    TEST_CHECK(after.at(41, 5).a == 0.0F);
    TEST_CHECK(layer->layerTextureBytes() == 41U * 10U * 4U);
    h.render(root, 60, 20, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == 2); // same fractional size: cached

    // Without clipChildren the clip edge does not exist, so a sub-pixel change reuses the texture.
    layer->setClipChildren(false);
    h.render(root, 60, 20, 1.0F);
    const auto unclipped = layer->layerRenderCount();
    layer->setSize(40.4F, 10);
    h.render(root, 60, 20, 1.0F);
    TEST_CHECK(layer->layerRenderCount() == unclipped);
  }

  void emptyBoundsCase(Harness& h) {
    LayerNode layer;
    layer.setPosition(10, 10);
    layer.setSize(30, 20);
    layer.setRotation(0.5F);
    layer.addChild(rect(0, 0, 30, 20, kRed));
    TEST_CHECK(near(h.render(layer, 60, 40, 1.0F).at(25, 20).r, 1.0F));
    layer.setSize(0, 20);
    const Image empty = h.render(layer, 60, 40, 1.0F);
    for (std::size_t i = 3; i < empty.data.size(); i += 4) {
      TEST_CHECK(empty.data[i] == 0);
    }
    TEST_CHECK(layer.layerTextureBytes() == 0);
  }

  void childRemovalCase(Harness& h) {
    LayerNode layer;
    layer.setSize(40, 20);
    layer.addChild(rect(0, 0, 40, 20, kRed));
    Node* top = layer.addChild(rect(0, 0, 40, 20, kGreen));
    TEST_CHECK(near(h.render(layer, 40, 20, 1.0F).at(20, 10).g, 1.0F));
    auto removed = layer.removeChild(top);
    layer.clearDirty();
    TEST_CHECK(near(h.render(layer, 40, 20, 1.0F).at(20, 10).r, 1.0F));
    layer.insertChildAt(1, std::move(removed));
    TEST_CHECK(near(h.render(layer, 40, 20, 1.0F).at(20, 10).g, 1.0F));
  }

  void hiddenChangeCase(Harness& h) {
    Node root;
    root.setSize(40, 20);
    auto layerOwner = std::make_unique<LayerNode>();
    LayerNode* layer = layerOwner.get();
    layer->setSize(40, 20);
    Node* r = layer->addChild(rect(0, 0, 40, 20, kRed));
    root.addChild(std::move(layerOwner));
    h.render(root, 40, 20, 1.0F);
    layer->setVisible(false);
    h.render(root, 40, 20, 1.0F);
    static_cast<RectNode*>(r)->setStyle([&] {
      RoundedRectStyle s;
      s.fill = rgba(0.0F, 1.0F, 0.0F, 1.0F);
      return s;
    }());
    h.render(root, 40, 20, 1.0F); // change lands while hidden; clearDirty consumes it
    layer->setVisible(true);
    const Image img = h.render(root, 40, 20, 1.0F);
    TEST_CHECK(near(img.at(20, 10).g, 1.0F));
    TEST_CHECK(near(img.at(20, 10).r, 0.0F));
  }

  void blurCase(Harness& h) {
    Node root;
    root.setSize(60, 60);
    auto layer = std::make_unique<LayerNode>();
    layer->setSize(60, 60);
    layer->setBlurRadius(4.0F);
    layer->addChild(rect(20, 4, 20, 20, kRed)); // near the top: a vertical flip would move it to the bottom
    root.addChild(std::move(layer));
    const Image img = h.render(root, 60, 60, 1.0F);
    TEST_CHECK(img.at(30, 14).a > 0.9F);                             // core stays solid
    TEST_CHECK(img.at(18, 14).a > 0.05F && img.at(18, 14).a < 0.9F); // edge is soft, left of the rect
    TEST_CHECK(img.at(30, 26).a > 0.05F && img.at(30, 26).a < 0.9F); // and below it
    TEST_CHECK(img.at(30, 50).a < 0.02F);                            // nothing at the bottom
  }

  void lifetimeCase(Harness& h) {
    Node root;
    root.setSize(40, 20);
    auto layerOwner = spike::makeRoundedClip(40, 20, 4, rect(0, 0, 40, 20, kRed));
    LayerNode* layer = layerOwner.get();
    root.addChild(std::move(layerOwner));
    h.render(root, 40, 20, 1.0F);
    TEST_CHECK(h.context.layerCache().entryCount() == 1);
    (void)root.removeChild(layer);
    h.render(root, 40, 20, 1.0F);
    TEST_CHECK(h.context.layerCache().entryCount() == 0);
    TEST_CHECK(h.context.layerCache().framebufferBytes() == 0);
  }

  void contextCleanupCase(Harness& h) {
    LayerNode layer;
    layer.setSize(40, 20);
    layer.addChild(rect(0, 0, 40, 20, kRed));
    h.render(layer, 40, 20, 1.0F);
    TEST_CHECK(layer.layerTextureBytes() == 40U * 20U * 4U);
    h.framebuffer.reset();
    h.context.cleanup();
    TEST_CHECK(layer.layerTextureBytes() == 0);
    TEST_CHECK(h.context.layerCache().entryCount() == 0);
    h.context.initialize(h.shared);
    TEST_CHECK(near(h.render(layer, 40, 20, 1.0F).at(20, 10).r, 1.0F));
  }

  void oversizedLayerCase(Harness& h) {
    // The layer is wider than any texture the backend can allocate; nothing is allocated for it.
    const auto huge = static_cast<float>(h.context.backend().maxTextureSize() + 100);
    const auto build = [&](bool masked, bool blurred, bool clipped) {
      auto root = std::make_unique<Node>();
      root->setSize(40, 20);
      auto layer = std::make_unique<LayerNode>();
      layer->setSize(huge, 10);
      layer->setOpacity(0.5F);
      layer->setClipChildren(clipped);
      layer->addChild(rect(0, 0, huge, 20, kRed));
      if (masked) {
        layer->setMask(rect(0, 0, huge, 10, kRed));
      }
      if (blurred) {
        layer->setBlurRadius(2.0F);
      }
      root->addChild(std::move(layer));
      return root;
    };
    const auto layerOf = [](Node& root) { return static_cast<LayerNode*>(root.children().front().get()); };

    // No mask, no blur: the children are drawn directly at the layer's opacity, and the failure is logged.
    auto plain = build(false, false, false);
    TEST_CHECK(!layerOf(*plain)->targetFailureReported());
    for (int frame = 0; frame < 2; ++frame) {
      const Image img = h.render(*plain, 40, 20, 1.0F);
      TEST_CHECK(near(img.at(10, 5).a, 0.5F));
      TEST_CHECK(near(img.at(10, 15).a, 0.5F)); // the child is taller than the layer and not clipped
    }
    TEST_CHECK(layerOf(*plain)->targetFailureReported());
    TEST_CHECK(layerOf(*plain)->layerTextureBytes() == 0);
    TEST_CHECK(h.context.layerCache().framebufferBytes() == 0);

    // clipChildren is honoured by the fallback.
    auto clipped = build(false, false, true);
    const Image clippedImg = h.render(*clipped, 40, 20, 1.0F);
    TEST_CHECK(near(clippedImg.at(10, 5).a, 0.5F));
    TEST_CHECK(clippedImg.at(10, 15).a == 0.0F);

    // A mask or a blur means the children must not be drawn without the layer.
    for (const bool masked : {true, false}) {
      auto skipped = build(masked, !masked, false);
      const Image img = h.render(*skipped, 40, 20, 1.0F);
      TEST_CHECK(img.at(10, 5).a == 0.0F);
      TEST_CHECK(layerOf(*skipped)->targetFailureReported());
    }

    // Shrinking the layer allocates a target again and clears the failure.
    layerOf(*plain)->setSize(30, 10);
    layerOf(*plain)->children().front()->setSize(30, 20);
    const Image recovered = h.render(*plain, 40, 20, 1.0F);
    TEST_CHECK(near(recovered.at(10, 5).a, 0.5F));
    TEST_CHECK(recovered.at(10, 15).a < 0.02F);
    TEST_CHECK(!layerOf(*plain)->targetFailureReported());
  }

  struct ThrowingNode final : CustomDrawNode {
    void draw(RenderBackend&, const CustomDrawContext&) const override { throw std::runtime_error("draw failed"); }
  };

  void exceptionCase(Harness& h) {
    // A throw while drawing inside nested layers must not leave the render context in a layer's state.
    Node root;
    root.setSize(40, 20);
    auto outer = std::make_unique<LayerNode>();
    outer->setSize(40, 20);
    auto inner = std::make_unique<LayerNode>();
    inner->setSize(40, 20);
    inner->addChild(std::make_unique<ThrowingNode>());
    outer->addChild(std::move(inner));
    Node* outerNode = root.addChild(std::move(outer));
    bool threw = false;
    try {
      h.render(root, 40, 20, 1.0F);
    } catch (const std::runtime_error&) {
      threw = true;
    }
    TEST_CHECK(threw);
    (void)root.removeChild(outerNode);
    root.addChild(rect(5, 5, 20, 10, kRed));
    TEST_CHECK(near(h.render(root, 40, 20, 1.0F).at(15, 10).r, 1.0F));
    auto layer = std::make_unique<LayerNode>();
    layer->setSize(40, 20);
    layer->addChild(rect(0, 0, 40, 20, kGreen));
    root.addChild(std::move(layer));
    TEST_CHECK(near(h.render(root, 40, 20, 1.0F).at(15, 10).g, 1.0F));
  }

  // Text and image content inside a layer must land on the same buffer pixels as when drawn directly,
  // including when the buffer-to-logical ratio differs from the content scale (odd logical size).
  void snapParityCase(Harness& h, float scale) {
    constexpr int kTexture = 6;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(kTexture) * kTexture * 4U);
    for (int y = 0; y < kTexture; ++y) {
      for (int x = 0; x < kTexture; ++x) {
        const bool on = ((x + y) % 2) == 0;
        auto* px = &pixels[(static_cast<std::size_t>(y) * kTexture + x) * 4U];
        px[0] = on ? 255 : 0;
        px[1] = on ? 0 : 255;
        px[2] = 0;
        px[3] = 255;
      }
    }
    TextureHandle texture = h.context.textureManager().loadFromPixels(
        pixels.data(), kTexture, kTexture, TextureDataFormat::Rgba, TextureFilter::Nearest
    );
    TEST_CHECK(texture.id.valid());

    constexpr float kLayerX = 4.0F;
    constexpr float kLayerY = 2.0F;
    constexpr float kImageX = 11.3F;
    constexpr float kImageY = 7.6F;
    constexpr float kTextX = 9.2F;
    constexpr float kTextY = 12.4F;
    const auto content = [&](float dx, float dy, Node& parent, bool withImage, bool withText) {
      if (withImage) {
      auto image = std::make_unique<ImageNode>();
      image->setTextureId(texture.id);
      image->setTextureSize(kTexture, kTexture);
      image->setSize(6, 6);
      image->setPosition(kImageX - dx, kImageY - dy);
      parent.addChild(std::move(image));
      }
      if (withText) {
      auto text = std::make_unique<TextNode>();
      text->setText("Hi");
      text->setFontFamily("sans-serif");
      text->setFontSize(10.0F);
      text->setColor(rgba(1.0F, 0.0F, 0.0F, 1.0F));
      text->setPosition(kTextX - dx, kTextY - dy);
      parent.addChild(std::move(text));
      }
    };

    bool failed = false;
    for (const auto [withImage, withText, name] :
         {std::tuple{true, false, "image"}, std::tuple{false, true, "text"}, std::tuple{true, true, "both"}}) {
      Node direct;
      direct.setSize(37, 23);
      content(0.0F, 0.0F, direct, withImage, withText);
      const Image reference = h.render(direct, 37, 23, scale);

      Node layered;
      layered.setSize(37, 23);
      auto layer = std::make_unique<LayerNode>();
      layer->setPosition(kLayerX, kLayerY);
      layer->setSize(33, 21);
      content(kLayerX, kLayerY, *layer, withImage, withText);
      layered.addChild(std::move(layer));
      const Image composite = h.render(layered, 37, 23, scale);

      const float worst = maxPixelDifference(composite, reference);
      std::printf("snapParity scale %.2f %s: max difference %.4f\n", scale, name, worst);
      failed = failed || worst > 0.03F;
    }
    TEST_CHECK(!failed);
    h.context.textureManager().unload(texture);
  }

  // Records the GL state a node sees while it is being drawn.
  struct GlState {
    GLint framebuffer = -1;
    std::array<GLint, 4> viewport{};
    bool scissorEnabled = false;
    bool blendEnabled = false;
    GLint blendSrc = 0;
    GLint blendDst = 0;
  };

  struct ProbeNode final : CustomDrawNode {
    mutable GlState state;
    void draw(RenderBackend&, const CustomDrawContext&) const override {
      glGetIntegerv(GL_FRAMEBUFFER_BINDING, &state.framebuffer);
      glGetIntegerv(GL_VIEWPORT, state.viewport.data());
      state.scissorEnabled = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
      state.blendEnabled = glIsEnabled(GL_BLEND) == GL_TRUE;
      glGetIntegerv(GL_BLEND_SRC_RGB, &state.blendSrc);
      glGetIntegerv(GL_BLEND_DST_RGB, &state.blendDst);
    }
  };

  void glStateCase(Harness& h) {
    // Probes see their own target while drawing; after a nested layer (with mask and blur on the outer one) the
    // parent's framebuffer, viewport, scissor and blend state are back.
    Node root;
    root.setSize(40, 20);
    auto clip = std::make_unique<Node>();
    clip->setSize(30, 20);
    clip->setClipChildren(true);

    auto outer = std::make_unique<LayerNode>();
    outer->setPosition(4, 3);
    outer->setSize(20, 10);
    outer->setBlurRadius(1.0F);
    outer->setMask(rect(0, 0, 20, 10, kRed));
    auto inner = std::make_unique<LayerNode>();
    inner->setPosition(2, 1);
    inner->setSize(10, 5);
    inner->addChild(rect(0, 0, 10, 5, kRed));
    auto* innerProbe = static_cast<ProbeNode*>(inner->addChild(std::make_unique<ProbeNode>()));
    outer->addChild(std::move(inner));
    auto* outerProbe = static_cast<ProbeNode*>(outer->addChild(std::make_unique<ProbeNode>()));
    clip->addChild(std::move(outer));
    auto* rootProbe = static_cast<ProbeNode*>(clip->addChild(std::make_unique<ProbeNode>()));
    root.addChild(std::move(clip));

    h.render(root, 40, 20, 1.5F);
    const auto surfaceFbo = static_cast<GLint>(static_cast<GlesFramebuffer&>(*h.framebuffer).id());
    const GlState& top = rootProbe->state;
    TEST_CHECK(top.framebuffer == surfaceFbo);
    TEST_CHECK((top.viewport == std::array<GLint, 4>{0, 0, 60, 30}));
    TEST_CHECK(top.scissorEnabled); // inside the clipping parent
    TEST_CHECK(top.blendEnabled && top.blendSrc == GL_ONE && top.blendDst == GL_ONE_MINUS_SRC_ALPHA);

    TEST_CHECK(outerProbe->state.framebuffer > 0 && outerProbe->state.framebuffer != surfaceFbo);
    TEST_CHECK((outerProbe->state.viewport == std::array<GLint, 4>{0, 0, 30, 16}));
    TEST_CHECK(!outerProbe->state.scissorEnabled); // the layer does not clip its children here
    TEST_CHECK(innerProbe->state.framebuffer > 0);
    TEST_CHECK(innerProbe->state.framebuffer != surfaceFbo);
    TEST_CHECK(innerProbe->state.framebuffer != outerProbe->state.framebuffer);
    TEST_CHECK((innerProbe->state.viewport == std::array<GLint, 4>{0, 0, 15, 8}));

    // The pass leaves the bound framebuffer and viewport the way the caller set them.
    GLint framebuffer = -1;
    std::array<GLint, 4> viewport{};
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
    glGetIntegerv(GL_VIEWPORT, viewport.data());
    TEST_CHECK(framebuffer == surfaceFbo);
    TEST_CHECK((viewport == std::array<GLint, 4>{0, 0, 60, 30}));
    TEST_CHECK(glGetError() == GL_NO_ERROR);
  }

  void cacheTeardownCase(Harness& h) {
    RenderBackend& backend = h.context.backend();
    RenderTarget surface;
    RenderTarget otherSurface;
    const auto fill = [&](LayerCache& cache, std::shared_ptr<LayerCacheEntry>& slot, const RenderTarget* target) {
      LayerCacheEntry& entry = *cache.acquire(slot);
      entry.target = target;
      entry.content = backend.createFramebuffer(8, 8);
      TEST_CHECK(entry.content != nullptr && entry.content->valid());
      entry.valid = true;
      return entry.content->colorTexture().value();
    };

    // Surface teardown: only the entries of that surface are detached, and collect() frees their textures.
    {
      LayerCache cache;
      std::shared_ptr<LayerCacheEntry> mine;
      std::shared_ptr<LayerCacheEntry> theirs;
      const auto mineTexture = fill(cache, mine, &surface);
      const auto theirsTexture = fill(cache, theirs, &otherSurface);
      TEST_CHECK(cache.entryCount() == 2 && cache.framebufferBytes() == 2U * 8U * 8U * 4U);
      TEST_CHECK(!cache.detachTarget(RenderTarget{}));
      TEST_CHECK(cache.detachTarget(surface));
      cache.collect();
      TEST_CHECK(cache.entryCount() == 1);
      TEST_CHECK(mine->content == nullptr && !mine->valid && mine->ownerId == 0);
      TEST_CHECK(glIsTexture(mineTexture) == GL_FALSE);
      TEST_CHECK(theirs->content != nullptr && theirs->valid);
      TEST_CHECK(glIsTexture(theirsTexture) == GL_TRUE);
      cache.destroyAll();
      TEST_CHECK(theirs->content == nullptr);
      TEST_CHECK(glIsTexture(theirsTexture) == GL_FALSE);
    }
    h.context.releaseSurfaceLayers(surface); // nothing to release: must be a no-op

    // Graphics reset: the framebuffers are forgotten without deleting any GL object.
    {
      LayerCache cache;
      std::shared_ptr<LayerCacheEntry> slot;
      const auto texture = fill(cache, slot, nullptr);
      cache.abandonAll();
      TEST_CHECK(cache.entryCount() == 0 && cache.framebufferBytes() == 0);
      TEST_CHECK(slot->content == nullptr && !slot->valid && slot->ownerId == 0);
      TEST_CHECK(glIsTexture(texture) == GL_TRUE); // abandoned, not deleted
      glDeleteTextures(1, &texture);
    }
    TEST_CHECK(glGetError() == GL_NO_ERROR);
  }

  void nonLayerUnchangedCase(Harness& h) {
    // No LayerNode: the output equals a direct rect draw and no layer resources exist.
    Node root;
    root.setSize(40, 20);
    root.addChild(rect(5, 5, 20, 10, kRed, 4.0F));
    const Image img = h.render(root, 40, 20, 1.0F);
    TEST_CHECK(near(img.at(15, 10).r, 1.0F));
    TEST_CHECK(img.at(30, 10).a == 0.0F);
    TEST_CHECK(h.context.layerCache().entryCount() == 0);
  }

} // namespace

int main() {
  Harness h;
  if (!h.init()) {
    return 77;
  }
  opacityCase(h);
  roundedClipCase(h, 1.0F);
  roundedClipCase(h, 2.0F);
  roundedClipCase(h, 1.5F);
  knockoutCase(h, 1.0F);
  knockoutCase(h, 2.0F);
  knockoutCase(h, 1.5F);
  scissorCase(h);
  transformedScissorCase(h);
  axisAlignedTransformedCase(h);
  cacheCase(h);
  clipSizeCase(h);
  emptyBoundsCase(h);
  childRemovalCase(h);
  hiddenChangeCase(h);
  blurCase(h);
  lifetimeCase(h);
  oversizedLayerCase(h);
  snapParityCase(h, 1.25F);
  snapParityCase(h, 1.5F);
  snapParityCase(h, 1.0F);
  glStateCase(h);
  cacheTeardownCase(h);
  exceptionCase(h);
  nonLayerUnchangedCase(h);
  contextCleanupCase(h);
  return 0;
}

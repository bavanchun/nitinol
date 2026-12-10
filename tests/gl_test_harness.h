#pragma once

// Headless GLES harness shared by the pixel tests: EGL_MESA_platform_surfaceless + the real backend.
// init() returns false when no surfaceless context can be created (tests then exit 77, meson: skipped).

#include "render/backend/gles_framebuffer.h"
#include "render/backend/render_backend.h"
#include "render/gl_shared_context.h"
#include "render/render_context.h"
#include "render/render_target.h"
#include "render/scene/node.h"
#include "tests/test_check.h"

#include <GLES2/gl2.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <vector>

namespace gl_test {

  inline bool requireGl() {
    const char* value = std::getenv("NITINOL_TEST_REQUIRE_GL");
    return value != nullptr && std::strcmp(value, "1") == 0;
  }

  inline int unavailable() { return requireGl() ? 1 : 77; }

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

  inline bool near(float a, float b, float tol = 0.03F) { return std::abs(a - b) <= tol; }

  struct Harness {
    GlSharedContext shared;
    RenderContext context;
    std::unique_ptr<RenderFramebuffer> framebuffer;

    bool init() {
      try {
        shared.initializeSurfaceless();
      } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", requireGl() ? "GL required" : "skipping", e.what());
        if (requireGl()) {
          std::exit(1);
        }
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

} // namespace gl_test

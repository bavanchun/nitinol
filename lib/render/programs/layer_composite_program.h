#pragma once

#include "render/backend/render_extension.h"
#include "render/core/shader_program.h"
#include "render/core/texture_handle.h"

#include <GLES2/gl2.h>
#include <cstdint>

enum class LayerMaskMode : std::uint8_t {
  None,
  // The layer is multiplied by the mask's alpha.
  Alpha,
  // The layer is multiplied by one minus the mask's alpha (knockout).
  InvertedAlpha,
};

// Rectangle in the bound framebuffer, in buffer pixels with the origin at the top-left.
struct LayerCompositeRect {
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t width = 0;
  std::int32_t height = 0;
};

// Draws a LayerNode's offscreen texture back into the bound framebuffer as one axis-aligned,
// pixel-aligned quad: premultiplied content × opacity × mask factor, then brightness. Both textures were rendered
// with the same scene projection as the bound framebuffer, so their rows are bottom-up.
class LayerCompositeProgram final : public RenderExtension {
public:
  void ensureInitialized();
  void destroy() override;
  void abandon() noexcept override;

  // targetWidth/targetHeight: size of the bound framebuffer in pixels.
  void draw(
      TextureId content, TextureId mask, LayerMaskMode maskMode, float opacity, float brightness,
      LayerCompositeRect rect, std::uint32_t targetWidth, std::uint32_t targetHeight
  ) const;

private:
  ShaderProgram m_program;
  GLint m_positionLocation = -1;
  GLint m_rectLocation = -1;
  GLint m_contentLocation = -1;
  GLint m_maskLocation = -1;
  GLint m_maskModeLocation = -1;
  GLint m_opacityLocation = -1;
  GLint m_brightnessLocation = -1;
};

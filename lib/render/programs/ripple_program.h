#pragma once

#include "render/backend/render_extension.h"
#include "render/core/mat3.h"
#include "render/core/shader_program.h"

#include <GLES2/gl2.h>

struct RippleStyle;

// Draws RippleStyle: a radial gradient disc over the given bounds (premultiplied output).
class RippleProgram final : public RenderExtension {
public:
  void ensureInitialized();
  void destroy() override;
  void abandon() noexcept override;

  // `opacity` multiplies the colour's alpha.
  void draw(
      float surfaceWidth, float surfaceHeight, float width, float height, float opacity, const RippleStyle& style,
      const Mat3& transform = Mat3::identity()
  ) const;

private:
  ShaderProgram m_program;
  GLint m_positionLocation = -1;
  GLint m_surfaceSizeLocation = -1;
  GLint m_quadSizeLocation = -1;
  GLint m_colorLocation = -1;
  GLint m_centerLocation = -1;
  GLint m_radiusLocation = -1;
  GLint m_stopsLocation = -1;
  GLint m_transformLocation = -1;
};

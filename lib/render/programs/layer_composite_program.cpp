#include "render/programs/layer_composite_program.h"

#include <stdexcept>

namespace {

  constexpr char kVertexShaderSource[] = R"(
precision highp float;

attribute vec2 a_position;
// Quad corners in normalized device coordinates: left, top, right, bottom.
uniform vec4 u_rect;
varying vec2 v_texcoord;

void main() {
    // Offscreen layers are drawn with the scene projection, which puts the top row last.
    v_texcoord = vec2(a_position.x, 1.0 - a_position.y);
    gl_Position = vec4(mix(u_rect.x, u_rect.z, a_position.x), mix(u_rect.y, u_rect.w, a_position.y), 0.0, 1.0);
}
)";

  constexpr char kFragmentShaderSource[] = R"(
precision highp float;

uniform sampler2D u_content;
uniform sampler2D u_mask;
uniform int u_mask_mode;
uniform float u_opacity;
uniform float u_brightness;
varying vec2 v_texcoord;

void main() {
    vec4 color = texture2D(u_content, v_texcoord);
    float factor = u_opacity;
    if (u_mask_mode != 0) {
        float coverage = texture2D(u_mask, v_texcoord).a;
        factor *= u_mask_mode == 2 ? 1.0 - coverage : coverage;
    }
    // Premultiplied in, premultiplied out: scaling all four channels keeps colour and alpha consistent.
    vec4 result = color * factor;
    // Brightness shifts the colour by a fraction of the (premultiplied) alpha, so it never lights empty pixels.
    result.rgb = clamp(result.rgb + u_brightness * result.a, 0.0, result.a);
    gl_FragColor = result;
}
)";

} // namespace

void LayerCompositeProgram::ensureInitialized() {
  if (m_program.isValid()) {
    return;
  }

  m_program.create(kVertexShaderSource, kFragmentShaderSource);
  const GLuint id = m_program.id();
  m_positionLocation = glGetAttribLocation(id, "a_position");
  m_rectLocation = glGetUniformLocation(id, "u_rect");
  m_contentLocation = glGetUniformLocation(id, "u_content");
  m_maskLocation = glGetUniformLocation(id, "u_mask");
  m_maskModeLocation = glGetUniformLocation(id, "u_mask_mode");
  m_opacityLocation = glGetUniformLocation(id, "u_opacity");
  m_brightnessLocation = glGetUniformLocation(id, "u_brightness");
  if (m_positionLocation < 0
      || m_rectLocation < 0
      || m_contentLocation < 0
      || m_maskLocation < 0
      || m_maskModeLocation < 0
      || m_opacityLocation < 0
      || m_brightnessLocation < 0) {
    throw std::runtime_error("failed to query layer composite shader locations");
  }
}

void LayerCompositeProgram::destroy() {
  m_program.destroy();
  m_positionLocation = -1;
  m_rectLocation = -1;
  m_contentLocation = -1;
  m_maskLocation = -1;
  m_maskModeLocation = -1;
  m_opacityLocation = -1;
  m_brightnessLocation = -1;
}

void LayerCompositeProgram::abandon() noexcept { m_program.abandon(); }

void LayerCompositeProgram::draw(
    TextureId content, TextureId mask, LayerMaskMode maskMode, float opacity, float brightness, LayerCompositeRect rect,
    std::uint32_t targetWidth, std::uint32_t targetHeight
) const {
  if (!m_program.isValid()
      || !content.valid()
      || rect.width <= 0
      || rect.height <= 0
      || targetWidth == 0
      || targetHeight == 0) {
    return;
  }
  if (maskMode != LayerMaskMode::None && !mask.valid()) {
    return;
  }

  const auto tw = static_cast<float>(targetWidth);
  const auto th = static_cast<float>(targetHeight);
  const float left = static_cast<float>(rect.x) / tw * 2.0F - 1.0F;
  const float right = static_cast<float>(rect.x + rect.width) / tw * 2.0F - 1.0F;
  const float top = 1.0F - static_cast<float>(rect.y) / th * 2.0F;
  const float bottom = 1.0F - static_cast<float>(rect.y + rect.height) / th * 2.0F;

  glUseProgram(m_program.id());
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, maskMode != LayerMaskMode::None ? static_cast<GLuint>(mask.value()) : 0U);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(content.value()));
  glUniform1i(m_contentLocation, 0);
  glUniform1i(m_maskLocation, 1);
  glUniform1i(m_maskModeLocation, static_cast<GLint>(maskMode));
  glUniform1f(m_opacityLocation, opacity);
  glUniform1f(m_brightnessLocation, brightness);
  glUniform4f(m_rectLocation, left, top, right, bottom);

  static constexpr float kQuad[] = {
      0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 1.0F, 0.0F, 1.0F, 1.0F, 0.0F, 1.0F, 1.0F,
  };
  const auto position = static_cast<GLuint>(m_positionLocation);
  glVertexAttribPointer(position, 2, GL_FLOAT, GL_FALSE, 0, kQuad);
  glEnableVertexAttribArray(position);
  glDrawArrays(GL_TRIANGLES, 0, 6);
  glDisableVertexAttribArray(position);
}

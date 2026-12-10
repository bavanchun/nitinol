#include "render/programs/ripple_program.h"

#include "render/core/render_styles.h"

#include <array>
#include <stdexcept>

namespace {

  constexpr char kVertexShaderSource[] = R"(
precision highp float;

attribute vec2 a_position;
uniform vec2 u_surface_size;
uniform vec2 u_quad_size;
uniform mat3 u_transform;
varying vec2 v_pixel;

vec2 to_ndc(vec2 pixel_pos) {
    vec2 normalized = pixel_pos / u_surface_size;
    return vec2(normalized.x * 2.0 - 1.0, 1.0 - normalized.y * 2.0);
}

void main() {
    vec2 local = a_position * u_quad_size;
    vec3 pixel = u_transform * vec3(local, 1.0);
    v_pixel = local;
    gl_Position = vec4(to_ndc(pixel.xy), 0.0, 1.0);
}
)";

  // Mirrors ripple_coverage.h (unit-tested there); keep the two in sync.
  constexpr char kFragmentShaderSource[] = R"(
precision highp float;

uniform vec4 u_color;
uniform vec2 u_center;
uniform float u_radius;
uniform vec2 u_stops;
varying vec2 v_pixel;

void main() {
    float t = length(v_pixel - u_center) / max(u_radius, 1e-4);
    float alpha = 1.0;
    if (t > u_stops.x) {
        alpha = u_stops.y > u_stops.x ? clamp((u_stops.y - t) / (u_stops.y - u_stops.x), 0.0, 1.0) : 0.0;
    }
    alpha *= u_color.a;
    if (alpha <= 0.0) {
        discard;
    }
    gl_FragColor = vec4(u_color.rgb * alpha, alpha);
}
)";

} // namespace

void RippleProgram::ensureInitialized() {
  if (m_program.isValid()) {
    return;
  }

  m_program.create(kVertexShaderSource, kFragmentShaderSource);
  const GLuint id = m_program.id();
  m_positionLocation = glGetAttribLocation(id, "a_position");
  m_surfaceSizeLocation = glGetUniformLocation(id, "u_surface_size");
  m_quadSizeLocation = glGetUniformLocation(id, "u_quad_size");
  m_colorLocation = glGetUniformLocation(id, "u_color");
  m_centerLocation = glGetUniformLocation(id, "u_center");
  m_radiusLocation = glGetUniformLocation(id, "u_radius");
  m_stopsLocation = glGetUniformLocation(id, "u_stops");
  m_transformLocation = glGetUniformLocation(id, "u_transform");

  if (m_positionLocation < 0
      || m_surfaceSizeLocation < 0
      || m_quadSizeLocation < 0
      || m_colorLocation < 0
      || m_centerLocation < 0
      || m_radiusLocation < 0
      || m_stopsLocation < 0
      || m_transformLocation < 0) {
    throw std::runtime_error("failed to query ripple shader locations");
  }
}

void RippleProgram::destroy() {
  m_program.destroy();
  m_positionLocation = -1;
  m_surfaceSizeLocation = -1;
  m_quadSizeLocation = -1;
  m_colorLocation = -1;
  m_centerLocation = -1;
  m_radiusLocation = -1;
  m_stopsLocation = -1;
  m_transformLocation = -1;
}

void RippleProgram::abandon() noexcept { m_program.abandon(); }

void RippleProgram::draw(
    float surfaceWidth, float surfaceHeight, float width, float height, float opacity, const RippleStyle& style,
    const Mat3& transform
) const {
  if (!m_program.isValid() || width <= 0.0F || height <= 0.0F || style.radius <= 0.0F) {
    return;
  }

  const std::array<GLfloat, 12> vertices = {
      0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 1.0F, 0.0F, 1.0F, 1.0F, 0.0F, 1.0F, 1.0F,
  };

  glUseProgram(m_program.id());
  glUniform2f(m_surfaceSizeLocation, surfaceWidth, surfaceHeight);
  glUniform2f(m_quadSizeLocation, width, height);
  glUniform4f(m_colorLocation, style.color.r, style.color.g, style.color.b, style.color.a * opacity);
  glUniform2f(m_centerLocation, style.centerX, style.centerY);
  glUniform1f(m_radiusLocation, style.radius);
  glUniform2f(m_stopsLocation, style.solidStop, style.fadeStop);
  glUniformMatrix3fv(m_transformLocation, 1, GL_FALSE, transform.m.data());
  const auto posAttr = static_cast<GLuint>(m_positionLocation);
  glVertexAttribPointer(posAttr, 2, GL_FLOAT, GL_FALSE, 0, vertices.data());
  glEnableVertexAttribArray(posAttr);
  glDrawArrays(GL_TRIANGLES, 0, 6);
  glDisableVertexAttribArray(posAttr);
}

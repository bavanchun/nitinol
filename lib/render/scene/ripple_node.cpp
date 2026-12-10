#include "render/scene/ripple_node.h"

#include "render/backend/render_backend.h"
#include "render/programs/ripple_program.h"

void RippleNode::draw(RenderBackend& backend, const CustomDrawContext& context) const {
  auto& program = backend.extension<RippleProgram>();
  program.ensureInitialized();
  program.draw(
      context.surfaceWidth, context.surfaceHeight, context.width, context.height, context.opacity, m_style,
      context.transform
  );
}

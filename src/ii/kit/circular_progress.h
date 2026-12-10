#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "render/animation/animation_manager.h"
#include "render/core/color.h"
#include "render/scene/layer_node.h"
#include "render/scene/rect_node.h"
#include "render/scene/ring_node.h"
#include "render/scene/text_node.h"

#include <string>

class Renderer;

namespace ii::kit {

  // end-4 ClippedFilledCircularProgress.qml: a disc whose track is the colour at half alpha and whose progress is a
  // pie sector in the full colour, with a glyph cut out of both (OpacityMask with invert). The default cut-out is
  // the value as a rounded percentage in 12 px Medium text; setIcon() replaces it with a Material Symbol, as the
  // resource and media widgets do.
  //
  // One LayerNode holds the disc and the pie; the cut-out is its inverted mask, so only its alpha matters. The
  // shown value follows setValue() over 800 ms (OutCubic) when an AnimationManager is on the scene and animation
  // is enabled, as `Behavior on degree` does. layout() must run after the text or icon changes, because the
  // renderer's metrics place the cut-out.
  class CircularProgress : public LayerNode {
  public:
    static constexpr float kDefaultSize = 18.0F;
    static constexpr float kLineWidth = 2.0F;
    static constexpr float kAnimationMs = 800.0F;

    explicit CircularProgress(const Appearance& appearance, float size = kDefaultSize);

    // Progress as a fraction, clamped to 0..1.
    void setValue(float value);
    [[nodiscard]] float value() const noexcept { return m_value; }
    // The fraction the pie shows now, part way through the transition.
    [[nodiscard]] float shownValue() const noexcept { return m_shown; }

    // Pie colour; the track is the same colour at half alpha. Defaults to colOnSecondaryContainer.
    void setColor(const Color& color);
    // The Qt shape strokes its sector inset by half a pixel to hide the track bleeding around the pie edge;
    // switch it off where the pie must cover the full disc.
    void setLightBleedingCompensation(bool enabled);
    void setAnimationEnabled(bool enabled) { m_animationEnabled = enabled; }

    // Replaces the percentage with a Material Symbol cut-out (fill 1 by default, as the QML users set it).
    MaterialSymbol* setIcon(std::string name, float iconSize, float fill = 1.0F);
    [[nodiscard]] MaterialSymbol* icon() noexcept { return m_icon; }

    void setAnimationManager(AnimationManager* manager) override;

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    void updateRing();
    void updatePercentText();

    float m_size;
    float m_value = 0.0F;
    float m_shown = 0.0F;
    Color m_color;
    bool m_compensateBleeding = true;
    bool m_animationEnabled = true;
    bool m_pendingAnimation = false;
    AnimationManager::Id m_animation = 0;
    RectNode* m_track = nullptr;
    RingNode* m_ring = nullptr;
    Node* m_maskRoot = nullptr;
    TextNode* m_percent = nullptr;
    MaterialSymbol* m_icon = nullptr;
  };

} // namespace ii::kit

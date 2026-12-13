// Popup: the layer-surface geometry of a StyledPopup window for both bar orientations and edges, and the card
// scene drawn for real.

#include "ii/kit/appearance.h"
#include "ii/kit/popup.h"
#include "render/scene/node.h"
#include "shell/wayland/layer_surface.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <memory>
#include <limits>

namespace {

  using ii::kit::Appearance;
  using ii::kit::PopupBarLayout;
  using ii::kit::PopupCard;
  using ii::kit::PopupPlacement;
  using ii::kit::PopupTarget;

  void horizontalCase() {
    const PopupTarget target{.x = 100.0F, .y = 0.0F, .width = 40.0F, .height = 40.0F};
    // A 200 x 100 content: the card is 220 x 120 and the window adds 10 px of shadow room on every side.
    PopupPlacement top = ii::kit::placePopup(PopupBarLayout{1920.0F, 1080.0F}, target, 200.0F, 100.0F);
    TEST_CHECK(top.anchor == (LayerShellAnchor::Top | LayerShellAnchor::Left));
    TEST_CHECK(top.width == 240 && top.height == 140);
    TEST_CHECK(top.marginLeft == 10); // 100 + (40 - 220) / 2
    TEST_CHECK(top.marginTop == 40);  // the bar's height
    TEST_NEAR(top.cardX, 10.0F, 0.0F);
    TEST_NEAR(top.cardY, 10.0F, 0.0F);
    TEST_NEAR(top.cardWidth, 220.0F, 0.0F);
    TEST_NEAR(top.cardHeight, 120.0F, 0.0F);

    // A bar at the bottom: the window hugs the bottom edge instead, above the bar.
    PopupBarLayout bottomBar{1920.0F, 1080.0F};
    bottomBar.bottom = true;
    const PopupPlacement bottom = ii::kit::placePopup(bottomBar, target, 200.0F, 100.0F);
    TEST_CHECK(bottom.anchor == (LayerShellAnchor::Bottom | LayerShellAnchor::Left));
    TEST_CHECK(bottom.marginBottom == 40);
    TEST_CHECK(bottom.marginLeft == 10);

    // A floating bar is taller, so the popup sits lower.
    PopupBarLayout floating{1920.0F, 1080.0F};
    floating.barHeight = Appearance::barHeight(1);
    TEST_CHECK(ii::kit::placePopup(floating, target, 200.0F, 100.0F).marginTop == 50);

    // A target far to the right of a narrow card.
    const PopupPlacement wide = ii::kit::placePopup(PopupBarLayout{1920.0F, 1080.0F}, PopupTarget{500.0F, 0.0F, 21.0F, 40.0F}, 51.0F, 10.0F);
    TEST_CHECK(wide.marginLeft == 500 + (21 - 71) / 2);
    TEST_CHECK(wide.width == 91 && wide.height == 50);
  }

  void boundsCase() {
    PopupBarLayout bar{1920.0F, 1080.0F};
    bar.outputWidth = 300.0F;
    bar.outputHeight = 200.0F;
    TEST_CHECK(ii::kit::placePopup(bar, PopupTarget{0, 0, 20, 20}, 80, 20).marginLeft == 0);
    TEST_CHECK(ii::kit::placePopup(bar, PopupTarget{290, 0, 20, 20}, 80, 20).marginLeft == 180);
    TEST_CHECK(ii::kit::placePopup(bar, PopupTarget{100, 0, 20, 20}, 400, 20).marginLeft == 0);
    TEST_CHECK(ii::kit::placePopup(bar, PopupTarget{80.5F, 0, 20, 20}, 80, 20).marginLeft == 41);
    TEST_CHECK(ii::kit::placePopup(bar, PopupTarget{std::numeric_limits<float>::quiet_NaN(), 0, 20, 20}, 80, 20).marginLeft == 0);
  }

  void verticalCase() {
    PopupBarLayout bar{1920.0F, 1080.0F};
    bar.vertical = true;
    const PopupTarget target{.x = 0.0F, .y = 200.0F, .width = 46.0F, .height = 30.0F};
    const PopupPlacement left = ii::kit::placePopup(bar, target, 100.0F, 50.0F);
    TEST_CHECK(left.anchor == (LayerShellAnchor::Top | LayerShellAnchor::Left));
    TEST_CHECK(left.marginLeft == 46);
    TEST_CHECK(left.marginTop == 200); // the target's own y, as StyledPopup.qml reads it

    bar.bottom = true; // a vertical bar on the right
    const PopupPlacement right = ii::kit::placePopup(bar, target, 100.0F, 50.0F);
    TEST_CHECK(right.anchor == (LayerShellAnchor::Top | LayerShellAnchor::Right));
    TEST_CHECK(right.marginRight == 46);
  }

  void outputBoundCase() {
    // Content far larger than the output: the window stays within the output less the bar, the card fills it.
    PopupBarLayout bar{300.0F, 200.0F};
    const PopupTarget target{.x = 100.0F, .y = 0.0F, .width = 20.0F, .height = 20.0F};
    const PopupPlacement huge = ii::kit::placePopup(bar, target, 1.0e6F, 1.0e6F, 8.0F);
    TEST_CHECK(huge.width <= 300U && huge.width >= 299U);
    TEST_CHECK(huge.height <= 160U && huge.height >= 159U);
    TEST_CHECK(huge.marginLeft == 0 && huge.marginTop == 40);
    TEST_NEAR(huge.cardWidth, 300.0F - 20.0F - 8.0F, 0.0F);
    TEST_NEAR(huge.cardHeight, 160.0F - 20.0F - 8.0F, 0.0F);
    // A vertical bar takes its width off the side instead.
    bar.vertical = true;
    const PopupPlacement beside = ii::kit::placePopup(bar, target, 1.0e6F, 1.0e6F);
    TEST_NEAR(beside.cardWidth, 300.0F - 46.0F - 20.0F, 0.0F);
    TEST_NEAR(beside.cardHeight, 200.0F - 20.0F, 0.0F);
    // An output of unknown size bounds nothing; content that fits is unchanged.
    TEST_NEAR(ii::kit::placePopup(PopupBarLayout{0.0F, 0.0F}, target, 500.0F, 400.0F).cardWidth, 520.0F, 0.0F);
    TEST_NEAR(ii::kit::placePopup(PopupBarLayout{1920.0F, 1080.0F}, target, 500.0F, 400.0F).cardHeight, 420.0F, 0.0F);
  }

  void backgroundMarginCase() {
    // Extra room on the sides that do not touch the bar: the card moves clear of it and the window grows.
    const PopupTarget target{.x = 100.0F, .y = 0.0F, .width = 40.0F, .height = 40.0F};
    const PopupPlacement plain = ii::kit::placePopup(PopupBarLayout{1920.0F, 1080.0F}, target, 200.0F, 100.0F);
    const PopupPlacement padded = ii::kit::placePopup(PopupBarLayout{1920.0F, 1080.0F}, target, 200.0F, 100.0F, 8.0F);
    TEST_CHECK(padded.width == plain.width + 8 && padded.height == plain.height + 8);
    TEST_NEAR(padded.cardX, plain.cardX, 0.0F); // touches the left edge's side
    TEST_NEAR(padded.cardY, plain.cardY, 0.0F); // touches the top edge's side
    PopupBarLayout bottomBar{1920.0F, 1080.0F};
    bottomBar.bottom = true;
    const PopupPlacement fromBottom = ii::kit::placePopup(bottomBar, target, 200.0F, 100.0F, 8.0F);
    TEST_NEAR(fromBottom.cardY, 18.0F, 0.0F); // no longer the anchored side
  }

  void cardCase(gl_test::Harness& harness) {
    const Appearance appearance;
    const PopupTarget target{.x = 100.0F, .y = 0.0F, .width = 40.0F, .height = 40.0F};
    const PopupPlacement placement = ii::kit::placePopup(PopupBarLayout{1920.0F, 1080.0F}, target, 60.0F, 30.0F);
    // 80 x 50 card in a 100 x 70 window.
    TEST_CHECK(placement.width == 100 && placement.height == 70);

    PopupCard card(appearance);
    auto content = std::make_unique<Node>();
    content->setSize(60.0F, 30.0F);
    card.setContent(std::move(content), placement);
    TEST_NEAR(card.width(), 100.0F, 0.0F);
    TEST_NEAR(card.height(), 70.0F, 0.0F);
    TEST_NEAR(card.children().at(1)->x(), 10.0F, 0.0F); // the card
    TEST_NEAR(card.children().at(1)->children().at(0)->x(), 10.0F, 0.0F); // the content, padded inside it

    const gl_test::Image image = harness.render(card, 100.0F, 70.0F, 1.0F);
    const Color fill = appearance.m3colors().surfaceContainer;
    // Inside the card: the surface container colour, opaque.
    TEST_NEAR(image.at(50, 35).a, 1.0F, 0.02F);
    TEST_NEAR(image.at(50, 35).r, fill.r, 0.03F);
    // The border is drawn on the card's edge.
    TEST_NEAR(image.at(50, 10).a, 1.0F, 0.02F);
    // The shadow falls just below the card and fades out toward the window's edge.
    const float under = image.at(50, 61).a;
    TEST_CHECK(under > 0.02F);
    TEST_CHECK(image.at(50, 61).a > image.at(50, 68).a);
    TEST_NEAR(image.at(0, 0).a, 0.0F, 0.01F);
    // The card's corner is rounded (radius 12): the window's corner of the card is not filled.
    TEST_CHECK(image.at(11, 11).a < 0.9F);
  }

} // namespace

int main() {
  horizontalCase();
  boundsCase();
  verticalCase();
  outputBoundCase();
  backgroundMarginCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  cardCase(harness);
  return 0;
}

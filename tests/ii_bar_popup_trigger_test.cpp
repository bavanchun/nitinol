// PopupTrigger: the containsMouse of the MouseArea a bar popup watches, with hover on and with
// bar.tooltips.clickToShow (press and hold, dragging out and back, release inside and outside, a press handed on, a
// lost grab, switching the setting), and the same through a real InputDispatcher.

#include "ii/bar/popup_trigger.h"
#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/node.h"
#include "tests/test_check.h"

#include <linux/input-event-codes.h>
#include <memory>
#include <vector>

namespace {

  using ii::bar::PopupTrigger;

  struct Recorder {
    std::vector<bool> changes;
    void attach(PopupTrigger& trigger) {
      trigger.setOnChanged([this](bool containsMouse) { changes.push_back(containsMouse); });
    }
  };

  void hoverCase() {
    InputArea area;
    area.setSize(40.0F, 40.0F);
    PopupTrigger trigger(area);
    Recorder recorder;
    recorder.attach(trigger);

    // Hover shows and hides; a click in between changes nothing.
    area.dispatchEnter(5.0F, 5.0F);
    TEST_CHECK(trigger.containsMouse());
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
    TEST_CHECK(trigger.containsMouse());
    area.dispatchLeave();
    TEST_CHECK(!trigger.containsMouse());
    TEST_CHECK((recorder.changes == std::vector<bool>{true, false}));

    // A held press follows the pointer as QQuickMouseArea::mouseMoveEvent does, with hover too.
    recorder.changes.clear();
    area.dispatchEnter(5.0F, 5.0F);
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    area.dispatchMotion(60.0F, 5.0F);
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchMotion(40.0F, 40.0F); // the edge is inside, as QRectF::contains has it
    TEST_CHECK(trigger.containsMouse());
    // Released inside: still hovered.
    area.dispatchPress(40.0F, 40.0F, BTN_LEFT, false);
    TEST_CHECK(trigger.containsMouse());
    // Motion without a press is hover motion: nothing changes.
    area.dispatchMotion(60.0F, 5.0F);
    TEST_CHECK(trigger.containsMouse());
    area.dispatchLeave();
    TEST_CHECK((recorder.changes == std::vector<bool>{true, false, true, false}));
  }

  void clickToShowCase() {
    InputArea area;
    area.setSize(40.0F, 40.0F);
    PopupTrigger trigger(area);
    trigger.setHoverEnabled(false);
    TEST_CHECK(!trigger.hoverEnabled());
    Recorder recorder;
    recorder.attach(trigger);

    // Hovering shows nothing.
    area.dispatchEnter(5.0F, 5.0F);
    area.dispatchMotion(6.0F, 6.0F);
    TEST_CHECK(recorder.changes.empty());

    // Press and hold shows it; the release hides it.
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    TEST_CHECK(trigger.containsMouse());
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
    TEST_CHECK(!trigger.containsMouse());
    TEST_CHECK((recorder.changes == std::vector<bool>{true, false}));
    // Motion after the release does nothing.
    area.dispatchMotion(7.0F, 7.0F);
    TEST_CHECK(!trigger.containsMouse());

    // Dragged out the popup hides, dragged back it shows; released outside it stays hidden.
    recorder.changes.clear();
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    area.dispatchMotion(-1.0F, 5.0F);
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchMotion(5.0F, 39.0F);
    TEST_CHECK(trigger.containsMouse());
    area.dispatchMotion(5.0F, 41.0F);
    area.dispatchPress(5.0F, 41.0F, BTN_LEFT, false);
    TEST_CHECK(!trigger.containsMouse());
    TEST_CHECK((recorder.changes == std::vector<bool>{true, false, true, false}));

    // A lost grab and a leave both end the press.
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    area.dispatchCancel();
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchMotion(6.0F, 6.0F);
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    area.dispatchLeave();
    TEST_CHECK(!trigger.containsMouse());

    // Switching back to hover drops a held press; hover works again.
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    trigger.setHoverEnabled(true);
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchMotion(6.0F, 6.0F);
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchEnter(5.0F, 5.0F);
    TEST_CHECK(trigger.containsMouse());
  }

  void passedOnCase() {
    InputArea area;
    area.setSize(40.0F, 40.0F);
    area.setAcceptedButtons(InputArea::buttonMask({BTN_LEFT, BTN_RIGHT}));
    std::vector<std::uint32_t> presses;
    PopupTrigger trigger(
        area,
        [&](const InputArea::PointerData& data) {
          if (data.pressed) {
            presses.push_back(data.button);
          }
        },
        InputArea::buttonMask(BTN_RIGHT)
    );
    trigger.setHoverEnabled(false);

    // The right press reaches the widget's handler but does not show the popup.
    area.dispatchPress(5.0F, 5.0F, BTN_RIGHT, true);
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchMotion(6.0F, 6.0F);
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchPress(5.0F, 5.0F, BTN_RIGHT, false);
    // A right press during a held left press ends it, as Qt clears every pressed button.
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    TEST_CHECK(trigger.containsMouse());
    area.dispatchPress(5.0F, 5.0F, BTN_RIGHT, true);
    TEST_CHECK(!trigger.containsMouse());
    area.dispatchMotion(6.0F, 6.0F);
    TEST_CHECK(!trigger.containsMouse());
    TEST_CHECK((presses == std::vector<std::uint32_t>{BTN_RIGHT, BTN_LEFT, BTN_RIGHT}));

    // With hover the right press leaves the hover alone.
    trigger.setHoverEnabled(true);
    area.dispatchEnter(5.0F, 5.0F);
    area.dispatchPress(5.0F, 5.0F, BTN_RIGHT, true);
    area.dispatchPress(5.0F, 5.0F, BTN_RIGHT, false);
    TEST_CHECK(trigger.containsMouse());
  }

  void dispatcherCase() {
    // The real event path: the dispatcher captures the press, sends motion outside to the area, and reports the leave
    // only after the release.
    Node root;
    root.setSize(200.0F, 40.0F);
    auto* area = static_cast<InputArea*>(root.addChild(std::make_unique<InputArea>()));
    area->setPosition(50.0F, 0.0F);
    area->setSize(40.0F, 40.0F);
    PopupTrigger trigger(*area);
    trigger.setHoverEnabled(false);

    InputDispatcher dispatcher;
    dispatcher.setSceneRoot(&root);
    dispatcher.pointerEnter(60.0F, 10.0F, 1);
    TEST_CHECK(!trigger.containsMouse());
    dispatcher.pointerButton(60.0F, 10.0F, BTN_LEFT, true, 2, 0, false);
    TEST_CHECK(trigger.containsMouse());
    dispatcher.pointerMotion(150.0F, 10.0F, 0);
    TEST_CHECK(!trigger.containsMouse());
    dispatcher.pointerMotion(70.0F, 10.0F, 0);
    TEST_CHECK(trigger.containsMouse());
    dispatcher.pointerMotion(150.0F, 10.0F, 0);
    dispatcher.pointerButton(150.0F, 10.0F, BTN_LEFT, false, 3, 0, false);
    TEST_CHECK(!trigger.containsMouse());
    // Pressing elsewhere does nothing; the pointer leaving the surface mid-press hides it.
    dispatcher.pointerButton(150.0F, 10.0F, BTN_LEFT, true, 4, 0, false);
    dispatcher.pointerButton(150.0F, 10.0F, BTN_LEFT, false, 5, 0, false);
    TEST_CHECK(!trigger.containsMouse());
    dispatcher.pointerMotion(60.0F, 10.0F, 0);
    dispatcher.pointerButton(60.0F, 10.0F, BTN_LEFT, true, 6, 0, false);
    TEST_CHECK(trigger.containsMouse());
    dispatcher.pointerLeave();
    TEST_CHECK(!trigger.containsMouse());
    dispatcher.setSceneRoot(nullptr);
  }

} // namespace

int main() {
  hoverCase();
  clickToShowCase();
  passedOnCase();
  dispatcherCase();
  return 0;
}

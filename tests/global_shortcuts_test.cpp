#include "shell/wayland/hyprland/global_shortcut_registry.h"
#include "tests/test_check.h"

#include <memory>
#include <string>
#include <vector>

namespace {

  ShortcutSpec spec(std::string appId, std::string name) {
    return ShortcutSpec{.appId = std::move(appId), .name = std::move(name), .description = "d"};
  }

  void validatesNames() {
    TEST_CHECK(ShortcutRegistry::validate(spec("quickshell", "barToggle")).has_value());
    TEST_CHECK(ShortcutRegistry::validate(spec("", "barToggle")).error() == ShortcutError::EmptyAppId);
    TEST_CHECK(ShortcutRegistry::validate(spec("quickshell", "")).error() == ShortcutError::EmptyName);
    TEST_CHECK(ShortcutRegistry::validate(spec("quick:shell", "a")).error() == ShortcutError::InvalidCharacter);
    TEST_CHECK(ShortcutRegistry::validate(spec("quickshell", "a:b")).error() == ShortcutError::InvalidCharacter);
    TEST_CHECK(ShortcutRegistry::validate(spec("quickshell", "a\nb")).error() == ShortcutError::InvalidCharacter);
    TEST_CHECK(
        ShortcutRegistry::validate(spec("quickshell", std::string("a\0b", 3))).error()
        == ShortcutError::InvalidCharacter
    );
  }

  void addFindRemove() {
    ShortcutRegistry registry;
    auto first = registry.add(spec("quickshell", "barToggle"), {});
    TEST_CHECK(first.has_value());
    TEST_CHECK(registry.find("quickshell", "barToggle") == *first);
    TEST_CHECK(registry.find("quickshell", "barOpen") == nullptr);
    TEST_CHECK(registry.find("other", "barToggle") == nullptr);

    TEST_CHECK(registry.add(spec("quickshell", "barToggle"), {}).error() == ShortcutError::Duplicate);
    // Same name under another app id is a different shortcut.
    TEST_CHECK(registry.add(spec("other", "barToggle"), {}).has_value());
    TEST_CHECK(!registry.add(spec("", "x"), {}).has_value());
    TEST_CHECK(registry.entries().size() == 2);

    // Entry addresses stay stable while other entries come and go.
    auto* stable = *first;
    TEST_CHECK(registry.add(spec("quickshell", "barOpen"), {}).has_value());
    TEST_CHECK(registry.find("quickshell", "barToggle") == stable);

    stable->proxy = reinterpret_cast<hyprland_global_shortcut_v1*>(0x1);
    hyprland_global_shortcut_v1* proxy = nullptr;
    TEST_CHECK(registry.remove("quickshell", "barToggle", &proxy));
    TEST_CHECK(proxy == reinterpret_cast<hyprland_global_shortcut_v1*>(0x1));
    TEST_CHECK(!registry.remove("quickshell", "barToggle"));
    TEST_CHECK(registry.find("quickshell", "barToggle") == nullptr);
    TEST_CHECK(registry.add(spec("quickshell", "barToggle"), {}).has_value());
  }

  void dispatchesToTheEntryCallback() {
    ShortcutRegistry registry;
    std::vector<std::string> log;
    auto toggle = registry.add(spec("quickshell", "barToggle"), [&](const ShortcutEvent& event) {
      log.push_back(
          std::string("toggle:")
          + (event.action == ShortcutAction::Pressed ? "down" : "up")
          + ":"
          + std::to_string(event.seconds)
          + "."
          + std::to_string(event.nanoseconds)
      );
    });
    auto open = registry.add(spec("quickshell", "barOpen"), [&](const ShortcutEvent&) { log.push_back("open"); });
    auto inert = registry.add(spec("quickshell", "inert"), {});
    TEST_CHECK(toggle.has_value() && open.has_value() && inert.has_value());

    ShortcutRegistry::dispatch(**toggle, makeShortcutEvent(ShortcutAction::Pressed, 1, 2, 3));
    ShortcutRegistry::dispatch(**toggle, makeShortcutEvent(ShortcutAction::Released, 0, 5, 6));
    ShortcutRegistry::dispatch(**open, makeShortcutEvent(ShortcutAction::Pressed, 0, 0, 0));
    ShortcutRegistry::dispatch(**inert, makeShortcutEvent(ShortcutAction::Pressed, 0, 0, 0));

    TEST_CHECK(log.size() == 3);
    TEST_CHECK(log[0] == "toggle:down:4294967298.3");
    TEST_CHECK(log[1] == "toggle:up:5.6");
    TEST_CHECK(log[2] == "open");
  }

  void callbackCanRemoveEntriesWhileRunning() {
    ShortcutRegistry registry;
    bool completed = false;
    auto payload = std::make_shared<int>(42);
    auto self = registry.add(spec("quickshell", "barToggle"), [&, payload](const ShortcutEvent&) {
      TEST_CHECK(registry.remove("quickshell", "barToggle"));
      TEST_CHECK(registry.remove("quickshell", "barOpen"));
      TEST_CHECK(*payload == 42);
      completed = true;
    });
    TEST_CHECK(self.has_value());
    TEST_CHECK(registry.add(spec("quickshell", "barOpen"), {}).has_value());
    ShortcutRegistry::dispatch(**self, {});
    TEST_CHECK(completed);
    TEST_CHECK(registry.entries().empty());
  }

  void messagesAreNonEmpty() {
    for (auto e :
         {ShortcutError::EmptyAppId, ShortcutError::EmptyName, ShortcutError::InvalidCharacter,
          ShortcutError::Duplicate}) {
      TEST_CHECK(!shortcutErrorMessage(e).empty());
    }
  }

} // namespace

int main() {
  validatesNames();
  addFindRemove();
  dispatchesToTheEntryCallback();
  callbackCanRemoveEntriesWhileRunning();
  messagesAreNonEmpty();
  return 0;
}

#include "ii/legacy_state.h"
#include "tests/test_check.h"

#include <string>
#include <vector>

namespace {

  using ii::LegacyKey;
  using ii::LegacyState;

  void defaultsCase() {
    const LegacyState state;
    TEST_CHECK(!state.screenLocked());
    TEST_CHECK(!state.superDown());
    TEST_CHECK(state.superReleaseMightTrigger());
    TEST_CHECK(!state.notifSilent());
    TEST_CHECK(state.notifUnread() == 0);
    TEST_CHECK(state.hyprsunsetGamma() == 100);
  }

  void keyNamesCase() {
    for (std::size_t i = 0; i < ii::kLegacyKeyCount; ++i) {
      const auto key = static_cast<LegacyKey>(i);
      TEST_CHECK(ii::parseLegacyKey(ii::legacyKeyName(key)) == key);
    }
    TEST_CHECK(!ii::parseLegacyKey("").has_value());
    TEST_CHECK(!ii::parseLegacyKey("ScreenLocked").has_value());
    TEST_CHECK(!ii::parseLegacyKey("barOpen").has_value());
  }

  void boolCase() {
    LegacyState state;
    for (const char* name :
         {"screenLocked", "sidebarLeftOpen", "sidebarRightOpen", "overviewOpen", "mediaControlsOpen", "oskOpen",
          "superDown", "notifSilent"}) {
      const auto key = *ii::parseLegacyKey(name);
      const auto on = state.set(name, "true");
      TEST_CHECK(on.ok && on.changed);
      TEST_CHECK(state.flag(key));
      const auto again = state.set(name, "true");
      TEST_CHECK(again.ok && !again.changed);
      const auto off = state.set(name, "false");
      TEST_CHECK(off.ok && off.changed);
      TEST_CHECK(!state.flag(key));
    }
    const auto release = state.set("superReleaseMightTrigger", "false");
    TEST_CHECK(release.ok && release.changed);
    TEST_CHECK(!state.superReleaseMightTrigger());
  }

  void intCase() {
    LegacyState state;
    TEST_CHECK(state.set("notifUnread", "7").changed);
    TEST_CHECK(state.notifUnread() == 7);
    TEST_CHECK(state.set("notifUnread", "0").changed);
    TEST_CHECK(state.set("hyprsunsetGamma", "42").changed);
    TEST_CHECK(state.hyprsunsetGamma() == 42);
    TEST_CHECK(state.set("hyprsunsetGamma", "100").changed);
  }

  void strictRejectionCase() {
    LegacyState state;
    TEST_CHECK(state.set("screenLocked", "true").ok);
    TEST_CHECK(state.set("notifUnread", "5").ok);
    TEST_CHECK(state.set("hyprsunsetGamma", "60").ok);

    int changes = 0;
    state.subscribe([&changes](LegacyKey) { ++changes; });

    const std::vector<std::pair<std::string, std::string>> bad{
        {"nope", "true"},
        {"", "true"},
        {"screenLocked", ""},
        {"screenLocked", "True"},
        {"screenLocked", "1"},
        {"screenLocked", "on"},
        {"screenLocked", "true "},
        {"notifUnread", "-1"},
        {"notifUnread", "+3"},
        {"notifUnread", "3.5"},
        {"notifUnread", "3x"},
        {"notifUnread", " 3"},
        {"notifUnread", ""},
        {"notifUnread", "true"},
        {"notifUnread", "1000001"},
        {"notifUnread", "99999999999999999999"},
        {"hyprsunsetGamma", "101"},
        {"hyprsunsetGamma", "-5"},
        {"hyprsunsetGamma", "1e2"},
        {"hyprsunsetGamma", "50.0"},
        {"hyprsunsetGamma", "false"},
    };
    for (const auto& [key, value] : bad) {
      const auto result = state.set(key, value);
      TEST_CHECK(!result.ok);
      TEST_CHECK(!result.changed);
      TEST_CHECK(!result.error.empty());
    }
    TEST_CHECK(changes == 0);
    TEST_CHECK(state.screenLocked());
    TEST_CHECK(state.notifUnread() == 5);
    TEST_CHECK(state.hyprsunsetGamma() == 60);
  }

  void callbackCase() {
    LegacyState state;
    std::vector<LegacyKey> seen;
    std::vector<bool> lockedAtCall;
    const auto id = state.subscribe([&](LegacyKey key) {
      seen.push_back(key);
      lockedAtCall.push_back(state.screenLocked());
    });

    TEST_CHECK(state.set("screenLocked", "true").changed);
    TEST_CHECK(state.set("screenLocked", "true").ok); // no change, no callback
    TEST_CHECK(state.set("notifUnread", "2").changed);
    TEST_CHECK(!state.set("bogus", "1").ok);
    TEST_CHECK(seen.size() == 2);
    TEST_CHECK(seen[0] == LegacyKey::ScreenLocked && seen[1] == LegacyKey::NotifUnread);
    TEST_CHECK(lockedAtCall[0]); // the value is already stored when the callback runs

    state.unsubscribe(id);
    TEST_CHECK(state.set("screenLocked", "false").changed);
    TEST_CHECK(seen.size() == 2);
  }

  void reentrantCallbackCase() {
    LegacyState state;
    int calls = 0;
    LegacyState::SubscriptionId self = 0;
    self = state.subscribe([&](LegacyKey) {
      ++calls;
      state.unsubscribe(self);
      state.subscribe([&](LegacyKey) { ++calls; });
    });
    TEST_CHECK(state.set("superDown", "true").changed);
    TEST_CHECK(calls == 1);
    TEST_CHECK(state.set("superDown", "false").changed);
    TEST_CHECK(calls == 2);
  }

  void unsubscribeDuringDispatchCase() {
    LegacyState state;
    int calls = 0;
    LegacyState::SubscriptionId later = 0;
    state.subscribe([&](LegacyKey) { state.unsubscribe(later); });
    later = state.subscribe([&](LegacyKey) { ++calls; });
    TEST_CHECK(state.set("superDown", "true").changed);
    TEST_CHECK(calls == 0);
  }

  void barActionCase() {
    using ii::LegacyBarAction;
    TEST_CHECK(ii::parseLegacyBarAction("toggle") == LegacyBarAction::Toggle);
    TEST_CHECK(ii::parseLegacyBarAction("open") == LegacyBarAction::Open);
    TEST_CHECK(ii::parseLegacyBarAction("close") == LegacyBarAction::Close);
    TEST_CHECK(!ii::parseLegacyBarAction("Toggle").has_value());
    TEST_CHECK(!ii::parseLegacyBarAction("").has_value());

    LegacyState state;
    TEST_CHECK(!state.requestBarAction(LegacyBarAction::Open));
    std::vector<LegacyBarAction> got;
    state.setBarActionHandler([&got](LegacyBarAction action) { got.push_back(action); });
    TEST_CHECK(state.requestBarAction(LegacyBarAction::Toggle));
    TEST_CHECK(state.requestBarAction(LegacyBarAction::Close));
    TEST_CHECK(got.size() == 2 && got[0] == LegacyBarAction::Toggle && got[1] == LegacyBarAction::Close);
  }

} // namespace

int main() {
  defaultsCase();
  keyNamesCase();
  boolCase();
  intCase();
  strictRejectionCase();
  callbackCase();
  reentrantCallbackCase();
  unsubscribeDuringDispatchCase();
  barActionCase();
  return 0;
}

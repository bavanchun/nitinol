#include "dbus/mpris/mpris_service.h"
#include "dbus/session_bus.h"
#include "tests/test_check.h"

int main() {
  SessionBus bus;
  MprisService service(bus, false);
  int original = 0;
  int first = 0;
  int second = 0;
  service.setChangeCallback([&] { ++original; });
  const auto one = service.addChangeListener([&] { ++first; });
  const auto two = service.addChangeListener([&] { ++second; });
  service.setPreferredPlayers({"one"});
  TEST_CHECK(original == 1 && first == 1 && second == 1);
  service.removeChangeListener(one);
  service.setPreferredPlayers({"two"});
  TEST_CHECK(original == 2 && first == 1 && second == 2);
  service.removeChangeListener(two);
  return 0;
}

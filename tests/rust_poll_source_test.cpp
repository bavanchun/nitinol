// Start -> wake -> stop ordering of the Rust core, seen from the C++ main-loop side.

#include "core/nitinol_core.rs.h"
#include "core_bridge/rust_poll_source.h"
#include "tests/test_check.h"

#include <cerrno>
#include <cstddef>
#include <fcntl.h>
#include <filesystem>
#include <iterator>
#include <poll.h>
#include <string>
#include <unistd.h>
#include <vector>

using noctalia::core_bridge::RustPollSource;

namespace {

  std::size_t threadCount() {
    return static_cast<std::size_t>(
        std::distance(std::filesystem::directory_iterator("/proc/self/task"), std::filesystem::directory_iterator{})
    );
  }

  // pthread_join() returns once the kernel clears the thread's tid, slightly before /proc/self/task drops the
  // entry; give that bookkeeping a moment before declaring a leak.
  bool threadsSettleTo(std::size_t expected) {
    for (int i = 0; i < 200; ++i) {
      if (threadCount() == expected) {
        return true;
      }
      ::usleep(5000);
    }
    return threadCount() == expected;
  }

  bool fdIsOpen(int fd) { return ::fcntl(fd, F_GETFD) != -1 || errno != EBADF; }

  // One main-loop iteration the way MainLoop drives a source.
  bool pollOnce(RustPollSource& source, int timeoutMs) {
    std::vector<pollfd> fds;
    const std::size_t start = source.addPollFds(fds);
    if (fds.empty()) {
      return false;
    }
    const int ready = ::poll(fds.data(), fds.size(), timeoutMs);
    source.dispatch(fds, start);
    return ready > 0;
  }

  void startWakeStopInOrder() {
    const std::size_t baseThreads = threadCount();
    RustPollSource source;
    TEST_CHECK(!source.running());
    std::vector<pollfd> fds;
    source.addPollFds(fds);
    TEST_CHECK(fds.empty());

    int callbacks = 0;
    source.setWakeCallback([&] { ++callbacks; });

    // Start: one runtime thread, a readable fd owned by this side.
    TEST_CHECK(source.start());
    TEST_CHECK(source.running());
    const int fd = source.fd();
    TEST_CHECK(fd >= 0);
    TEST_CHECK((::fcntl(fd, F_GETFD) & FD_CLOEXEC) != 0);
    TEST_CHECK(threadCount() > baseThreads);
    TEST_CHECK(source.start()); // already running: no-op
    TEST_CHECK(source.fd() == fd);

    // Wake: the 1 s heartbeat makes the fd readable; dispatch drains it and pulls the snapshot.
    TEST_CHECK(pollOnce(source, 3000));
    TEST_CHECK(source.wakes() >= 1);
    TEST_CHECK(callbacks == 1);
    TEST_CHECK(source.heartbeats() >= 1);
    // Level-triggered poll: once drained, the fd is quiet until the next heartbeat.
    pollfd quiet{.fd = fd, .events = POLLIN, .revents = 0};
    TEST_CHECK(::poll(&quiet, 1, 0) == 0);

    // Stop: Rust threads are joined before stop() returns, then our duplicate is closed.
    source.stop();
    TEST_CHECK(!source.running());
    TEST_CHECK(threadsSettleTo(baseThreads));
    TEST_CHECK(!fdIsOpen(fd));
    source.dispatch({pollfd{.fd = fd, .events = POLLIN, .revents = POLLIN}}, 0);
    TEST_CHECK(callbacks == 1);
    source.stop(); // idempotent
    TEST_CHECK(source.heartbeats() >= 1);
  }

  void destructorStopsCore() {
    const std::size_t baseThreads = threadCount();
    {
      RustPollSource source;
      TEST_CHECK(source.start());
      TEST_CHECK(threadCount() > baseThreads);
    }
    TEST_CHECK(threadsSettleTo(baseThreads));
  }

  void rawBridgeContract() {
    TEST_CHECK(!RustPollSource::version().empty());

    noctalia::core_bridge::core_stop(); // without start: no-op
    const int fd = noctalia::core_bridge::core_start();
    TEST_CHECK(fd >= 0);
    TEST_CHECK(noctalia::core_bridge::core_start() == -EALREADY);
    noctalia::core_bridge::core_stop();
    noctalia::core_bridge::core_stop();
    TEST_CHECK(fdIsOpen(fd)); // the duplicate belongs to C++; Rust never closes it
    ::close(fd);
  }

} // namespace

int main() {
  startWakeStopInOrder();
  destructorStopsCore();
  rawBridgeContract();
  return 0;
}

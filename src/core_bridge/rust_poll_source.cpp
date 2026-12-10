#include "core_bridge/rust_poll_source.h"

#include "core/log.h"
#include "core/nitinol_core.rs.h"

#include <cerrno>
#include <cstring>
#include <unistd.h>

namespace noctalia::core_bridge {

  namespace {
    constexpr Logger kLog("rust");
  } // namespace

  RustPollSource::~RustPollSource() { stop(); }

  bool RustPollSource::start() {
    if (running()) {
      return true;
    }
    const int fd = core_start();
    if (fd < 0) {
      kLog.error("rust core failed to start: {}", std::strerror(-fd));
      return false;
    }
    m_fd = fd;
    m_heartbeats = 0;
    m_wakes = 0;
    kLog.info("rust core {} started", version());
    return true;
  }

  void RustPollSource::stop() {
    if (!running()) {
      return;
    }
    // Joins every Rust thread: after this returns nothing writes to the eventfd,
    // so closing our duplicate cannot race with Rust.
    core_stop();
    ::close(m_fd);
    m_fd = -1;
    kLog.debug("rust core stopped after {} heartbeats", m_heartbeats);
  }

  std::string RustPollSource::version() { return std::string(core_version()); }

  void RustPollSource::dispatch(const std::vector<pollfd>& fds, std::size_t startIdx) {
    if (!running() || startIdx >= fds.size()) {
      return;
    }
    const auto revents = fds[startIdx].revents;
    if ((revents & (POLLERR | POLLNVAL)) != 0) {
      kLog.warn("rust core eventfd reported an error; stopping the core");
      stop();
      return;
    }
    if ((revents & POLLIN) == 0) {
      return;
    }
    drain();
    const std::uint64_t taken = core_take_heartbeats();
    m_heartbeats += taken;
    if (taken > 0) {
      kLog.debug("rust heartbeat +{} (total {})", taken, m_heartbeats);
    }
    if (m_wakeCallback) {
      m_wakeCallback();
    }
  }

  void RustPollSource::doAddPollFds(std::vector<pollfd>& fds) {
    if (running()) {
      fds.push_back({.fd = m_fd, .events = POLLIN, .revents = 0});
    }
  }

  void RustPollSource::drain() {
    // An eventfd read returns (and resets) the whole counter at once.
    std::uint64_t counter = 0;
    while (true) {
      const ssize_t n = ::read(m_fd, &counter, sizeof(counter));
      if (n == static_cast<ssize_t>(sizeof(counter))) {
        m_wakes += counter;
        return;
      }
      if (n < 0 && errno == EINTR) {
        continue;
      }
      // EAGAIN: already drained (the fd is non-blocking).
      return;
    }
  }

} // namespace noctalia::core_bridge

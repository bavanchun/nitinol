#pragma once

#include "core/poll_source.h"

#include <cstdint>
#include <functional>
#include <poll.h>
#include <string>
#include <utility>
#include <vector>

namespace noctalia::core_bridge {

  // Main-loop side of the Rust core (core/nitinol-core).
  //
  // start() runs core_start(), which spawns the Rust runtime and hands back a
  // duplicate of its eventfd; this source owns that duplicate, polls it and drains
  // it in dispatch(). stop() runs core_stop(), which joins every Rust thread, and
  // only then closes the duplicate. The destructor calls stop(), so an owner that
  // keeps this as a plain member can never outlive a running core; Application
  // also calls stop() explicitly at the start of its destructor.
  class RustPollSource final : public PollSource {
  public:
    RustPollSource() = default;
    ~RustPollSource() override;

    RustPollSource(const RustPollSource&) = delete;
    RustPollSource& operator=(const RustPollSource&) = delete;

    // Starts the Rust core. Returns false (and logs) on failure; the shell keeps
    // running without it. Calling it while running is a no-op returning true.
    bool start();
    // Stops the Rust core and joins its threads, then closes the fd. Idempotent.
    void stop();

    [[nodiscard]] bool running() const noexcept { return m_fd >= 0; }
    [[nodiscard]] int fd() const noexcept { return m_fd; }
    // Heartbeats received since start() (demo of a snapshot pulled from Rust).
    [[nodiscard]] std::uint64_t heartbeats() const noexcept { return m_heartbeats; }
    // Wakes drained from the eventfd since start().
    [[nodiscard]] std::uint64_t wakes() const noexcept { return m_wakes; }

    // Runs on the main loop after each wake has been drained, so a consumer of the core's data can pull it.
    void setWakeCallback(std::function<void()> callback) { m_wakeCallback = std::move(callback); }

    [[nodiscard]] static std::string version();

    void dispatch(const std::vector<pollfd>& fds, std::size_t startIdx) override;

  private:
    void doAddPollFds(std::vector<pollfd>& fds) override;
    // Reads the eventfd counter; poll() is level-triggered, so it must be emptied.
    void drain();

    int m_fd = -1;
    std::uint64_t m_heartbeats = 0;
    std::uint64_t m_wakes = 0;
    std::function<void()> m_wakeCallback;
  };

} // namespace noctalia::core_bridge

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace ii::bar {

  // A value pushed to whoever is listening. A listener holds a Subscription, so it stops hearing when its owner (a
  // widget in a scene) is destroyed, even when the feed outlives it or goes first.
  template <typename T> class Feed {
  public:
    using Listener = std::function<void(const T&)>;

  private:
    struct Registry {
      std::vector<std::pair<std::uint64_t, Listener>> entries;
      std::uint64_t next = 1;
    };

  public:
    class Subscription {
    public:
      Subscription() = default;
      ~Subscription() { reset(); }
      Subscription(const Subscription&) = delete;
      Subscription& operator=(const Subscription&) = delete;
      Subscription(Subscription&& other) noexcept
          : m_registry(std::move(other.m_registry)), m_id(std::exchange(other.m_id, 0)) {}
      Subscription& operator=(Subscription&& other) noexcept {
        if (this != &other) {
          reset();
          m_registry = std::move(other.m_registry);
          m_id = std::exchange(other.m_id, 0);
        }
        return *this;
      }

      void reset() {
        if (const auto registry = m_registry.lock(); registry != nullptr && m_id != 0) {
          std::erase_if(registry->entries, [id = m_id](const auto& entry) { return entry.first == id; });
        }
        m_registry.reset();
        m_id = 0;
      }
      [[nodiscard]] bool active() const noexcept { return m_id != 0 && !m_registry.expired(); }

    private:
      friend class Feed;
      Subscription(std::weak_ptr<Registry> registry, std::uint64_t id) : m_registry(std::move(registry)), m_id(id) {}
      std::weak_ptr<Registry> m_registry;
      std::uint64_t m_id = 0;
    };

    // The listener is not called now; read current() for the value to start from.
    [[nodiscard]] Subscription subscribe(Listener listener) {
      const std::uint64_t id = m_registry->next++;
      m_registry->entries.emplace_back(id, std::move(listener));
      return Subscription(m_registry, id);
    }

    // Stores `value` and tells every listener. A listener that unsubscribes (or is destroyed) while this runs is
    // not called afterwards.
    void publish(T value) {
      m_current = std::move(value);
      std::vector<std::uint64_t> ids;
      ids.reserve(m_registry->entries.size());
      for (const auto& entry : m_registry->entries) {
        ids.push_back(entry.first);
      }
      for (const std::uint64_t id : ids) {
        const auto it =
            std::ranges::find_if(m_registry->entries, [id](const auto& entry) { return entry.first == id; });
        if (it != m_registry->entries.end()) {
          const Listener listener = it->second;
          listener(m_current);
        }
      }
    }

    [[nodiscard]] const T& current() const noexcept { return m_current; }
    [[nodiscard]] std::size_t listeners() const noexcept { return m_registry->entries.size(); }

  private:
    std::shared_ptr<Registry> m_registry = std::make_shared<Registry>();
    T m_current{};
  };

} // namespace ii::bar

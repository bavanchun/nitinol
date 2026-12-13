#include "ii/legacy_state.h"

#include <algorithm>
#include <charconv>
#include <utility>

namespace ii {

  namespace {

    constexpr int kMaxUnread = 1'000'000;
    constexpr int kMaxGamma = 100;

    bool isIntegerKey(LegacyKey key) noexcept {
      return key == LegacyKey::NotifUnread || key == LegacyKey::HyprsunsetGamma;
    }

    // Plain decimal digits only: no sign, no space, no exponent, no trailing text.
    std::optional<int> parseDigits(std::string_view text, int max) noexcept {
      if (text.empty() || text.size() > 9) {
        return std::nullopt;
      }
      int value = 0;
      const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
      if (ec != std::errc{}
          || end != text.data() + text.size()
          || text.front() < '0'
          || text.front() > '9'
          || value > max) {
        return std::nullopt;
      }
      return value;
    }

  } // namespace

  std::string_view legacyKeyName(LegacyKey key) noexcept {
    const auto index = static_cast<std::size_t>(key);
    return index < kLegacyKeyCount ? kLegacyKeyNames[index] : std::string_view{};
  }

  std::optional<LegacyKey> parseLegacyKey(std::string_view name) noexcept {
    const auto it = std::ranges::find(kLegacyKeyNames, name);
    if (it == kLegacyKeyNames.end()) {
      return std::nullopt;
    }
    return static_cast<LegacyKey>(it - kLegacyKeyNames.begin());
  }

  std::optional<LegacyBarAction> parseLegacyBarAction(std::string_view name) noexcept {
    if (name == "toggle") {
      return LegacyBarAction::Toggle;
    }
    if (name == "open") {
      return LegacyBarAction::Open;
    }
    if (name == "close") {
      return LegacyBarAction::Close;
    }
    return std::nullopt;
  }

  LegacyState::LegacyState() {
    m_values[static_cast<std::size_t>(LegacyKey::SuperReleaseMightTrigger)] = 1;
    m_values[static_cast<std::size_t>(LegacyKey::HyprsunsetGamma)] = kMaxGamma;
  }

  LegacyStateResult LegacyState::set(std::string_view key, std::string_view value) {
    const auto parsedKey = parseLegacyKey(key);
    if (!parsedKey.has_value()) {
      return {.error = "unknown state key '" + std::string(key) + "'"};
    }

    int next = 0;
    if (isIntegerKey(*parsedKey)) {
      const auto digits = parseDigits(value, *parsedKey == LegacyKey::NotifUnread ? kMaxUnread : kMaxGamma);
      if (!digits.has_value()) {
        return {
            .error = "invalid value '" + std::string(value) + "' for " + std::string(key) + " (expected an integer)"
        };
      }
      next = *digits;
    } else if (value == "true") {
      next = 1;
    } else if (value == "false") {
      next = 0;
    } else {
      return {
          .error = "invalid value '" + std::string(value) + "' for " + std::string(key) + " (expected true or false)"
      };
    }

    int& slot = m_values[static_cast<std::size_t>(*parsedKey)];
    if (slot == next) {
      return {.ok = true};
    }
    slot = next;

    // Iterate a copy: a callback may subscribe or unsubscribe.
    const auto subscribers = m_subscriptions;
    for (const auto& subscription : subscribers) {
      if (std::ranges::contains(m_subscriptions, subscription.id, &Subscription::id)) {
        subscription.callback(*parsedKey);
      }
    }
    return {.ok = true, .changed = true};
  }

  bool LegacyState::flag(LegacyKey key) const noexcept { return m_values[static_cast<std::size_t>(key)] != 0; }

  int LegacyState::integer(LegacyKey key) const noexcept { return m_values[static_cast<std::size_t>(key)]; }

  LegacyState::SubscriptionId LegacyState::subscribe(ChangeCallback callback) {
    const SubscriptionId id = m_nextId++;
    m_subscriptions.push_back({id, std::move(callback)});
    return id;
  }

  void LegacyState::unsubscribe(SubscriptionId id) {
    std::erase_if(m_subscriptions, [id](const Subscription& s) { return s.id == id; });
  }

  void LegacyState::setBarActionHandler(BarActionHandler handler) { m_barActionHandler = std::move(handler); }

  bool LegacyState::requestBarAction(LegacyBarAction action) const {
    if (!m_barActionHandler) {
      return false;
    }
    m_barActionHandler(action);
    return true;
  }

} // namespace ii

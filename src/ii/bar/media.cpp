#include "ii/bar/media.h"

#include "dbus/mpris/mpris_service.h"
#include "ii/bar/option_reader.h"
#include "ii/kit/tokens.h"
#include "ii/kit/translation.h"
#include "ii/legacy_panel_proxy.h"
#include "render/core/renderer.h"
#include "util/string_utils.h"

#include <algorithm>
#include <cmath>
#include <glib.h>
#include <linux/input-event-codes.h>
#include <memory>
#include <utility>

namespace ii::bar {

  namespace {

    constexpr float kBarHeight = tokens::sizes::baseBarHeight;
    constexpr float kIconSize = static_cast<float>(tokens::font_px::normal);

    // `title.replace(/^ *<open>[^<close>]*<close>( *)?/, replacement)`: only a tag at the very start (after spaces)
    // is touched, and only when its closing bracket exists.
    std::string stripLeadingTag(
        std::string title, std::string_view open, std::string_view close, std::string_view replacement,
        bool takeTrailingSpaces
    ) {
      std::size_t start = 0;
      while (start < title.size() && title[start] == ' ') {
        ++start;
      }
      if (title.compare(start, open.size(), open) != 0) {
        return title;
      }
      const std::size_t closing = title.find(close, start + open.size());
      if (closing == std::string::npos) {
        return title;
      }
      std::size_t end = closing + close.size();
      if (takeTrailingSpaces) {
        while (end < title.size() && title[end] == ' ') {
          ++end;
        }
      }
      title.replace(0, end, replacement);
      return title;
    }

    bool visibleInTree(const Node& node) {
      for (const Node* current = &node; current; current = current->parent()) {
        if (!current->visible()) {
          return false;
        }
      }
      return true;
    }

    bool isPlaying(const MprisPlayerInfo& player) { return player.playbackStatus == "Playing"; }

  } // namespace

  MediaOptions MediaOptions::fromJson(const nlohmann::json& root) {
    MediaOptions options;
    options.verbose = option_reader::readBool(root, "/bar/verbose", options.verbose);
    options.updateIntervalMs =
        option_reader::readInt(root, "/resources/updateInterval", options.updateIntervalMs, 100, 3'600'000);
    return options;
  }

  std::string cleanMusicTitle(std::string_view title) {
    if (title.empty()) {
      return {};
    }
    std::string result(title);
    // Brackets
    result = stripLeadingTag(std::move(result), "(", ")", " ", true);
    result = stripLeadingTag(std::move(result), "[", "]", " ", true);
    result = stripLeadingTag(std::move(result), "{", "}", " ", true);
    // Japanese brackets
    result = stripLeadingTag(std::move(result), "\xE3\x80\x90", "\xE3\x80\x91", "", false); // 【】
    result = stripLeadingTag(std::move(result), "\xE3\x80\x8A", "\xE3\x80\x8B", "", false); // 《》
    result = stripLeadingTag(std::move(result), "\xE3\x80\x8C", "\xE3\x80\x8D", "", false); // 「」
    result = stripLeadingTag(std::move(result), "\xE3\x80\x8E", "\xE3\x80\x8F", "", false); // 『』
    if (!g_utf8_validate(result.data(), static_cast<gssize>(result.size()), nullptr)) {
      return StringUtils::trim(result);
    }
    const char* first = result.data();
    const char* end = first + result.size();
    auto space = [](gunichar ch) { return g_unichar_isspace(ch) || ch == 0xfeff; };
    while (first < end && space(g_utf8_get_char(first))) {
      first = g_utf8_next_char(first);
    }
    while (first < end) {
      const char* previous = g_utf8_find_prev_char(first, end);
      if (!previous || !space(g_utf8_get_char(previous))) {
        break;
      }
      end = previous;
    }
    return std::string(first, end);
  }

  std::string sanitizeMediaText(std::string_view text) {
    if (text.empty()) {
      return {};
    }
    constexpr std::size_t limit = 256;
    std::string result;
    const char* cursor = text.data();
    const char* end = cursor + text.size();
    std::size_t count = 0;
    while (cursor < end && count < limit) {
      if (*cursor == '\0') {
        result += ' ';
        ++cursor;
        ++count;
        continue;
      }
      const gunichar ch = g_utf8_get_char_validated(cursor, end - cursor);
      if (ch == static_cast<gunichar>(-1) || ch == static_cast<gunichar>(-2)) {
        result += "\xEF\xBF\xBD";
        ++cursor;
      } else {
        const char* next = g_utf8_next_char(cursor);
        if (g_unichar_iscntrl(ch) || (ch >= 0x202a && ch <= 0x202e) || (ch >= 0x2066 && ch <= 0x2069)) {
          result += ' ';
        } else {
          result.append(cursor, next);
        }
        cursor = next;
      }
      ++count;
    }
    if (cursor < end) {
      result += "\xE2\x80\xA6";
    }
    return result;
  }

  std::string mediaLabel(const MediaState& state) {
    std::string title = state.title.has_value() ? cleanMusicTitle(sanitizeMediaText(*state.title)) : std::string{};
    if (title.empty()) {
      title = kit::tr("No media");
    }
    if (!state.artist.empty()) {
      title += " \xE2\x80\xA2 "; // ' • '
      title += sanitizeMediaText(state.artist);
    }
    return title;
  }

  bool MediaPlayerTracker::update(
      const std::unordered_map<std::string, MprisPlayerInfo>& players, const std::vector<std::string>& order
  ) {
    std::map<std::string, std::string> current;
    for (const auto& [bus, info] : players) {
      current.emplace(bus, info.playbackStatus);
    }
    const std::string previousActive = m_active;
    std::erase_if(m_order, [&](const auto& bus) { return !current.contains(bus); });
    for (const auto& bus : order) {
      if (current.contains(bus) && std::ranges::find(m_order, bus) == m_order.end()) {
        m_order.push_back(bus);
      }
    }
    for (const auto& [bus, status] : current) {
      if (std::ranges::find(m_order, bus) == m_order.end()) {
        m_order.push_back(bus);
      }
    }

    // Players that went away: `Component.onDestruction`. The tracked one becomes null and the first player takes
    // its place (the QML loop that looks for a playing one tests a property that does not exist and never matches).
    bool trackedGone = false;
    for (const auto& [bus, status] : m_statuses) {
      if (!current.contains(bus) && bus == m_tracked) {
        trackedGone = true;
      }
    }
    if (trackedGone) {
      m_tracked.clear();
      if (!current.empty()) {
        m_tracked = m_order.front();
      }
    }

    for (const auto& bus : m_order) {
      const auto& status = current.at(bus);
      const auto known = m_statuses.find(bus);
      if (known == m_statuses.end()) {
        // `Component.onCompleted`
        if (m_tracked.empty() || status == "Playing") {
          m_tracked = bus;
        }
      } else if (known->second != status) {
        // `onPlaybackStateChanged`
        m_tracked = bus;
      }
    }
    m_statuses = std::move(current);

    // `activePlayer: trackedPlayer ?? Mpris.players.values[0] ?? null`
    if (!m_tracked.empty() && m_statuses.contains(m_tracked)) {
      m_active = m_tracked;
    } else {
      m_active = m_statuses.empty() ? std::string{} : m_order.front();
    }
    return m_active != previousActive;
  }

  MprisMedia::MprisMedia(MprisService& service, LegacyPanelProxy& panels)
      : MprisMedia(
            Service{
                [&service]() -> const auto& { return service.players(); },
                [&service]() -> const auto& { return service.playerOrder(); },
                [&service](const auto& bus) { return service.position(bus); },
                [&service](const auto& bus) { service.playPause(bus); },
                [&service](const auto& bus) { service.previous(bus); },
                [&service](const auto& bus) { service.next(bus); },
            },
            panels
        ) {}

  MprisMedia::MprisMedia(Service service, LegacyPanelProxy& panels) : m_service(std::move(service)), m_panels(panels) {}

  MediaState MprisMedia::state() {
    m_tracker.update(m_service.players(), m_service.order());
    MediaState state;
    const auto& players = m_service.players();
    const auto it = players.find(m_tracker.active());
    if (m_tracker.active().empty() || it == players.end()) {
      return state;
    }
    const MprisPlayerInfo& player = it->second;
    state.hasPlayer = true;
    state.title = player.title;
    state.artist = joinedArtists(player.artists);
    state.playing = isPlaying(player);
    if (player.lengthUs > 0) {
      const auto position = m_service.position(it->first).value_or(player.positionUs);
      state.progress = std::clamp(static_cast<double>(position) / static_cast<double>(player.lengthUs), 0.0, 1.0);
    }
    return state;
  }

  std::optional<std::string> MprisMedia::trackTitle() { return state().title; }

  MediaBackend MprisMedia::backend() {
    MediaBackend backend;
    backend.state = [this] { return state(); };
    backend.togglePlaying = [this] {
      m_tracker.update(m_service.players(), m_service.order());
      if (!m_tracker.active().empty()) {
        m_service.playPause(m_tracker.active());
      }
    };
    backend.previous = [this] {
      m_tracker.update(m_service.players(), m_service.order());
      if (!m_tracker.active().empty()) {
        m_service.previous(m_tracker.active());
      }
    };
    backend.next = [this] {
      m_tracker.update(m_service.players(), m_service.order());
      if (!m_tracker.active().empty()) {
        m_service.next(m_tracker.active());
      }
    };
    backend.toggleControls = [this] { m_panels.request(LegacyPanel::MediaControls, PanelIntent::Toggle); };
    return backend;
  }

  MediaWidget::MediaWidget(const kit::Appearance& appearance, MediaOptions options, MediaBackend backend)
      : m_options(options), m_backend(std::move(backend)) {
    setSize(kDiscSize + 2.0F * kSpacing, kBarHeight);
    setFlexGrow(1.0F);
    setAcceptedButtons(buttonMask({BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_BACK, BTN_EXTRA, BTN_FORWARD}));
    setOnPress([this](const PointerData& data) { onPress(data); });

    auto disc = std::make_unique<kit::CircularProgress>(appearance, kDiscSize);
    disc->setAnimationEnabled(false);
    m_iconName = "music_note";
    disc->setIcon(m_iconName, kIconSize, 1.0F);
    disc->setPosition(0.0F, (kBarHeight - kDiscSize) / 2.0F);
    m_disc = static_cast<kit::CircularProgress*>(addChild(std::move(disc)));

    auto label = std::make_unique<kit::StyledText>(appearance);
    label->setColor(appearance.colors().colOnLayer1);
    label->setMaxLines(1);
    label->setEllipsize(TextEllipsize::End);
    label->setVisible(m_options.verbose);
    m_label = static_cast<kit::StyledText*>(addChild(std::move(label)));
    refresh();
    armTimer();
  }

  void MediaWidget::onPress(const PointerData& data) {
    if (!data.pressed) {
      return;
    }
    std::function<void()> action;
    switch (data.button) {
    case BTN_MIDDLE:
      action = m_backend.togglePlaying;
      break;
    case BTN_SIDE:
    case BTN_BACK:
      action = m_backend.previous;
      break;
    case BTN_EXTRA:
    case BTN_FORWARD:
    case BTN_RIGHT:
      action = m_backend.next;
      break;
    case BTN_LEFT:
      action = m_backend.toggleControls;
      break;
    default:
      break;
    }
    if (action) {
      action();
    }
  }

  void MediaWidget::refresh() {
    if (!m_pollingEnabled || !shown() || !visibleInTree(*this)) {
      return;
    }
    MediaState next = m_backend.state ? m_backend.state() : MediaState{};
    if (m_loaded && next == m_state) {
      return;
    }
    m_loaded = true;
    m_state = std::move(next);
    apply();
    armTimer();
  }

  void MediaWidget::poll(std::chrono::steady_clock::time_point now) {
    if (!m_pollingEnabled || !visibleInTree(*this) || !shown() || !m_state.playing) {
      return;
    }
    if (m_lastRead.has_value() && now - *m_lastRead < std::chrono::milliseconds(m_options.updateIntervalMs)) {
      return;
    }
    m_lastRead = now;
    refresh();
  }

  void MediaWidget::setOptions(const MediaOptions& options) {
    if (options == m_options) {
      return;
    }
    m_options = options;
    apply();
    armTimer();
  }

  void MediaWidget::armTimer() {
    m_timer.stop();
    if (m_pollingEnabled && shown() && m_state.playing) {
      m_timer.startRepeating(std::chrono::milliseconds(m_options.updateIntervalMs), [this] {
        if (visibleInTree(*this)) {
          refresh();
        }
      });
    }
  }

  void MediaWidget::setPollingEnabled(bool enabled) {
    if (m_pollingEnabled == enabled) {
      return;
    }
    m_pollingEnabled = enabled;
    if (enabled) {
      refresh();
    }
    armTimer();
  }

  void MediaWidget::setShortenedForm(ShortenedForm form) {
    if (form == m_form) {
      return;
    }
    m_form = form;
    apply();
    if (shown()) {
      refresh();
    }
    armTimer();
  }

  void MediaWidget::apply() {
    setVisible(shown());
    if (!shown()) {
      return;
    }
    m_disc->setValue(static_cast<float>(m_state.progress));
    const char* icon = m_state.playing ? "pause" : "music_note";
    if (m_iconName != icon) {
      m_iconName = icon;
      m_disc->setIcon(m_iconName, kIconSize, 1.0F);
    }
    m_label->setVisible(m_options.verbose);
    if (m_options.verbose) {
      m_label->setText(mediaLabel(m_state));
    }
    markLayoutDirty();
  }

  LayoutSize MediaWidget::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    (void)renderer;
    return constraints.constrain(LayoutSize{.width = kDiscSize + 2.0F * kSpacing, .height = kBarHeight});
  }

  void MediaWidget::doLayout(Renderer& renderer) {
    m_disc->setPosition(0.0F, (height() - kDiscSize) / 2.0F);
    if (m_options.verbose) {
      // The text takes what is left of the row after the disc, the gap and the right margin, and is centred in it.
      const float slotX = kDiscSize + kSpacing;
      const float slotWidth = std::max(0.0F, width() - slotX - kSpacing);
      m_label->setMaxWidth(slotWidth);
      m_label->measure(renderer);
      m_label->setPosition(slotX + (slotWidth - m_label->width()) / 2.0F, (height() - m_label->height()) / 2.0F);
    }
    InputArea::doLayout(renderer);
  }

} // namespace ii::bar

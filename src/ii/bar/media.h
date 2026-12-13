#pragma once

#include "core/timer_manager.h"
#include "ii/bar/bar_layout.h"
#include "ii/kit/appearance.h"
#include "ii/kit/circular_progress.h"
#include "ii/kit/styled_text.h"
#include "render/scene/input_area.h"

#include <chrono>
#include <functional>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Renderer;
class MprisService;
struct MprisPlayerInfo;

namespace ii {
  class LegacyPanelProxy;
}

namespace ii::bar {

  // The keys of config.json that shape Media.qml.
  struct MediaOptions {
    // bar.verbose: the title and artist beside the disc.
    bool verbose = true;
    // resources.updateInterval (milliseconds): how often the progress of a playing track is read.
    int updateIntervalMs = 3000;

    [[nodiscard]] static MediaOptions fromJson(const nlohmann::json& root);
    bool operator==(const MediaOptions&) const = default;
  };

  // The tracked player as the widget shows it.
  struct MediaState {
    bool hasPlayer = false;
    // The player's `trackTitle` as it gave it; nullopt when there is no player.
    std::optional<std::string> title;
    // `trackArtist`: the artists joined with ", ".
    std::string artist;
    bool playing = false;
    // position / length, 0..1; 0 when the length is unknown.
    double progress = 0.0;

    bool operator==(const MediaState&) const = default;
  };

  // StringUtils.cleanMusicTitle: strips a leading bracketed tag ((..), [..], {..}, and the CJK 【】《》「」『』) and
  // trims.
  [[nodiscard]] std::string cleanMusicTitle(std::string_view title);

  [[nodiscard]] std::string sanitizeMediaText(std::string_view text);

  // The text of Media.qml: the cleaned title (or the translated "No media") and ` • artist` when there is one.
  [[nodiscard]] std::string mediaLabel(const MediaState& state);

  // MprisController.qml's choice of the player to show: the last one whose playback state changed, else the first.
  // update() compares successive snapshots in the service's order of appearance.
  class MediaPlayerTracker {
  public:
    // Returns true when the player to show changed.
    bool
    update(const std::unordered_map<std::string, MprisPlayerInfo>& players, const std::vector<std::string>& order = {});
    // The bus name of the player to show; empty when there is none.
    [[nodiscard]] const std::string& active() const noexcept { return m_active; }

  private:
    std::map<std::string, std::string> m_statuses; // bus name -> playbackStatus
    std::vector<std::string> m_order;
    std::string m_tracked; // trackedPlayer; empty when null
    std::string m_active;
  };

  // What the widget needs from the media side: the state to show and the four actions.
  struct MediaBackend {
    std::function<MediaState()> state;
    // The middle button.
    std::function<void()> togglePlaying;
    // The back button.
    std::function<void()> previous;
    // The forward and right buttons.
    std::function<void()> next;
    // The left button: opens the media controls panel if it is closed and closes it if it is open.
    std::function<void()> toggleControls;
  };

  // The Noctalia MPRIS service and the legacy panel proxy behind a MediaBackend. The tracker runs on each read, so the
  // owner should call state() on service changes even while the widget is hidden, to track player changes.
  // Must outlive the widget that uses its backend().
  class MprisMedia {
  public:
    struct Service {
      std::function<const std::unordered_map<std::string, MprisPlayerInfo>&()> players;
      std::function<const std::vector<std::string>&()> order;
      std::function<std::optional<std::int64_t>(const std::string&)> position;
      std::function<void(const std::string&)> playPause, previous, next;
    };
    MprisMedia(MprisService& service, LegacyPanelProxy& panels);
    MprisMedia(Service service, LegacyPanelProxy& panels);
    MprisMedia(const MprisMedia&) = delete;
    MprisMedia& operator=(const MprisMedia&) = delete;
    MprisMedia(MprisMedia&&) = delete;
    MprisMedia& operator=(MprisMedia&&) = delete;

    [[nodiscard]] MediaState state();
    // The title of the tracked player, for ResourcesData::mediaTitle; nullopt without a player.
    [[nodiscard]] std::optional<std::string> trackTitle();
    [[nodiscard]] MediaBackend backend();

  private:
    Service m_service;
    LegacyPanelProxy& m_panels;
    MediaPlayerTracker m_tracker;
  };

  // Media.qml: the disc with the play or pause glyph and the track's progress, then the title and artist, ellipsised,
  // centred in the space that is left.
  //
  // Buttons: left toggles the media controls panel, middle toggles playback, back goes to the previous track, forward
  // and right to the next. The press reaches no one behind the widget.
  //
  // The widget reports the width of the disc and its margins and grows (flexGrow 1) to fill its group, as
  // `Layout.fillWidth` does, so the title takes what the group has left. It is invisible, and out of the layout, in
  // the hella-shortened form of the bar.
  //
  // refresh() reads the backend when players change. A timer reads progress at the configured interval while playing.
  // The owner disables polling while the bar is hidden.
  //
  // Placement: BarSlots::leftCenter, after the resources widget (Layout.fillWidth).
  class MediaWidget : public InputArea {
  public:
    static constexpr float kDiscSize = 20.0F;
    static constexpr float kSpacing = 4.0F;

    MediaWidget(const kit::Appearance& appearance, MediaOptions options, MediaBackend backend);
    MediaWidget(kit::Appearance&&, MediaOptions, MediaBackend) = delete;
    MediaWidget(const kit::Appearance&&, MediaOptions, MediaBackend) = delete;

    void refresh();
    void poll(std::chrono::steady_clock::time_point now);
    void setOptions(const MediaOptions& options);
    // The bar owner disables polling when its surface is hidden.
    void setPollingEnabled(bool enabled);
    [[nodiscard]] bool pollingEnabled() const noexcept { return m_pollingEnabled; }
    void setShortenedForm(ShortenedForm form);

    [[nodiscard]] const MediaState& state() const noexcept { return m_state; }
    [[nodiscard]] bool shown() const noexcept { return m_form != ShortenedForm::HellaShortened; }
    [[nodiscard]] const std::string& labelText() const noexcept { return m_label->text(); }
    [[nodiscard]] const std::string& iconName() const noexcept { return m_iconName; }
    [[nodiscard]] kit::CircularProgress& disc() noexcept { return *m_disc; }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    void apply();
    void armTimer();
    void onPress(const PointerData& data);

    MediaOptions m_options;
    MediaBackend m_backend;
    MediaState m_state;
    ShortenedForm m_form = ShortenedForm::None;
    bool m_loaded = false;
    std::string m_iconName;
    std::optional<std::chrono::steady_clock::time_point> m_lastRead;
    bool m_pollingEnabled = true;
    Timer m_timer;
    kit::CircularProgress* m_disc = nullptr;
    kit::StyledText* m_label = nullptr;
  };

} // namespace ii::bar

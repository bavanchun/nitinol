// MediaWidget: title cleaning, the label, the player the tracker follows, the buttons, polling and the layout.

#include "dbus/mpris/mpris_service.h"
#include "ii/bar/media.h"
#include "ii/kit/appearance.h"
#include "ii/legacy_panel_proxy.h"
#include "render/core/renderer.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <chrono>
#include <linux/input-event-codes.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>

namespace {

  using ii::bar::MediaBackend;
  using ii::bar::MediaOptions;
  using ii::bar::MediaPlayerTracker;
  using ii::bar::MediaState;
  using ii::bar::MediaWidget;
  using ii::bar::ShortenedForm;
  using ii::kit::Appearance;
  using namespace std::chrono_literals;

  void cleanTitleCase() {
    using ii::bar::cleanMusicTitle;
    TEST_CHECK(cleanMusicTitle("").empty());
    TEST_CHECK(cleanMusicTitle("Plain Title") == "Plain Title");
    TEST_CHECK(cleanMusicTitle("  padded  ") == "padded");
    TEST_CHECK(cleanMusicTitle("\xe3\x80\x80padded\xc2\xa0") == "padded");
    // Only a tag at the start goes.
    TEST_CHECK(cleanMusicTitle("(Remastered) Song") == "Song");
    TEST_CHECK(cleanMusicTitle("[Official] Song") == "Song");
    TEST_CHECK(cleanMusicTitle("{live} Song") == "Song");
    TEST_CHECK(cleanMusicTitle("Song (Remastered)") == "Song (Remastered)");
    TEST_CHECK(cleanMusicTitle("Song [Live]") == "Song [Live]");
    // Brackets are tried in order, so one of each can go.
    TEST_CHECK(cleanMusicTitle("(a) [b] {c} Song") == "Song");
    // An unclosed bracket stays.
    TEST_CHECK(cleanMusicTitle("(never closed Song") == "(never closed Song");
    // The first closing bracket ends the tag.
    TEST_CHECK(cleanMusicTitle("(a) b) Song") == "b) Song");
    // CJK brackets, and no space is taken after them (the trim does that).
    TEST_CHECK(cleanMusicTitle("\xE3\x80\x90MV\xE3\x80\x91 Song") == "Song");
    TEST_CHECK(cleanMusicTitle("\xE3\x80\x8CTV size\xE3\x80\x8D Song") == "Song");
    // Tried in the order 【】 《》 「」 『』, so a later kind can follow an earlier one but not the other way round.
    TEST_CHECK(
        cleanMusicTitle(
            "\xE3\x80\x8A"
            "x"
            "\xE3\x80\x8B\xE3\x80\x8E"
            "TV"
            "\xE3\x80\x8F"
            "Song"
        )
        == "Song"
    );
    TEST_CHECK(
        cleanMusicTitle(
            "\xE3\x80\x8E"
            "TV"
            "\xE3\x80\x8F\xE3\x80\x8A"
            "x"
            "\xE3\x80\x8B"
            "Song"
        )
        == "\xE3\x80\x8A"
           "x"
           "\xE3\x80\x8B"
           "Song"
    );
    TEST_CHECK(cleanMusicTitle("(all of it)").empty());
  }

  void labelCase() {
    using ii::bar::mediaLabel;
    using ii::bar::sanitizeMediaText;
    TEST_CHECK(sanitizeMediaText("a\nb") == "a b");
    TEST_CHECK(sanitizeMediaText(std::string("a\0b", 3)) == "a b");
    TEST_CHECK(sanitizeMediaText(std::string("a\xff", 2)) == "a\xef\xbf\xbd");
    TEST_CHECK(sanitizeMediaText("<b>x</b>") == "<b>x</b>");
    TEST_CHECK(sanitizeMediaText(std::string(1'000'000, 'x')).size() == 259);
    MediaState state;
    TEST_CHECK(mediaLabel(state) == "No media");
    state.hasPlayer = true;
    state.title = "(x) Song";
    TEST_CHECK(mediaLabel(state) == "Song");
    state.artist = "Artist";
    TEST_CHECK(mediaLabel(state) == "Song \xE2\x80\xA2 Artist");
    // A title that cleans to nothing reads as no media, with the artist after it.
    state.title = "(x)";
    TEST_CHECK(mediaLabel(state) == "No media \xE2\x80\xA2 Artist");
    state.title.reset();
    state.artist.clear();
    TEST_CHECK(mediaLabel(state) == "No media");
  }

  MprisPlayerInfo player(const char* status) {
    MprisPlayerInfo info;
    info.playbackStatus = status;
    return info;
  }

  using Players = std::unordered_map<std::string, MprisPlayerInfo>;

  void trackerCase() {
    MediaPlayerTracker tracker;
    TEST_CHECK(tracker.active().empty());
    Players players;
    TEST_CHECK(!tracker.update(players));

    // The first player shows, playing or not.
    players["org.mpris.MediaPlayer2.b"] = player("Paused");
    TEST_CHECK(tracker.update(players));
    TEST_CHECK(tracker.active() == "org.mpris.MediaPlayer2.b");

    // A second player that is not playing does not take over; one that is playing does.
    players["org.mpris.MediaPlayer2.c"] = player("Paused");
    tracker.update(players);
    TEST_CHECK(tracker.active() == "org.mpris.MediaPlayer2.b");
    players["org.mpris.MediaPlayer2.d"] = player("Playing");
    TEST_CHECK(tracker.update(players));
    TEST_CHECK(tracker.active() == "org.mpris.MediaPlayer2.d");

    // Whichever changes its playback state is followed, also to paused.
    players["org.mpris.MediaPlayer2.c"].playbackStatus = "Playing";
    tracker.update(players);
    TEST_CHECK(tracker.active() == "org.mpris.MediaPlayer2.c");
    players["org.mpris.MediaPlayer2.b"].playbackStatus = "Stopped";
    tracker.update(players);
    TEST_CHECK(tracker.active() == "org.mpris.MediaPlayer2.b");

    // Changes that are not playback state change nothing.
    players["org.mpris.MediaPlayer2.b"].title = "new";
    TEST_CHECK(!tracker.update(players));

    // The tracked player goes away: the first of what is left shows. Another going away changes nothing.
    players.erase("org.mpris.MediaPlayer2.d");
    TEST_CHECK(!tracker.update(players));
    TEST_CHECK(tracker.active() == "org.mpris.MediaPlayer2.b");
    players.erase("org.mpris.MediaPlayer2.b");
    TEST_CHECK(tracker.update(players));
    TEST_CHECK(tracker.active() == "org.mpris.MediaPlayer2.c");
    players.clear();
    TEST_CHECK(tracker.update(players));
    TEST_CHECK(tracker.active().empty());
    players["z"] = player("Playing");
    players["a"] = player("Playing");
    tracker.update(players, {"z", "a"});
    TEST_CHECK(tracker.active() == "a");
    players.erase("a");
    tracker.update(players, {"z"});
    TEST_CHECK(tracker.active() == "z");
  }

  void adapterCase() {
    Players players;
    std::vector<std::string> order;
    std::string called;
    std::int64_t position = 25;
    ii::LegacyState legacy;
    std::vector<std::vector<std::string>> commands;
    ii::LegacyPanelProxy panels(legacy, [&](const auto& argv) {
      commands.push_back(argv);
      return true;
    });
    ii::bar::MprisMedia adapter(
        ii::bar::MprisMedia::Service{
            [&]() -> const auto& { return players; }, [&]() -> const auto& { return order; },
            [&](const auto&) -> std::optional<std::int64_t> { return position; },
            [&](const auto& bus) { called = "play:" + bus; }, [&](const auto& bus) { called = "previous:" + bus; },
            [&](const auto& bus) { called = "next:" + bus; }
        },
        panels
    );
    TEST_CHECK(!adapter.state().hasPlayer);
    players["z"] = player("Playing");
    players["z"].lengthUs = 100;
    players["z"].title = "title";
    order.push_back("z");
    TEST_CHECK(adapter.state().progress == 0.25);
    position = 200;
    TEST_CHECK(adapter.state().progress == 1.0);
    players["z"].lengthUs = 0;
    TEST_CHECK(adapter.state().progress == 0.0);
    auto backend = adapter.backend();
    backend.togglePlaying();
    TEST_CHECK(called == "play:z");
    backend.previous();
    TEST_CHECK(called == "previous:z");
    backend.next();
    TEST_CHECK(called == "next:z");
    backend.toggleControls();
    TEST_CHECK(commands.back().back() == "open");
    TEST_CHECK(legacy.set("mediaControlsOpen", "true").ok);
    backend.toggleControls();
    TEST_CHECK(commands.back().back() == "close");
    players["a"] = player("Playing");
    order.push_back("a");
    TEST_CHECK(adapter.state().title == "");
    players.erase("a");
    order.pop_back();
    TEST_CHECK(adapter.state().title == "title");
    players.clear();
    order.clear();
    TEST_CHECK(!adapter.state().hasPlayer);
  }

  struct Backend {
    MediaState state;
    int reads = 0;
    int toggles = 0;
    int previous = 0;
    int next = 0;
    int controls = 0;

    MediaBackend make() {
      MediaBackend backend;
      backend.state = [this] {
        ++reads;
        return state;
      };
      backend.togglePlaying = [this] { ++toggles; };
      backend.previous = [this] { ++previous; };
      backend.next = [this] { ++next; };
      backend.toggleControls = [this] { ++controls; };
      return backend;
    }
  };

  void press(MediaWidget& widget, std::uint32_t button) {
    widget.dispatchPress(2.0F, 2.0F, button, true);
    widget.dispatchPress(2.0F, 2.0F, button, false);
  }

  void widgetCase() {
    const Appearance appearance;
    Backend backend;
    MediaWidget widget(appearance, MediaOptions{}, backend.make());
    TEST_CHECK(widget.labelText() == "No media");
    TEST_CHECK(widget.iconName() == "music_note");
    TEST_NEAR(widget.flexGrow(), 1.0F, 0.0F);
    TEST_NEAR(widget.width(), 28.0F, 0.0F);

    backend.state = MediaState{.hasPlayer = true, .title = "Song", .artist = "Band", .playing = true, .progress = 0.25};
    widget.refresh();
    TEST_CHECK(widget.labelText() == "Song \xE2\x80\xA2 Band");
    TEST_CHECK(widget.iconName() == "pause");
    TEST_NEAR(widget.disc().value(), 0.25F, 0.0F);
    backend.state.playing = false;
    widget.refresh();
    TEST_CHECK(widget.iconName() == "music_note");

    // The buttons: each press runs one action, the release none.
    press(widget, BTN_LEFT);
    TEST_CHECK(backend.controls == 1 && backend.toggles + backend.previous + backend.next == 0);
    press(widget, BTN_MIDDLE);
    TEST_CHECK(backend.toggles == 1);
    press(widget, BTN_SIDE);
    TEST_CHECK(backend.previous == 1);
    press(widget, BTN_BACK);
    TEST_CHECK(backend.previous == 2);
    press(widget, BTN_EXTRA);
    press(widget, BTN_FORWARD);
    press(widget, BTN_RIGHT);
    TEST_CHECK(backend.next == 3);
    TEST_CHECK(backend.controls == 1 && backend.toggles == 1);
    for (const auto button : {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA}) {
      TEST_CHECK(widget.acceptsButton(button));
    }

    // Hidden in the hella-shortened form; the verbose switch only hides the text.
    widget.setShortenedForm(ShortenedForm::HellaShortened);
    TEST_CHECK(!widget.visible() && !widget.shown());
    widget.setShortenedForm(ShortenedForm::Shortened);
    TEST_CHECK(widget.visible());
    widget.setOptions(MediaOptions{.verbose = false});
    TEST_CHECK(widget.visible());
  }

  void pollCase() {
    const Appearance appearance;
    Backend backend;
    MediaWidget widget(appearance, MediaOptions{}, backend.make());
    const auto t0 = std::chrono::steady_clock::now();

    // Nothing is read while nothing plays.
    backend.reads = 0;
    widget.poll(t0);
    widget.poll(t0 + 10s);
    TEST_CHECK(backend.reads == 0);

    // While it plays, once per update interval; the progress moves with it.
    backend.state = MediaState{.hasPlayer = true, .title = "Song", .playing = true, .progress = 0.1};
    widget.refresh();
    backend.reads = 0;
    widget.poll(t0);
    TEST_CHECK(backend.reads == 1);
    backend.state.progress = 0.2;
    widget.poll(t0 + 1s);
    TEST_CHECK(backend.reads == 1);
    TEST_NEAR(widget.disc().value(), 0.1F, 0.0F);
    widget.poll(t0 + 3s);
    TEST_CHECK(backend.reads == 2);
    TEST_NEAR(widget.disc().value(), 0.2F, 0.0F);

    // Not while hidden.
    widget.setShortenedForm(ShortenedForm::HellaShortened);
    widget.poll(t0 + 10s);
    TEST_CHECK(backend.reads == 2);

    // A read that changes nothing leaves the layout alone.
    widget.setShortenedForm(ShortenedForm::None);
    widget.clearDirty();
    widget.refresh();
    TEST_CHECK(!widget.layoutDirty());
  }

  void optionsCase() {
    TEST_CHECK(MediaOptions{}.verbose && MediaOptions{}.updateIntervalMs == 3000);
    const auto parsed = MediaOptions::fromJson(
        nlohmann::json::parse(R"({"bar": {"verbose": false}, "resources": {"updateInterval": 500}})")
    );
    TEST_CHECK(!parsed.verbose && parsed.updateIntervalMs == 500);
    TEST_CHECK(MediaOptions::fromJson(nlohmann::json::object()) == MediaOptions{});
  }

  void layoutCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    Backend backend;
    backend.state = MediaState{
        .hasPlayer = true,
        .title = "A very long title that cannot possibly fit into this narrow widget",
        .artist = "Someone",
        .playing = true
    };
    MediaWidget widget(appearance, MediaOptions{}, backend.make());
    const LayoutSize size = widget.measure(renderer, LayoutConstraints::unconstrained());
    TEST_NEAR(size.width, 28.0F, 0.0F);
    TEST_NEAR(size.height, 40.0F, 0.0F);

    // Given a width, the text takes what is left after the disc, the gap and the right margin and is clipped to it.
    widget.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 200.0F, .height = 40.0F});
    TEST_NEAR(widget.disc().x(), 0.0F, 0.0F);
    TEST_NEAR(widget.disc().y(), 10.0F, 0.0F);
    bool found = false;
    for (const auto& child : widget.children()) {
      if (child.get() == static_cast<Node*>(&widget.disc())) {
        continue;
      }
      found = true;
      TEST_CHECK(child->x() >= 24.0F - 0.01F);
      TEST_CHECK(child->x() + child->width() <= 200.0F - 4.0F + 0.5F);
      TEST_NEAR(child->y() + child->height() / 2.0F, 20.0F, 1.0F);
    }
    TEST_CHECK(found);

    // A short title is centred in the space.
    backend.state.title = "Hi";
    backend.state.artist.clear();
    widget.refresh();
    widget.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 200.0F, .height = 40.0F});
    for (const auto& child : widget.children()) {
      if (child.get() != static_cast<Node*>(&widget.disc())) {
        TEST_NEAR(child->x() + child->width() / 2.0F, 24.0F + (200.0F - 28.0F) / 2.0F, 1.0F);
      }
    }
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    Backend backend;
    for (const float scale : {1.0F, 2.0F}) {
      for (const bool verbose : {true, false}) {
        backend.state = MediaState{.hasPlayer = true, .title = "Song", .playing = true, .progress = 1.0};
        Node root;
        root.setSize(120.0F, 40.0F);
        auto* widget = static_cast<MediaWidget*>(
            root.addChild(std::make_unique<MediaWidget>(appearance, MediaOptions{.verbose = verbose}, backend.make()))
        );
        auto renderer = ii_test::makeRenderer(harness);
        widget->measure(renderer, LayoutConstraints::unconstrained());
        widget->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 120.0F, .height = 40.0F});
        const gl_test::Image image = harness.render(root, 120.0F, 40.0F, scale);
        const auto px = [&](float x, float y) {
          return image.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
        };
        // The full disc on the left: the pie covers its right half, solid.
        TEST_NEAR(px(18.5F, 20.0F).a, 1.0F, 0.15F);
        TEST_NEAR(px(2.0F, 20.0F).a, 1.0F, 0.15F);
        // Outside the disc, above and below, nothing.
        TEST_NEAR(px(10.0F, 4.0F).a, 0.0F, 0.0F);
        // The title is drawn only in the verbose form.
        float inkRight = 0.0F;
        for (std::uint32_t y = 0; y < image.height; ++y) {
          for (auto x = static_cast<std::uint32_t>(24.0F * scale); x < image.width; ++x) {
            inkRight += image.at(x, y).a;
          }
        }
        TEST_CHECK(verbose ? inkRight > 5.0F * scale : inkRight == 0.0F);
      }
    }
  }

} // namespace

int main() {
  cleanTitleCase();
  labelCase();
  trackerCase();
  adapterCase();
  optionsCase();
  widgetCase();
  pollCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  layoutCase(harness);
  pixelCase(harness);
  return 0;
}

// LeftSidebarButton: the options and when the button shows, SystemInfo's distribution icon, the icon lookup in
// end-4's assets/icons (argv[1]), the press and toggle state, and the colourised icon drawn for real.

#include "ii/bar/left_sidebar_button.h"
#include "ii/kit/appearance.h"
#include "render/core/async_texture_cache.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <linux/input-event-codes.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <poll.h>
#include <string>
#include <vector>

namespace {

  namespace fs = std::filesystem;
  using ii::bar::LeftSidebarButton;
  using ii::bar::LeftSidebarButtonOptions;
  using ii::kit::Appearance;

  void optionsCase() {
    const LeftSidebarButtonOptions defaults = LeftSidebarButtonOptions::fromJson(nlohmann::json::object());
    TEST_CHECK(defaults == LeftSidebarButtonOptions{});
    TEST_CHECK(defaults.shown());
    TEST_CHECK(defaults.topLeftIcon == "spark");

    const auto parse = [](const char* text) { return LeftSidebarButtonOptions::fromJson(nlohmann::json::parse(text)); };
    // Hidden only when the AI chat, the translator and the boorus are all off.
    TEST_CHECK(!parse(R"({"policies": {"ai": 0, "weeb": 0}})").shown());
    TEST_CHECK(parse(R"({"policies": {"ai": 2, "weeb": 0}})").shown());
    TEST_CHECK(parse(R"({"policies": {"ai": 0, "weeb": 1}})").shown());
    TEST_CHECK(parse(R"({"policies": {"ai": 0, "weeb": 0}, "sidebar": {"translator": {"enable": true}}})").shown());
    // A policy that is not a number counts as on (`!== 0`), like a missing one.
    TEST_CHECK(parse(R"({"policies": {"ai": "0", "weeb": 0}})").shown());
    TEST_CHECK(parse(R"({"bar": {"topLeftIcon": "distro"}})").topLeftIcon == "distro");
    TEST_CHECK(parse(R"({"bar": {"topLeftIcon": 3}})").topLeftIcon == "spark");
  }

  void distroCase() {
    using ii::bar::distroIconFromOsRelease;
    TEST_CHECK(distroIconFromOsRelease("NAME=\"Arch Linux\"\nID=arch\n") == "arch-symbolic");
    TEST_CHECK(distroIconFromOsRelease("ID=artix\n") == "arch-symbolic");
    TEST_CHECK(distroIconFromOsRelease("ID=\"ubuntu\"\nID_LIKE=debian\n") == "ubuntu-symbolic");
    TEST_CHECK(distroIconFromOsRelease("ID_LIKE=ubuntu\nID=linuxmint") == "ubuntu-symbolic");
    TEST_CHECK(distroIconFromOsRelease("ID='kali'\n") == "debian-symbolic");
    TEST_CHECK(distroIconFromOsRelease("ID=nixos\n") == "nixos-symbolic");
    TEST_CHECK(distroIconFromOsRelease("ID=funtoo\n") == "gentoo-symbolic");
    TEST_CHECK(distroIconFromOsRelease("ID=opensuse-tumbleweed\n") == "linux-symbolic");
    TEST_CHECK(distroIconFromOsRelease("ID_LIKE=arch\n") == "linux-symbolic");
    TEST_CHECK(distroIconFromOsRelease("") == "linux-symbolic");
    // Nyarch is told apart by its name anywhere in the file.
    TEST_CHECK(distroIconFromOsRelease("NAME=\"NyArch Linux\"\nID=arch\n") == "nyarch-symbolic");

    LeftSidebarButtonOptions options;
    TEST_CHECK(ii::bar::leftSidebarIconName(options, "arch-symbolic") == "spark-symbolic");
    options.topLeftIcon = "distro";
    TEST_CHECK(ii::bar::leftSidebarIconName(options, "arch-symbolic") == "arch-symbolic");
  }

  void lookupCase(const fs::path& icons) {
    using ii::bar::findBarIcon;
    TEST_CHECK(findBarIcon("spark-symbolic", {icons}) == icons / "spark-symbolic.svg");
    TEST_CHECK(findBarIcon("linux-symbolic", {"/nonexistent", icons}) == icons / "linux-symbolic.svg");
    TEST_CHECK(findBarIcon("missing-symbolic", {icons}).empty());
    // Names come from config.json and must stay inside the directories.
    TEST_CHECK(findBarIcon("../icons/spark-symbolic", {icons}).empty());
    TEST_CHECK(findBarIcon("..", {icons}).empty());
    TEST_CHECK(findBarIcon("", {icons}).empty());

    // CustomIcon passes the name as it is, so a file without the extension is found too.
    std::string pattern = (fs::temp_directory_path() / "nitinol-bar-icons-XXXXXX").string();
    TEST_CHECK(::mkdtemp(pattern.data()) != nullptr);
    const fs::path dir = pattern;
    std::ofstream(dir / "plain") << "x";
    TEST_CHECK(findBarIcon("plain", {dir}) == dir / "plain");
    fs::remove_all(dir);

    // NITINOL_II_ICONS_DIR comes first.
    ::setenv("NITINOL_II_ICONS_DIR", icons.c_str(), 1);
    const auto directories = ii::bar::defaultBarIconDirectories();
    TEST_CHECK(!directories.empty() && directories.front() == icons);
    ::unsetenv("NITINOL_II_ICONS_DIR");
  }

  void widgetCase() {
    const Appearance appearance;
    LeftSidebarButton button(appearance, LeftSidebarButtonOptions{}, "");
    TEST_CHECK(button.width() == 29.5F && button.height() == 29.5F);
    TEST_CHECK(button.visible() && button.shown());

    // The press itself toggles the sidebar (onPressed); the release and other buttons do not.
    int toggles = 0;
    button.setOnToggle([&] { ++toggles; });
    button.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    TEST_CHECK(toggles == 1);
    button.dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
    button.dispatchPress(5.0F, 5.0F, BTN_RIGHT, true);
    button.dispatchPress(5.0F, 5.0F, BTN_RIGHT, false);
    TEST_CHECK(toggles == 1);

    // Toggled while the sidebar is open, with the secondary container colours.
    button.setOpen(true);
    TEST_CHECK(button.toggled());
    button.setOpen(false);
    TEST_CHECK(!button.toggled());

    LeftSidebarButtonOptions off;
    off.aiEnabled = false;
    off.animeEnabled = false;
    button.setOptions(off, "");
    TEST_CHECK(!button.visible() && !button.shown());
  }

  void pixelCase(gl_test::Harness& harness, const fs::path& icons) {
    const Appearance appearance;
    // The icon decodes on the texture cache's workers, as in the shell; pump the cache until it is there.
    AsyncTextureCache cache;
    cache.initialize(&harness.shared);
    cache.setMakeCurrentCallback([&] { harness.context.backend().makeCurrentNoSurface(); });
    harness.context.setAsyncTextureCache(&cache);
    // Declared after the cache: the image gives its texture back to it.
    Node root;
    root.setSize(29.5F, 29.5F);
    auto* button = static_cast<LeftSidebarButton*>(root.addChild(
        std::make_unique<LeftSidebarButton>(
            appearance, LeftSidebarButtonOptions{}, (icons / "spark-symbolic.svg").string()
        )
    ));
    auto renderer = ii_test::makeRenderer(harness);
    gl_test::Image image;
    for (int attempt = 0; attempt < 100; ++attempt) {
      button->layout(renderer);
      image = harness.render(root, 29.5F, 29.5F, 1.0F);
      if (ii_test::alphaSum(image) > 10.0F) {
        break;
      }
      std::vector<pollfd> fds;
      const std::size_t start = cache.addPollFds(fds);
      ::poll(fds.data(), fds.size(), 50);
      cache.dispatch(fds, start);
    }
    // The spark sits in the middle, in the layer 0 text colour; the 5 px padding stays empty.
    const Color text = appearance.colors().colOnLayer0;
    const gl_test::Pixel centre = image.at(14, 14);
    TEST_CHECK(centre.a > 0.5F);
    TEST_NEAR(centre.r, text.r * centre.a, 0.08F);
    TEST_NEAR(centre.g, text.g * centre.a, 0.08F);
    TEST_NEAR(centre.b, text.b * centre.a, 0.08F);
    TEST_NEAR(image.at(1, 1).a, 0.0F, 0.0F);
    TEST_NEAR(image.at(27, 27).a, 0.0F, 0.0F);
  }

} // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    return 2;
  }
  const fs::path icons = argv[1];
  optionsCase();
  distroCase();
  lookupCase(icons);
  widgetCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness, icons);
  return 0;
}

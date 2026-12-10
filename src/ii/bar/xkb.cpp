#include "ii/bar/xkb.h"

#include "compositors/compositor_platform.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"
#include "util/string_utils.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <utility>

namespace ii::bar {

  namespace {

    constexpr std::size_t kMaxCodeLength = 4;

    // Splits off the first run of non-blank characters.
    std::string_view takeToken(std::string_view& rest) {
      rest = StringUtils::trimLeftView(rest);
      std::size_t end = 0;
      while (end < rest.size() && std::isspace(static_cast<unsigned char>(rest[end])) == 0) {
        ++end;
      }
      const std::string_view token = rest.substr(0, end);
      rest.remove_prefix(end);
      return token;
    }

    void indexBaseLst(std::string_view text, std::unordered_map<std::string, std::string>& codes) {
      std::size_t lineStart = 0;
      while (lineStart <= text.size()) {
        std::size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string_view::npos) {
          lineEnd = text.size();
        }
        std::string_view line = text.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;
        if (!line.empty() && line.back() == '\r') {
          line.remove_suffix(1);
        }
        const std::string_view trimmed = StringUtils::trimLeftView(line);
        if (trimmed.empty() || trimmed.starts_with('!')) {
          continue;
        }

        // "  us   English (US)": key and description.
        std::string_view rest = trimmed;
        const std::string_view first = takeToken(rest);
        const std::string_view afterFirst = StringUtils::trimLeftView(rest);
        if (!first.empty() && !afterFirst.empty()) {
          codes.try_emplace(std::string(afterFirst), std::string(first));
        }

        // "  dvorak   us: English (US, Dvorak)": variant, layout and description; the code is layout + variant.
        std::string_view variantRest = afterFirst;
        const std::string_view second = takeToken(variantRest);
        const std::string_view description = StringUtils::trimLeftView(variantRest);
        if (!first.empty() && !second.empty() && !description.empty()) {
          codes.try_emplace(std::string(description), std::string(second) + std::string(first));
        }
      }
    }

  } // namespace

  XkbCodeResolver::XkbCodeResolver(std::filesystem::path baseLst) : m_path(std::move(baseLst)) {}

  XkbCodeResolver XkbCodeResolver::fromText(std::string_view text) {
    XkbCodeResolver resolver{std::filesystem::path{}};
    indexBaseLst(text, resolver.m_codes);
    resolver.m_loaded = true;
    return resolver;
  }

  void XkbCodeResolver::load() const {
    m_loaded = true;
    std::ifstream file(m_path);
    if (!file) {
      return;
    }
    std::ostringstream text;
    text << file.rdbuf();
    indexBaseLst(text.str(), m_codes);
  }

  std::string XkbCodeResolver::codeFor(std::string_view description) const {
    if (!m_loaded) {
      load();
    }
    const auto it = m_codes.find(std::string(description));
    return it == m_codes.end() ? std::string{} : it->second;
  }

  std::string abbreviateLayoutCode(std::string_view fullCode) {
    std::string result;
    std::size_t start = 0;
    while (true) {
      const std::size_t colon = fullCode.find(':', start);
      std::string_view part = fullCode.substr(start, colon == std::string_view::npos ? colon : colon - start);
      part = part.substr(0, part.find('-'));
      part = part.substr(0, kMaxCodeLength);
      result += part;
      if (colon == std::string_view::npos) {
        break;
      }
      result += '\n';
      start = colon + 1;
    }
    return result;
  }

  CompositorXkbSource::CompositorXkbSource(const CompositorPlatform& platform, XkbCodeResolver resolver)
      : m_platform(platform), m_resolver(std::move(resolver)) {}

  XkbState CompositorXkbSource::read() {
    XkbState state;
    state.active = m_platform.keyboardLayoutNames().size() > 1;
    if (state.active) {
      const std::string name = m_platform.currentKeyboardLayoutName();
      if (const std::string code = m_resolver.codeFor(name); !code.empty()) {
        m_code = code;
      }
      state.code = m_code;
    }
    return state;
  }

  XkbIndicator::XkbIndicator(const kit::Appearance& appearance, Source source) : m_source(std::move(source)) {
    auto label = std::make_unique<kit::StyledText>(appearance);
    label->setColor(appearance.colors().colOnSurfaceVariant);
    label->setTextAlign(TextAlign::Center);
    // The box of a two-line code is two lines tall; StyledText's fixed-height mode would size it as one.
    label->setBaselineMode(LabelBaselineMode::Text);
    m_label = static_cast<kit::StyledText*>(addChild(std::move(label)));
    refresh();
  }

  void XkbIndicator::refresh() {
    XkbState next = m_source ? m_source() : XkbState{};
    if (m_loaded && next == m_state) {
      return;
    }
    m_loaded = true;
    m_state = std::move(next);
    apply();
  }

  void XkbIndicator::setColor(const Color& color) { m_label->setColor(color); }

  void XkbIndicator::apply() {
    setVisible(m_state.active);
    const std::string text = abbreviateLayoutCode(m_state.code);
    m_label->setText(text);
    m_label->setPixelSize(static_cast<float>(text.contains('\n') ? tokens::font_px::smallie : tokens::font_px::small));
    markLayoutDirty();
  }

  LayoutSize XkbIndicator::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    if (!m_state.active) {
      return constraints.constrain(LayoutSize{});
    }
    m_label->measure(renderer);
    return constraints.constrain(LayoutSize{.width = m_label->width(), .height = m_label->height()});
  }

  void XkbIndicator::doLayout(Renderer& renderer) {
    if (!m_state.active) {
      return;
    }
    m_label->measure(renderer);
    m_label->setPosition((width() - m_label->width()) / 2.0F, (height() - m_label->height()) / 2.0F);
    Node::doLayout(renderer);
  }

} // namespace ii::bar

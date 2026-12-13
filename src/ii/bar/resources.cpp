#include "ii/bar/resources.h"

#include "ii/bar/option_reader.h"
#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"
#include "system/system_monitor_service.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace ii::bar {

  namespace {

    constexpr float kBarHeight = tokens::sizes::baseBarHeight;
    constexpr float kPercentFontSize = static_cast<float>(tokens::font_px::small);
    constexpr float kIconSize = static_cast<float>(tokens::font_px::normal);

    bool visibleInTree(const Node& node) {
      for (const Node* current = &node; current; current = current->parent()) {
        if (!current->visible()) {
          return false;
        }
      }
      return true;
    }

    double clamp01(double value) { return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0; }

    EasingCurve elementMoveCurve() { return kit::bezier(tokens::anim::elementMove::curve); }

    constexpr float kElementMoveMs = static_cast<float>(tokens::anim::elementMove::duration_ms);

  } // namespace

  ResourcesOptions ResourcesOptions::fromJson(const nlohmann::json& root) {
    using option_reader::readBool;
    using option_reader::readInt;
    ResourcesOptions options;
    options.alwaysShowSwap = readBool(root, "/bar/resources/alwaysShowSwap", options.alwaysShowSwap);
    options.alwaysShowCpu = readBool(root, "/bar/resources/alwaysShowCpu", options.alwaysShowCpu);
    options.memoryWarningThreshold =
        readInt(root, "/bar/resources/memoryWarningThreshold", options.memoryWarningThreshold, 0, 1000);
    options.swapWarningThreshold =
        readInt(root, "/bar/resources/swapWarningThreshold", options.swapWarningThreshold, 0, 1000);
    options.cpuWarningThreshold =
        readInt(root, "/bar/resources/cpuWarningThreshold", options.cpuWarningThreshold, 0, 1000);
    // A zero or negative interval would poll on every tick; the QML timer would spin. Keep at least 100 ms.
    options.updateIntervalMs = readInt(root, "/resources/updateInterval", options.updateIntervalMs, 100, 3'600'000);
    options.hoverPopup = !readBool(root, "/bar/tooltips/clickToShow", !options.hoverPopup);
    return options;
  }

  ResourceReading resourceReadingFrom(const SystemStats& stats) {
    ResourceReading reading;
    reading.memory = clamp01(stats.ramUsagePercent / 100.0);
    if (stats.swapTotalMb > 0) {
      reading.swap = clamp01(static_cast<double>(stats.swapUsedMb) / static_cast<double>(stats.swapTotalMb));
    }
    reading.cpu = clamp01(stats.cpuUsagePercent / 100.0);
    return reading;
  }

  std::optional<ResourceReading> resourceReadingFrom(const SystemMonitorService* monitor) {
    if (monitor == nullptr) {
      return std::nullopt;
    }
    const SystemStats stats = monitor->latest();
    if (stats.sampledAt == std::chrono::steady_clock::time_point{}) {
      return std::nullopt;
    }
    return resourceReadingFrom(stats);
  }

  ResourceVisibility resourceVisibility(
      const ResourcesOptions& options, double swapFraction, const std::optional<std::string>& mediaTitle,
      bool alwaysShowAll
  ) noexcept {
    ResourceVisibility visibility;
    const bool hasTitle = mediaTitle.has_value() && !mediaTitle->empty();
    visibility.swap = (options.alwaysShowSwap && swapFraction > 0.0) || !mediaTitle.has_value() || alwaysShowAll;
    visibility.cpu = options.alwaysShowCpu || !hasTitle || alwaysShowAll;
    return visibility;
  }

  bool isResourceWarning(double fraction, int threshold) noexcept {
    return fraction * 100.0 >= static_cast<double>(threshold);
  }

  std::string resourcePercentText(double fraction) { return std::to_string(std::llround(clamp01(fraction) * 100.0)); }

  ResourceItem::ResourceItem(const kit::Appearance& appearance, std::string iconName, int warningThreshold)
      : m_appearance(appearance), m_threshold(warningThreshold) {
    // The row slides in and out of the item; what is outside must not paint over the neighbours.
    setClipChildren(true);
    setSize(0.0F, kBarHeight);

    m_row = addChild(std::make_unique<Node>());
    m_row->setSize(0.0F, kBarHeight);

    auto disc = std::make_unique<kit::CircularProgress>(appearance, kDiscSize);
    disc->setAnimationEnabled(false);
    disc->setIcon(std::move(iconName), kIconSize, 1.0F);
    disc->setPosition(0.0F, (kBarHeight - kDiscSize) / 2.0F);
    m_disc = static_cast<kit::CircularProgress*>(m_row->addChild(std::move(disc)));

    auto text = std::make_unique<kit::StyledText>(appearance);
    text->setPixelSize(kPercentFontSize);
    text->setColor(appearance.colors().colOnLayer1);
    m_text = static_cast<kit::StyledText*>(m_row->addChild(std::move(text)));

    applyFraction();
  }

  void ResourceItem::setFraction(double fraction) {
    fraction = clamp01(fraction);
    if (fraction == m_fraction) {
      return;
    }
    m_fraction = fraction;
    applyFraction();
  }

  void ResourceItem::setWarningThreshold(int threshold) {
    if (threshold == m_threshold) {
      return;
    }
    m_threshold = threshold;
    applyFraction();
  }

  void ResourceItem::applyFraction() {
    m_warning = isResourceWarning(m_fraction, m_threshold);
    m_disc->setValue(static_cast<float>(m_fraction));
    m_disc->setColor(m_warning ? m_appearance.colors().colError : m_appearance.colors().colOnSecondaryContainer);
    m_disc->setLightBleedingCompensation(!m_warning);
    m_text->setText(resourcePercentText(m_fraction));
    markLayoutDirty();
  }

  void ResourceItem::setShown(bool shown) {
    if (shown == m_shown) {
      return;
    }
    m_shown = shown;
    if (!m_measured) {
      return; // the first measure puts the row where the state says
    }
    AnimationManager* manager = animationManager();
    if (manager == nullptr) {
      snapToState();
      return;
    }
    if (m_xAnimation != 0) {
      manager->cancel(m_xAnimation);
      m_xAnimation = 0;
    }
    const float target = shown ? 0.0F : -m_rowWidth;
    m_xAnimation = manager->animate(
        m_x, target, kElementMoveMs, elementMoveCurve(), [this](float x) { applyRowX(x); },
        [this, target] {
          m_xAnimation = 0;
          applyRowX(target);
        },
        this
    );
  }

  void ResourceItem::measureContent(Renderer& renderer) {
    m_text->measure(renderer);
    const TextMetrics box = renderer.measureText("100", kPercentFontSize, m_text->font());
    const float rowWidth = kDiscSize + kSpacing + box.width;

    // The percentage is centred in its "100"-wide box.
    m_text->setPosition(
        kDiscSize + kSpacing + (box.width - m_text->width()) / 2.0F, (kBarHeight - m_text->height()) / 2.0F
    );
    if (!m_measured || rowWidth != m_rowWidth) {
      m_rowWidth = rowWidth;
      m_row->setSize(m_rowWidth, kBarHeight);
      m_measured = true;
      snapToState();
    }
  }

  void ResourceItem::snapToState() {
    AnimationManager* manager = animationManager();
    if (manager != nullptr) {
      manager->cancelForOwner(this);
    }
    m_xAnimation = 0;
    m_widthAnimation = 0;
    m_x = m_shown ? 0.0F : -m_rowWidth;
    m_row->setPosition(m_x, 0.0F);
    m_widthTarget = m_x < 0.0F ? 0.0F : m_rowWidth;
    applyWidth(m_widthTarget);
  }

  void ResourceItem::applyRowX(float x) {
    m_x = x;
    m_row->setPosition(m_x, 0.0F);
    retargetWidth();
  }

  // `implicitWidth: resourceRowLayout.x < 0 ? 0 : resourceRowLayout.implicitWidth` with a Behavior: a change of the
  // target starts a new animation from the width as it is.
  void ResourceItem::retargetWidth() {
    const float target = m_x < 0.0F ? 0.0F : m_rowWidth;
    if (target == m_widthTarget) {
      return;
    }
    m_widthTarget = target;
    AnimationManager* manager = animationManager();
    if (manager == nullptr) {
      applyWidth(target);
      return;
    }
    if (m_widthAnimation != 0) {
      manager->cancel(m_widthAnimation);
    }
    m_widthAnimation = manager->animate(
        width(), target, kElementMoveMs, elementMoveCurve(), [this](float w) { applyWidth(w); },
        [this, target] {
          m_widthAnimation = 0;
          applyWidth(target);
        },
        this
    );
  }

  void ResourceItem::applyWidth(float width) {
    width = std::max(0.0F, width);
    setSize(width, kBarHeight);
    setVisible(width > 0.0F);
    markLayoutDirty();
  }

  ResourcesWidget::ResourcesWidget(const kit::Appearance& appearance, ResourcesOptions options, Source source)
      : m_options(options), m_source(std::move(source)) {
    setSize(2.0F * kSideMargin, kBarHeight);
    m_popupTrigger.setHoverEnabled(m_options.hoverPopup);

    constexpr std::array<const char*, 3> kIcons{"memory", "swap_horiz", "planner_review"};
    const std::array<int, 3> thresholds{
        m_options.memoryWarningThreshold, m_options.swapWarningThreshold, m_options.cpuWarningThreshold
    };
    for (std::size_t i = 0; i < m_items.size(); ++i) {
      m_items[i] =
          static_cast<ResourceItem*>(addChild(std::make_unique<ResourceItem>(appearance, kIcons[i], thresholds[i])));
    }
    refresh();
    armTimer();
  }

  void ResourcesWidget::refresh() {
    if (!m_pollingEnabled || !visibleInTree(*this)) {
      return;
    }
    ResourcesData next = m_source ? m_source() : ResourcesData{};
    if (m_loaded && next == m_data) {
      return;
    }
    m_loaded = true;
    m_data = std::move(next);
    apply();
  }

  void ResourcesWidget::poll(std::chrono::steady_clock::time_point now) {
    if (!m_pollingEnabled || !visibleInTree(*this)) {
      return;
    }
    if (m_lastRead.has_value() && now - *m_lastRead < updateInterval()) {
      return;
    }
    m_lastRead = now;
    refresh();
  }

  void ResourcesWidget::setOptions(const ResourcesOptions& options) {
    if (options == m_options) {
      return;
    }
    m_options = options;
    m_popupTrigger.setHoverEnabled(m_options.hoverPopup);
    apply();
    armTimer();
  }

  void ResourcesWidget::armTimer() {
    m_timer.stop();
    if (m_pollingEnabled) {
      m_timer.startRepeating(updateInterval(), [this] { refresh(); });
    }
  }

  void ResourcesWidget::setPollingEnabled(bool enabled) {
    if (m_pollingEnabled == enabled) {
      return;
    }
    m_pollingEnabled = enabled;
    if (enabled) {
      refresh();
    }
    armTimer();
  }

  void ResourcesWidget::setShortenedForm(ShortenedForm form) {
    if (form == m_form) {
      return;
    }
    m_form = form;
    setFlexGrow(form == ShortenedForm::HellaShortened ? 1.0F : 0.0F);
    apply();
  }

  void ResourcesWidget::apply() {
    memory().setFraction(m_data.reading.memory);
    swap().setFraction(m_data.reading.swap);
    cpu().setFraction(m_data.reading.cpu);
    memory().setWarningThreshold(m_options.memoryWarningThreshold);
    swap().setWarningThreshold(m_options.swapWarningThreshold);
    cpu().setWarningThreshold(m_options.cpuWarningThreshold);

    const ResourceVisibility visible =
        resourceVisibility(m_options, m_data.reading.swap, m_data.mediaTitle, m_form == ShortenedForm::HellaShortened);
    memory().setShown(visible.memory);
    swap().setShown(visible.swap);
    cpu().setShown(visible.cpu);
    markLayoutDirty();
  }

  bool ResourcesWidget::animating() const noexcept {
    return std::ranges::any_of(m_items, [](const ResourceItem* item) { return item->animating(); });
  }

  float ResourcesWidget::arrangeItems(Renderer& renderer) {
    float x = kSideMargin;
    for (std::size_t i = 0; i < m_items.size(); ++i) {
      ResourceItem& item = *m_items[i];
      item.measureContent(renderer);
      // An invisible item (no width) takes no room, and no margin, in the QML RowLayout.
      if (item.width() <= 0.0F) {
        continue;
      }
      if (i > 0 && item.shown()) {
        x += kLeadMargin;
      }
      // The items are a bar high, centred on the widget like the QML RowLayout centres its 40 px tall Resources item
      // in a group whose inner height is 30.
      item.setPosition(x, (height() - kBarHeight) / 2.0F);
      x += item.width();
    }
    return x + kSideMargin;
  }

  LayoutSize ResourcesWidget::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    const float wanted = arrangeItems(renderer);
    return constraints.constrain(LayoutSize{.width = wanted, .height = kBarHeight});
  }

  void ResourcesWidget::doLayout(Renderer& renderer) {
    const float wanted = arrangeItems(renderer);
    if (!sizeAssignedByLayout()) {
      setSize(wanted, kBarHeight);
    }
    InputArea::doLayout(renderer);
  }

} // namespace ii::bar

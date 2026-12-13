#include "ii/bar/sys_tray_menu.h"

#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"
#include "ii/kit/translation.h"
#include "render/core/renderer.h"
#include "ui/controls/flex.h"
#include "ui/controls/image.h"
#include "ui/controls/scroll_view.h"
#include "util/base64.h"

#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>
#include <utility>

namespace ii::bar {

  namespace {

    constexpr float kMoveFastMs = static_cast<float>(tokens::anim::elementMoveFast::duration_ms);
    constexpr float kResizeMs = static_cast<float>(tokens::anim::elementResize::duration_ms);
    constexpr float kElevation = tokens::sizes::elevationMargin;
    constexpr float kWindowRounding = static_cast<float>(tokens::rounding::windowRounding);
    // The buttons' radius: popupBackground.radius - popupBackground.padding.
    constexpr float kButtonRadius = kWindowRounding - SysTrayMenu::kPadding;
    // The back and pin entries: MaterialSymbol 20 / 18 px and a StyledText at its default size.
    constexpr float kBackIcon = 20.0F;
    constexpr float kPinIcon = 18.0F;
    // The radio button: a 20 px ring with a 2 px border, and a 10 px dot when checked.
    constexpr float kRadioBorder = 2.0F;
    constexpr float kRadioDot = 10.0F;

    using SymbolRow = SysTrayMenuPage::SymbolRow;

    SymbolRow
    addSymbolRow(const kit::Appearance& appearance, kit::RippleButton& button, const char* symbol, float size) {
      auto row = std::make_unique<Node>();
      row->setHitTestVisible(false);
      auto glyph = std::make_unique<kit::MaterialSymbol>(symbol, size);
      glyph->setColor(appearance.m3colors().onBackground);
      SymbolRow out;
      out.symbol = static_cast<kit::MaterialSymbol*>(row->addChild(std::move(glyph)));
      out.label = static_cast<kit::StyledText*>(row->addChild(std::make_unique<kit::StyledText>(appearance)));
      button.setContent(std::move(row));
      return out;
    }

    // Lays a symbol row out centred on a button of `height`, starting at the padding; returns its implicit width.
    float placeSymbolRow(Renderer& renderer, const SymbolRow& row, float height) {
      row.label->measure(renderer);
      const float size = row.symbol->fontSize();
      const TextMetrics glyph = renderer.measureText(row.symbol->text(), size, row.symbol->font());
      row.symbol->setPosition(
          SysTrayMenuEntry::kPadding + (size - glyph.width) / 2.0F, height / 2.0F - (glyph.top + glyph.bottom) / 2.0F
      );
      const float labelX = SysTrayMenuEntry::kPadding + size + SysTrayMenuEntry::kSpacing;
      row.label->setPosition(labelX, (height - row.label->height()) / 2.0F);
      return size + SysTrayMenuEntry::kSpacing + row.label->width();
    }

    std::unique_ptr<kit::RippleButton> menuButton(const kit::Appearance& appearance) {
      auto button = std::make_unique<kit::RippleButton>(appearance);
      button->setButtonRadius(kButtonRadius);
      button->setAcceptedButtons(InputArea::buttonMask(BTN_LEFT));
      return button;
    }

  } // namespace

  SysTrayMenuEntry::SysTrayMenuEntry(
      const kit::Appearance& appearance, const TrayMenuEntry& entry, MenuColumns columns, float radius,
      const std::function<std::string(const std::string&, int)>& iconPath
  )
      : kit::RippleButton(appearance) {
    setButtonRadius(radius);
    setAcceptedButtons(InputArea::buttonMask(BTN_LEFT));
    setEntry(appearance, entry, columns, iconPath);
  }

  void SysTrayMenuEntry::setEntry(
      const kit::Appearance& appearance, const TrayMenuEntry& entry, MenuColumns columns,
      const std::function<std::string(const std::string&, int)>& iconPath
  ) {
    m_entry = entry;
    m_columns = columns;
    m_check = nullptr;
    m_radioRing = nullptr;
    m_radioDot = nullptr;
    m_icon = nullptr;
    m_iconSource.clear();
    m_iconDirty = false;
    m_chevron = nullptr;

    const Color text = appearance.m3colors().onBackground;
    auto row = std::make_unique<Node>();
    row->setHitTestVisible(false);
    switch (menuButtonType(entry)) {
    case MenuButtonType::RadioButton: {
      // StyledRadioButton: the ring in the primary colour when checked, else on-surface-variant; the dot only when
      // checked.
      const bool checked = menuCheckState(entry) == MenuCheckState::Checked;
      const auto& c = appearance.colors();
      RoundedRectStyle ring;
      ring.border = checked ? c.colPrimary : appearance.m3colors().onSurfaceVariant;
      ring.borderWidth = kRadioBorder;
      ring.radius = Radii(kColumn / 2.0F);
      auto ringNode = std::make_unique<RectNode>();
      ringNode->setStyle(ring);
      ringNode->setSize(kColumn, kColumn);
      m_radioRing = static_cast<RectNode*>(row->addChild(std::move(ringNode)));
      if (checked) {
        RoundedRectStyle dot;
        dot.fill = c.colPrimary;
        dot.radius = Radii(kRadioDot / 2.0F);
        auto dotNode = std::make_unique<RectNode>();
        dotNode->setStyle(dot);
        dotNode->setSize(kRadioDot, kRadioDot);
        m_radioDot = static_cast<RectNode*>(row->addChild(std::move(dotNode)));
      }
      break;
    }
    case MenuButtonType::CheckBox:
      if (menuCheckState(entry) != MenuCheckState::Unchecked) {
        auto check = std::make_unique<kit::MaterialSymbol>(
            menuCheckState(entry) == MenuCheckState::PartiallyChecked ? "check_indeterminate_small" : "check", kColumn
        );
        check->setColor(text);
        m_check = static_cast<kit::MaterialSymbol*>(row->addChild(std::move(check)));
      }
      break;
    case MenuButtonType::None:
      break;
    }

    if (menuEntryHasIcon(entry)) {
      if (!entry.iconName.empty() && iconPath) {
        m_iconSource = iconPath(entry.iconName, static_cast<int>(kColumn * 2.0F));
      }
      if (m_iconSource.empty() && !entry.iconData.empty()) {
        m_iconSource = "data:image/png;base64," + Base64::encode(entry.iconData.data(), entry.iconData.size());
      }
      if (!m_iconSource.empty()) {
        auto icon = std::make_unique<Image>();
        icon->setFit(ImageFit::Contain);
        icon->setHitTestVisible(false);
        icon->setSize(kColumn, kColumn);
        m_icon = static_cast<Image*>(row->addChild(std::move(icon)));
        m_iconDirty = true;
      }
    }

    auto label = std::make_unique<kit::StyledText>(appearance);
    label->setPixelSize(static_cast<float>(tokens::font_px::smallie));
    label->setText(entry.label);
    label->setMaxLines(1);
    m_label = static_cast<kit::StyledText*>(row->addChild(std::move(label)));

    if (entry.hasSubmenu) {
      auto chevron = std::make_unique<kit::MaterialSymbol>("chevron_right", kColumn);
      chevron->setColor(text);
      m_chevron = static_cast<kit::MaterialSymbol*>(row->addChild(std::move(chevron)));
    }
    m_row = setContent(std::move(row));
    markLayoutDirty();
  }

  float SysTrayMenuEntry::rowWidth(Renderer& renderer) {
    // The label's own width, not the cut one of the last layout.
    m_label->setMaxWidth(0.0F);
    m_label->measure(renderer);
    float width = 0.0F;
    int columns = 0;
    const auto add = [&](float w) {
      width += w;
      ++columns;
    };
    if (m_columns.interaction || menuButtonType(m_entry) != MenuButtonType::None) {
      add(kColumn);
    }
    if (m_columns.icon || menuEntryHasIcon(m_entry)) {
      add(kColumn);
    }
    add(m_label->width());
    if (m_chevron != nullptr) {
      add(kColumn);
    }
    return width + kSpacing * static_cast<float>(columns - 1);
  }

  LayoutSize SysTrayMenuEntry::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    return constraints.constrain(LayoutSize{.width = rowWidth(renderer) + 2.0F * kPadding, .height = kHeight});
  }

  void SysTrayMenuEntry::doLayout(Renderer& renderer) {
    if (!sizeAssignedByLayout() && width() <= 0.0F) {
      setSize(rowWidth(renderer) + 2.0F * kPadding, kHeight);
    }
    m_label->measure(renderer);
    const float h = height();
    const float columnY = (h - kColumn) / 2.0F;
    float x = kPadding;
    const auto placeSymbol = [&](kit::MaterialSymbol* symbol, float left) {
      const TextMetrics glyph = renderer.measureText(symbol->text(), symbol->fontSize(), symbol->font());
      symbol->setPosition(left + (kColumn - glyph.width) / 2.0F, h / 2.0F - (glyph.top + glyph.bottom) / 2.0F);
    };

    if (m_columns.interaction || menuButtonType(m_entry) != MenuButtonType::None) {
      if (m_radioRing != nullptr) {
        m_radioRing->setPosition(x, columnY);
      }
      if (m_radioDot != nullptr) {
        m_radioDot->setPosition(x + (kColumn - kRadioDot) / 2.0F, columnY + (kColumn - kRadioDot) / 2.0F);
      }
      if (m_check != nullptr) {
        placeSymbol(m_check, x);
      }
      x += kColumn + kSpacing;
    }
    if (m_columns.icon || menuEntryHasIcon(m_entry)) {
      if (m_icon != nullptr) {
        if (m_iconDirty) {
          m_iconDirty = false;
          m_icon->setSourceFile(renderer, m_iconSource, ImageSourceOptions{.targetSize = static_cast<int>(kColumn)});
        }
        m_icon->setPosition(x, columnY);
      }
      x += kColumn + kSpacing;
    }
    // The label fills what is left, the chevron at the right end.
    const float chevronWidth = m_chevron != nullptr ? kColumn + kSpacing : 0.0F;
    m_label->setMaxWidth(std::max(0.0F, width() - kPadding - chevronWidth - x));
    m_label->measure(renderer);
    m_label->setPosition(x, (h - m_label->height()) / 2.0F);
    if (m_chevron != nullptr) {
      placeSymbol(m_chevron, width() - kPadding - kColumn);
    }
    m_row->setSize(width(), h);
    kit::RippleButton::doLayout(renderer);
  }

  SysTrayMenuSeparator::SysTrayMenuSeparator(const Color& color) {
    setHitTestVisible(false);
    RoundedRectStyle style;
    style.fill = color;
    auto line = std::make_unique<RectNode>();
    line->setStyle(style);
    m_line = static_cast<RectNode*>(addChild(std::move(line)));
  }

  LayoutSize SysTrayMenuSeparator::doMeasure(Renderer& /*renderer*/, const LayoutConstraints& constraints) {
    return constraints.constrain(LayoutSize{.width = 0.0F, .height = 1.0F});
  }

  void SysTrayMenuSeparator::doLayout(Renderer& renderer) {
    m_line->setPosition(0.0F, 0.0F);
    m_line->setSize(width(), 1.0F);
    Node::doLayout(renderer);
  }

  SysTrayMenuPage::SysTrayMenuPage(
      const kit::Appearance& appearance, const TrayMenuSource& source, std::int32_t parentId, bool subMenu,
      bool pinnable, Actions actions
  )
      : m_appearance(appearance), m_source(source), m_parentId(parentId), m_actions(std::move(actions)) {
    if (subMenu) {
      auto back = menuButton(appearance);
      m_backRow = addSymbolRow(appearance, *back, "chevron_left", kBackIcon);
      m_backRow.label->setSourceText("Back");
      back->setOnDown([this] {
        if (m_actions.back) {
          m_actions.back();
        }
      });
      m_back = static_cast<kit::RippleButton*>(addChild(std::move(back)));
    }
    if (pinnable) {
      auto pin = menuButton(appearance);
      m_pinRow = addSymbolRow(appearance, *pin, "push_pin", kPinIcon);
      pin->setOnRelease([this] {
        if (m_actions.togglePin) {
          m_actions.togglePin();
        }
      });
      m_pin = static_cast<kit::RippleButton*>(addChild(std::move(pin)));
      setPinEntry(true, false);
    }
    RoundedRectStyle line;
    line.fill = appearance.colors().colSubtext;
    auto lineNode = std::make_unique<RectNode>();
    lineNode->setStyle(line);
    m_line = static_cast<RectNode*>(addChild(std::move(lineNode)));

    if (m_source.opened) {
      m_source.opened(m_parentId);
    }
    refresh();
  }

  SysTrayMenuPage::~SysTrayMenuPage() {
    if (m_source.closed) {
      m_source.closed(m_parentId);
    }
  }

  void SysTrayMenuPage::refresh() {
    std::vector<TrayMenuEntry> next = m_source.entries ? m_source.entries(m_parentId) : std::vector<TrayMenuEntry>{};
    if (next == m_entries) {
      return;
    }
    // The rows by entry id: an id that stays keeps its row (a hover or a press on it survives the update).
    std::vector<std::pair<std::int32_t, Node*>> previous;
    previous.reserve(m_entries.size());
    for (std::size_t i = 0; i < m_entries.size() && i < m_rows.size(); ++i) {
      previous.emplace_back(m_entries[i].id, m_rows[i]);
    }
    const auto take = [&previous](std::int32_t id) -> Node* {
      const auto it = std::ranges::find_if(previous, [id](const auto& row) { return row.first == id; });
      if (it == previous.end()) {
        return nullptr;
      }
      Node* row = it->second;
      previous.erase(it);
      return row;
    };

    m_entries = std::move(next);
    const MenuColumns columns = menuColumns(m_entries);
    std::vector<Node*> rows;
    rows.reserve(m_entries.size());
    for (const TrayMenuEntry& entry : m_entries) {
      Node* kept = take(entry.id);
      if (entry.separator) {
        if (dynamic_cast<SysTrayMenuSeparator*>(kept) == nullptr) {
          if (kept != nullptr) {
            previous.emplace_back(entry.id, kept);
          }
          kept = addChild(std::make_unique<SysTrayMenuSeparator>(m_appearance.m3colors().outlineVariant));
        }
        rows.push_back(kept);
        continue;
      }
      auto* row = dynamic_cast<SysTrayMenuEntry*>(kept);
      if (row == nullptr) {
        if (kept != nullptr) {
          previous.emplace_back(entry.id, kept);
        }
        row = static_cast<SysTrayMenuEntry*>(addChild(
            std::make_unique<SysTrayMenuEntry>(m_appearance, entry, columns, kButtonRadius, m_source.iconPath)
        ));
      } else if (row->entry() != entry || row->columns() != columns) {
        row->setEntry(m_appearance, entry, columns, m_source.iconPath);
      }
      const std::int32_t id = entry.id;
      const bool submenu = entry.hasSubmenu;
      row->setOnRelease([this, id, submenu] {
        if (submenu) {
          if (m_actions.openSubmenu) {
            m_actions.openSubmenu(id);
          }
          return;
        }
        if (m_source.trigger) {
          m_source.trigger(id);
        }
        if (m_actions.dismiss) {
          m_actions.dismiss();
        }
      });
      rows.push_back(row);
    }
    for (const auto& [id, row] : previous) {
      (void)removeChild(row);
    }
    m_rows = std::move(rows);
    markLayoutDirty();
  }

  void SysTrayMenuPage::setPinEntry(bool shown, bool pinned) {
    if (m_pin == nullptr) {
      return;
    }
    m_pin->setVisible(shown);
    m_pinRow.label->setSourceText(pinned ? "Unpin" : "Pin");
    markLayoutDirty();
  }

  std::vector<SysTrayMenuPage::Item> SysTrayMenuPage::items() const {
    std::vector<Item> out;
    if (m_back != nullptr) {
      out.push_back({m_back, 0.0F, 0.0F});
    }
    if (m_pin != nullptr && m_pin->visible()) {
      out.push_back({m_pin, 0.0F, 0.0F});
    }
    out.push_back({m_line, 4.0F, 4.0F});
    for (Node* row : m_rows) {
      const bool separator = dynamic_cast<SysTrayMenuSeparator*>(row) != nullptr;
      const float margin = separator ? SysTrayMenuSeparator::kMargin : 0.0F;
      out.push_back({row, margin, margin});
    }
    return out;
  }

  LayoutSize SysTrayMenuPage::place(Renderer& renderer, float width, bool apply) {
    float implicitWidth = 0.0F;
    float y = 0.0F;
    for (const Item& item : items()) {
      float itemWidth = 0.0F;
      float itemHeight = 0.0F;
      if (item.node == m_line) {
        itemHeight = 1.0F;
      } else if (item.node == m_back || item.node == m_pin) {
        // implicitWidth: contentItem.implicitWidth + horizontalPadding * 2; 36 px tall.
        const SymbolRow& symbols = item.node == m_back ? m_backRow : m_pinRow;
        itemWidth = placeSymbolRow(renderer, symbols, SysTrayMenuEntry::kHeight) + 2.0F * SysTrayMenuEntry::kPadding;
        itemHeight = SysTrayMenuEntry::kHeight;
      } else {
        const LayoutSize size = item.node->measure(renderer, LayoutConstraints::unconstrained());
        itemWidth = size.width;
        itemHeight = size.height;
      }
      implicitWidth = std::max(implicitWidth, itemWidth);
      y += item.topMargin;
      if (apply) {
        item.node->setPosition(0.0F, y);
        item.node->setSize(width, itemHeight);
      }
      y += itemHeight + item.bottomMargin;
    }
    return LayoutSize{.width = implicitWidth, .height = y};
  }

  LayoutSize SysTrayMenuPage::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    return constraints.constrain(place(renderer, 0.0F, false));
  }

  void SysTrayMenuPage::doLayout(Renderer& renderer) {
    const LayoutSize implicit = place(renderer, 0.0F, false);
    if (!sizeAssignedByLayout() && width() <= 0.0F) {
      setSize(implicit.width, implicit.height);
    }
    (void)place(renderer, width(), true);
    Node::doLayout(renderer);
  }

  SysTrayMenu::SysTrayMenu(
      const kit::Appearance& appearance, TrayMenuSource source, std::string trayItemId, TrayMenuAttach attach,
      Callbacks callbacks
  )
      : m_appearance(appearance), m_source(std::move(source)), m_trayItemId(std::move(trayItemId)), m_attach(attach),
        m_callbacks(std::move(callbacks)),
        m_cardOpacity(
            *this, 0.0F, kMoveFastMs, kit::bezier(tokens::anim::elementMoveFast::curve),
            [this](float value) {
              m_card->setOpacity(value);
              m_shadow->setOpacity(value);
            }
        ),
        m_cardHeight(*this, 0.0F, kResizeMs, kit::bezier(tokens::anim::elementResize::curve), [this](float value) {
          applyCardHeight(value);
        }) {
    // The window's MouseArea: back and right buttons go back a page.
    setAcceptedButtons(InputArea::buttonMask({BTN_RIGHT, BTN_SIDE, BTN_BACK}));
    setOnPress([this](const PointerData& data) {
      if (data.pressed && depth() > 1) {
        pop();
      }
    });

    m_shadow = static_cast<BoxShadowNode*>(addChild(std::make_unique<BoxShadowNode>()));
    auto card = std::make_unique<RectNode>();
    card->setClipChildren(true);
    RoundedRectStyle style;
    style.fill = appearance.colors().colLayer0;
    style.border = appearance.colors().colLayer0Border;
    style.borderWidth = 1.0F;
    style.radius = Radii(kWindowRounding);
    card->setStyle(style);
    m_card = static_cast<RectNode*>(addChild(std::move(card)));
    m_shadow->setStyle(
        BoxShadowStyle{
            .color = appearance.colors().colShadow,
            .blur = 0.9F * kElevation,
            .offsetX = 0.0F,
            .offsetY = 1.0F,
            .spread = 1.0F,
            .radius = Radii(kWindowRounding),
        }
    );
    // The pages scroll when the current one is taller than the room the window has (TrayMenu's scroll view).
    auto scroll = std::make_unique<ScrollView>();
    scroll->setViewportPaddingH(0.0F);
    scroll->setViewportPaddingV(0.0F);
    scroll->clearFill();
    scroll->clearBorder();
    scroll->setScrollbarVisible(true);
    scroll->setScrollbarInsetV(kButtonRadius);
    scroll->content()->setAlign(FlexAlign::Stretch);
    m_scroll = static_cast<ScrollView*>(m_card->addChild(std::move(scroll)));
    m_scroll->setPosition(kPadding, kPadding);
    m_stack = m_scroll->content();

    // The card fades in when the menu opens (Component.onCompleted: opacity = 1).
    m_cardOpacity.jump(0.0F);
    push(0);
    m_cardOpacity.set(1.0F);
  }

  SysTrayMenu::~SysTrayMenu() {
    // The pages read the source when they close; it goes with this object, before the children.
    m_popped.clear();
    for (SysTrayMenuPage* page : m_pages) {
      (void)m_stack->removeChild(page);
    }
    m_pages.clear();
  }

  void SysTrayMenu::setAnimationManager(AnimationManager* manager) {
    InputArea::setAnimationManager(manager);
    if (manager != nullptr) {
      // The fade starts once the menu is on a surface that animates.
      m_cardOpacity.jump(0.0F);
      m_cardOpacity.set(1.0F);
    }
  }

  SysTrayMenuPage::Actions SysTrayMenu::pageActions() {
    return SysTrayMenuPage::Actions{
        .back = [this] { pop(); },
        .togglePin =
            [this] {
              if (m_callbacks.togglePin) {
                m_callbacks.togglePin();
              }
            },
        .dismiss =
            [this] {
              if (m_callbacks.dismiss) {
                m_callbacks.dismiss();
              }
            },
        .openSubmenu = [this](std::int32_t id) { push(id); },
    };
  }

  void SysTrayMenu::push(std::int32_t parentId) {
    const bool subMenu = !m_pages.empty();
    auto page = std::make_unique<SysTrayMenuPage>(
        m_appearance, m_source, parentId, subMenu, !m_trayItemId.empty(), pageActions()
    );
    auto* added = static_cast<SysTrayMenuPage*>(m_stack->addChild(std::move(page)));
    if (subMenu) {
      // SubMenu fades in as the stack shows it.
      added->setOpacity(0.0F);
      if (AnimationManager* manager = animationManager(); manager != nullptr) {
        (void)manager->animate(
            0.0F, 1.0F, kMoveFastMs, kit::bezier(tokens::anim::elementMoveFast::curve),
            [added](float value) { added->setOpacity(value); }, {}, added
        );
      } else {
        added->setOpacity(1.0F);
      }
    }
    m_pages.push_back(added);
    // A page shows from its top.
    m_scroll->setScrollOffset(0.0F);
    pagesChanged();
  }

  void SysTrayMenu::pop() {
    if (m_pages.size() <= 1) {
      return;
    }
    SysTrayMenuPage* page = m_pages.back();
    m_pages.pop_back();
    if (AnimationManager* manager = animationManager(); manager != nullptr) {
      manager->cancelForOwner(page);
    }
    m_popped.push_back(m_stack->removeChild(page));
    m_scroll->setScrollOffset(0.0F);
    pagesChanged();
  }

  void SysTrayMenu::refresh() {
    for (SysTrayMenuPage* page : m_pages) {
      page->refresh();
    }
    pagesChanged();
  }

  void SysTrayMenu::pagesChanged() {
    const bool pinned = m_callbacks.pinned && m_callbacks.pinned();
    for (std::size_t i = 0; i < m_pages.size(); ++i) {
      m_pages[i]->setVisible(i + 1 == m_pages.size());
      m_pages[i]->setPinEntry(m_pages.size() == 1, pinned);
    }
    markLayoutDirty();
    if (m_callbacks.resized) {
      m_callbacks.resized();
    }
  }

  LayoutSize SysTrayMenu::windowSize(Renderer& renderer) {
    float width = 0.0F;
    float height = 0.0F;
    for (SysTrayMenuPage* page : m_pages) {
      const LayoutSize size = page->measure(renderer, LayoutConstraints::unconstrained());
      width = std::max(width, size.width);
      height = std::max(height, size.height);
    }
    return LayoutSize{
        .width = std::min(std::ceil(width + 2.0F * kPadding + 2.0F * kElevation), m_maxWindow.width),
        .height = std::min(std::ceil(height + 2.0F * kPadding + 2.0F * kElevation), m_maxWindow.height),
    };
  }

  void SysTrayMenu::setMaxWindowSize(float width, float height) {
    // Room for the margins, the padding and one row at least.
    const float least = 2.0F * (kElevation + kPadding) + SysTrayMenuEntry::kHeight;
    const auto bound = [least](float value) {
      return std::isfinite(value) ? std::max(std::floor(value), least) : std::numeric_limits<float>::max();
    };
    const LayoutSize next{.width = bound(width), .height = bound(height)};
    if (next.width == m_maxWindow.width && next.height == m_maxWindow.height) {
      return;
    }
    m_maxWindow = next;
    markLayoutDirty();
  }

  LayoutSize SysTrayMenu::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    return constraints.constrain(windowSize(renderer));
  }

  void SysTrayMenu::applyCardHeight(float height) {
    const float windowHeight = this->height();
    float y = kElevation;
    if (m_attach == TrayMenuAttach::Bottom) {
      y = windowHeight - kElevation - height;
    } else if (m_attach == TrayMenuAttach::Center) {
      y = (windowHeight - height) / 2.0F;
    }
    m_card->setPosition(kElevation, y);
    m_card->setSize(std::max(0.0F, width() - 2.0F * kElevation), height);
    m_shadow->setBox(m_card->x(), m_card->y(), m_card->width(), m_card->height());
    markPaintDirty();
  }

  void SysTrayMenu::doLayout(Renderer& renderer) {
    m_popped.clear();
    if (!sizeAssignedByLayout() && (width() <= 0.0F || height() <= 0.0F)) {
      const LayoutSize size = windowSize(renderer);
      setSize(size.width, size.height);
    }
    SysTrayMenuPage& page = currentPage();
    const LayoutSize implicit = page.measure(renderer, LayoutConstraints::unconstrained());
    const float pageWidth = std::max(0.0F, width() - 2.0F * kElevation - 2.0F * kPadding);
    // The page's height, or what the window has room for; the rest scrolls.
    const float viewport = std::min(implicit.height, std::max(0.0F, height() - 2.0F * kElevation - 2.0F * kPadding));
    m_scroll->setSize(pageWidth, viewport);
    m_scroll->layout(renderer);
    // Behavior on implicitHeight: the first height lands at once.
    const float cardHeight = viewport + 2.0F * kPadding;
    if (!m_cardHeightSet) {
      m_cardHeightSet = true;
      m_cardHeight.jump(cardHeight);
    } else {
      m_cardHeight.set(cardHeight);
      applyCardHeight(m_cardHeight.value());
    }
    InputArea::doLayout(renderer);
  }

} // namespace ii::bar

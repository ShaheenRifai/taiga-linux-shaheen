/**
 * Taiga
 * Copyright (C) 2010-2026, Eren Okka
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#include "navigation_widget.hpp"

#include <QMouseEvent>

#include "gui/main/main_window.hpp"
#include "gui/main/navigation_item_delegate.hpp"
#include "gui/utils/theme.hpp"
#include "media/anime_list.hpp"
#include "sync/anilist/anilist.hpp"
#include "sync/kitsu/kitsu.hpp"
#include "sync/myanimelist/myanimelist.hpp"
#include "sync/queue.hpp"

namespace gui {

NavigationWidget::NavigationWidget(QWidget* parent) : QTreeWidget(parent) {
  setObjectName("navigation");
  setProperty("themed", true);
  setFixedWidth(200);
  setFrameShape(QFrame::Shape::NoFrame);
  setItemDelegate(new NavigationItemDelegate(this));
  setHeaderHidden(true);
  setIndentation(0);

  viewport()->setMouseTracking(true);

  refresh();

  connect(this, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* current) {
    if (!current) return;

    constexpr auto pageIndexRole = static_cast<int>(NavigationItemDataRole::PageIndex);
    const auto page = current->data(0, pageIndexRole).value<MainWindowPage>();
    emit currentPageChanged(page);
  });

  connect(sync::queue(), &sync::Queue::changed, this, &NavigationWidget::refresh);

  const QList<sync::Service*> services{
      sync::anilist::Service::instance(),
      sync::kitsu::Service::instance(),
      sync::myanimelist::Service::instance(),
  };
  for (auto* service : services) {
    connect(service, &sync::Service::listEntriesFetched, this, &NavigationWidget::refresh);
  }
}

void NavigationWidget::refresh() {
  setUpdatesEnabled(false);
  clear();

  addItem("Now Playing", "home", MainWindowPage::Home);
  addSeparator();
  addItem("Anime List", "list_alt", MainWindowPage::List);
  auto historyItem = addItem("History", "history", MainWindowPage::History);
  setItemData(historyItem, NavigationItemDataRole::Counter, sync::queue()->count());
  addSeparator();
  addItem("Search", "search", MainWindowPage::Search);
  addItem("Library", "folder", MainWindowPage::Library);
  addItem("Torrents", "rss_feed", MainWindowPage::Torrents);

  setUpdatesEnabled(true);
}

void NavigationWidget::mouseMoveEvent(QMouseEvent* event) {
  auto cursor = Qt::CursorShape::ArrowCursor;

  if (const auto item = itemAt(event->pos())) {
    if (!item->isDisabled()) cursor = Qt::CursorShape::PointingHandCursor;
  }

  setCursor(cursor);

  QTreeView::mouseMoveEvent(event);
}

QTreeWidgetItem* NavigationWidget::addItem(const QString& text, const QString& icon,
                                           MainWindowPage page) {
  auto item = new QTreeWidgetItem(this);

  item->setFont(0, [item]() {
    auto font = item->font(0);
    font.setPointSize(10);
    font.setWeight(QFont::Weight::DemiBold);
    return font;
  }());

  item->setIcon(0, theme()->getIcon(icon));
  item->setSizeHint(0, QSize{0, 32});
  item->setText(0, text);

  setItemData(item, NavigationItemDataRole::PageIndex, static_cast<int>(page));

  return item;
}

void NavigationWidget::addSeparator() {
  auto item = new QTreeWidgetItem(this);

  item->setDisabled(true);
  item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
  item->setSizeHint(0, QSize{0, 16});

  setItemData(item, NavigationItemDataRole::IsSeparator, true);
}

void NavigationWidget::setItemData(QTreeWidgetItem* item, NavigationItemDataRole role,
                                   const QVariant& value) {
  item->setData(0, static_cast<int>(role), value);
}

QTreeWidgetItem* NavigationWidget::findItemByPage(MainWindowPage page) const {
  constexpr auto role = static_cast<int>(NavigationItemDataRole::PageIndex);

  for (int i = 0; i < topLevelItemCount(); ++i) {
    auto* item = topLevelItem(i);
    if (item->data(0, role).toInt() == static_cast<int>(page)) return item;
  }

  return nullptr;
}

}  // namespace gui

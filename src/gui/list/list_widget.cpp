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

#include "list_widget.hpp"

#include <QActionGroup>
#include <QDateTime>
#include <QFileDialog>
#include <QListView>
#include <QMenu>
#include <QToolBar>
#include <QToolButton>
#include <format>

#include "base/string.hpp"
#include "gui/common/anime_list_context.hpp"
#include "gui/common/anime_list_view.hpp"
#include "gui/common/anime_list_view_cards.hpp"
#include "gui/list/list_export.hpp"
#include "gui/main/main_window.hpp"
#include "gui/main/navigation_widget.hpp"
#include "gui/main/status_bar_controller.hpp"
#include "gui/models/anime_list_model.hpp"
#include "gui/models/anime_list_proxy_model.hpp"
#include "gui/settings/settings.hpp"
#include "gui/utils/session.hpp"
#include "gui/utils/theme.hpp"
#include "gui/utils/format.hpp"
#include "media/anime_db.hpp"
#include "media/anime_list.hpp"
#include "media/anime_list_utils.hpp"
#include "sync/anilist/anilist.hpp"
#include "sync/kitsu/kitsu.hpp"
#include "sync/list_updates.hpp"
#include "sync/myanimelist/myanimelist.hpp"
#include "sync/queue.hpp"
#include "sync/service.hpp"
#include "taiga/settings_store.hpp"

#include <QAbstractItemView>
#include <QDropEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QShortcut>
#include <QTabBar>

namespace gui {

ListWidget::ListWidget(QWidget* parent)
    : PageWidget(parent),
      model_(new AnimeListModel(this)),
      proxyModel_(new AnimeListProxyModel(this)),
      sortMenu_(new QMenu(this)),
      viewMenu_(new QMenu(this)),
      moreMenu_(new QMenu(this)) {
  proxyModel_->setSecondarySort(session.animeListSecondarySortColumn(),
                                session.animeListSecondarySortOrder());
  proxyModel_->sort(session.animeListSortColumn(), session.animeListSortOrder());

  const auto applySettings = [this] {
    proxyModel_->setNewEpisodesOnTop(gui::settings::listHighlightNewEpisodes() &&
                                     gui::settings::listHighlightedOnTop());
  };
  applySettings();
  taiga::settingsStore()->observe(
      this, {gui::settings::kListHighlightNewEpisodes, gui::settings::kListHighlightedOnTop},
      applySettings);

  initToolbar();
  setViewMode(session.animeListViewMode());

  connect(sortMenu_, &QMenu::aboutToShow, this, &ListWidget::initSortMenu);
  connect(viewMenu_, &QMenu::aboutToShow, this, &ListWidget::initViewMenu);
  connect(moreMenu_, &QMenu::aboutToShow, this, &ListWidget::initMoreMenu);

  initTabs();
}

ListViewMode ListWidget::viewMode() const {
  return viewMode_;
}

void ListWidget::setViewMode(ListViewMode mode) {
  if (listView_) {
    layout()->removeWidget(listView_);
    listView_->deleteLater();
    listView_ = nullptr;
  };
  if (listViewCards_) {
    layout()->removeWidget(listViewCards_);
    listViewCards_->deleteLater();
    listViewCards_ = nullptr;
  };

  viewMode_ = mode;
  for (auto* shortcut : tabShortcuts_) {
    shortcut->setEnabled(mode == ListViewMode::List);
  }

  switch (mode) {
    case ListViewMode::List:
      listView_ = new ListView(this, model_, proxyModel_, AnimeListContext::List);
      layout()->addWidget(listView_);
      listView_->show();
      break;

    case ListViewMode::Cards:
      listViewCards_ = new ListViewCards(this, model_, proxyModel_, AnimeListContext::List);
      layout()->addWidget(listViewCards_);
      listViewCards_->show();
      break;
  }
}

void ListWidget::saveState() {
  session.setAnimeListSortColumn(proxyModel_->sortColumn());
  session.setAnimeListSortOrder(proxyModel_->sortOrder());
  session.setAnimeListSecondarySortColumn(proxyModel_->secondarySortColumn());
  session.setAnimeListSecondarySortOrder(proxyModel_->secondarySortOrder());
  session.setAnimeListViewMode(viewMode_);
}

void ListWidget::initTabs() {
  tabs_ = new QTabBar(this);
  tabs_->setDocumentMode(true);
  tabs_->setDrawBase(false);
  tabs_->setExpanding(false);
  tabs_->setUsesScrollButtons(true);
  tabs_->setAcceptDrops(true);
  tabs_->installEventFilter(this);

  // The first tab shows every status.
  tabs_->setTabData(tabs_->addTab(tr("All")), 0);
  for (const auto status : anime::list::kStatuses) {
    tabs_->setTabData(tabs_->addTab(formatListStatus(status)), static_cast<int>(status));
  }
  toolbarLayout_->insertWidget(0, tabs_);

  connect(tabs_, &QTabBar::currentChanged, this, [this] { applyTab(); });
  connect(tabs_, &QTabBar::tabBarClicked, this, [this] { applyTab(); });
  connect(mainWindow()->searchBox(), &QLineEdit::textChanged, this, [this] {
    if (searchingOnline_) applyTab();
  });

  // Left and right move between tabs, unless a text field or the cards are using them.
  for (const auto& [key, step] : {std::pair{Qt::Key_Left, -1}, std::pair{Qt::Key_Right, 1}}) {
    auto* shortcut = new QShortcut(key, this);
    shortcut->setEnabled(viewMode_ == ListViewMode::List);
    connect(shortcut, &QShortcut::activated, this, [this, step] { stepTab(step); });
    tabShortcuts_.append(shortcut);
  }
  connect(mainWindow()->navigation(), &NavigationWidget::currentListStatusChanged, this,
          [this](anime::list::Status status) {
            for (int i = 0; i < tabs_->count(); ++i) {
              if (tabs_->tabData(i).toInt() == static_cast<int>(status)) tabs_->setCurrentIndex(i);
            }
          });

  connect(sync::queue(), &sync::Queue::changed, this, &ListWidget::refreshTabs);
  for (const auto* service : std::initializer_list<sync::Service*>{sync::anilist::Service::instance(),
                                                             sync::kitsu::Service::instance(),
                                                             sync::myanimelist::Service::instance()}) {
    connect(service, &sync::Service::listEntriesFetched, this, &ListWidget::refreshTabs);
  }
  refreshTabs();
}

void ListWidget::applyTab() {
  searchingOnline_ = false;
  const int status = tabs_->tabData(tabs_->currentIndex()).toInt();
  proxyModel_->setListStatusFilter({.status = status, .anyStatus = !status});
}

void ListWidget::stepTab(int step) {
  tabs_->setCurrentIndex(std::clamp(tabs_->currentIndex() + step, 0, tabs_->count() - 1));

  // Give the list the keyboard, so that up and down move through its rows.
  for (auto* view : findChildren<QAbstractItemView*>()) {
    if (!view->isVisible()) continue;
    view->setFocus(Qt::ShortcutFocusReason);
    break;
  }
}

void ListWidget::searchOnline(const QString& text) {
  searchingOnline_ = true;
  proxyModel_->setListStatusFilter(
      {.status = static_cast<int>(anime::list::Status::NotInList), .anyStatus = false});
  sync::search({.text = text});
}

void ListWidget::refreshTabs() {
  QMap<int, int> counts;
  for (const auto& entry : anime::db()->entries()) {
    counts[static_cast<int>(entry.status)] += 1;
  }
  for (int i = 1; i < tabs_->count(); ++i) {
    const int status = tabs_->tabData(i).toInt();
    tabs_->setTabText(i, u"%1 (%2)"_s.arg(formatListStatus(static_cast<anime::list::Status>(status)))
                             .arg(counts[status]));
  }
}

// Anime can be dragged onto a tab to change its status.
bool ListWidget::eventFilter(QObject* watched, QEvent* event) {
  const auto type = event->type();
  if (watched != tabs_ ||
      (type != QEvent::DragEnter && type != QEvent::DragMove && type != QEvent::Drop)) {
    return PageWidget::eventFilter(watched, event);
  }

  auto* drop = static_cast<QDropEvent*>(event);
  const auto ids = animeIdsFromMimeData(drop->mimeData());
  const int index = tabs_->tabAt(drop->position().toPoint());
  const int status = index < 0 ? 0 : tabs_->tabData(index).toInt();

  if (ids.isEmpty() || (type != QEvent::DragEnter && !status)) {
    drop->ignore();
    return true;
  }

  if (type == QEvent::Drop) {
    for (const int id : ids) {
      const auto* entry = anime::db()->entry(id);
      auto updated = anime::list::isInList(entry) ? *entry : ListEntry{.animeId = id};
      updated.status = static_cast<anime::list::Status>(status);
      sync::saveEntry(updated);
    }
  }
  drop->acceptProposedAction();
  return true;
}

void ListWidget::initToolbar() {
  const auto actionSort = new QAction(theme()->getIcon("sort"), tr("Sort"), this);
  const auto actionView = new QAction(theme()->getIcon("grid_view"), tr("View"), this);
  const auto actionMore = new QAction(theme()->getIcon("more_horiz"), tr("More"), this);

  toolbar_->addAction(actionSort);
  toolbar_->addAction(actionView);
  toolbar_->addAction(actionMore);

  const auto sortButton = static_cast<QToolButton*>(toolbar_->widgetForAction(actionSort));
  sortButton->setPopupMode(QToolButton::InstantPopup);
  sortButton->setMenu(sortMenu_);

  const auto viewButton = static_cast<QToolButton*>(toolbar_->widgetForAction(actionView));
  viewButton->setPopupMode(QToolButton::InstantPopup);
  viewButton->setMenu(viewMenu_);

  const auto moreButton = static_cast<QToolButton*>(toolbar_->widgetForAction(actionMore));
  moreButton->setPopupMode(QToolButton::InstantPopup);
  moreButton->setMenu(moreMenu_);
}

void ListWidget::initSortMenu() {
  using Qt::SortOrder::AscendingOrder;
  using Qt::SortOrder::DescendingOrder;

  static const QList<QPair<AnimeListModel::Column, Qt::SortOrder>> items{
      {AnimeListModel::ColumnTitle, AscendingOrder},
      {AnimeListModel::ColumnProgress, DescendingOrder},
      {AnimeListModel::ColumnDuration, DescendingOrder},
      {AnimeListModel::ColumnRewatches, DescendingOrder},
      {AnimeListModel::ColumnScore, DescendingOrder},
      {AnimeListModel::ColumnAverage, DescendingOrder},
      {AnimeListModel::ColumnType, AscendingOrder},
      {AnimeListModel::ColumnSeason, DescendingOrder},
      {AnimeListModel::ColumnStarted, DescendingOrder},
      {AnimeListModel::ColumnCompleted, DescendingOrder},
      {AnimeListModel::ColumnLastUpdated, DescendingOrder},
      {AnimeListModel::ColumnNotes, AscendingOrder},
  };

  const auto actionGroup = new QActionGroup(this);

  sortMenu_->clear();

  for (const auto& [column, order] : items) {
    const auto headerData =
        model_->headerData(column, Qt::Orientation::Horizontal, Qt::DisplayRole);

    const auto action = sortMenu_->addAction(headerData.toString(), this, [this, column, order]() {
      if (listView_) {
        // Sorting the proxy model doesn't update the sort indicator on the header.
        listView_->sortByColumn(column, order);
      } else {
        proxyModel_->sort(column, order);
      }
    });

    action->setCheckable(true);
    action->setChecked(column == proxyModel_->sortColumn());
    actionGroup->addAction(action);
  }
}

void ListWidget::initViewMenu() {
  static const QList<QPair<QString, ListViewMode>> items{
      {"List", ListViewMode::List},
      {"Cards", ListViewMode::Cards},
  };

  const auto actionGroup = new QActionGroup(this);

  viewMenu_->clear();

  for (const auto& [text, mode] : items) {
    const auto action = viewMenu_->addAction(text, this, [this, mode]() { setViewMode(mode); });
    action->setCheckable(true);
    action->setChecked(mode == viewMode_);
    actionGroup->addAction(action);
  }
}

void ListWidget::initMoreMenu() {
  moreMenu_->clear();

  static constexpr auto exportAs = [](QWidget* parent, const QString& extension,
                                      auto exportFunction) {
    const auto directory = QFileDialog::getExistingDirectory(
        parent, tr("Select Export Location"), {},
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks | QFileDialog::ReadOnly);

    if (directory.isEmpty()) return;

    const auto timestamp = QDateTime::currentSecsSinceEpoch();
    const auto path = u"%1/animelist_%2.%3"_s.arg(directory).arg(timestamp).arg(extension);
    const auto success = exportFunction(path.toStdString());

    mainWindow()->statusBarController()->showMessage({
        .source = StatusBarController::Source::Export,
        .text = success ? tr("Exported list to %1.").arg(path)
                        : tr("Could not export list to %1.").arg(path),
        .spin = false,
    });
  };

  moreMenu_->addAction(tr("Export as Markdown..."), this,
                       [this]() { exportAs(this, "md", &exportAsMarkdown); });

  moreMenu_->addAction(tr("Export as XML..."), this,
                       [this]() { exportAs(this, "xml", &exportAsXml); });
}

}  // namespace gui

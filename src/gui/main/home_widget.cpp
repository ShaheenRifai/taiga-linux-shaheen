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

#include "home_widget.hpp"

#include <QDateTime>
#include <QKeyEvent>
#include <QScrollBar>
#include <QSet>
#include <QTextBrowser>
#include <QVBoxLayout>

#include "gui/library/library_actions.hpp"
#include "gui/main/main_window.hpp"
#include "gui/main/navigation_widget.hpp"
#include "media/anime.hpp"
#include "media/anime_db.hpp"
#include "media/anime_history.hpp"
#include "media/anime_list.hpp"
#include "media/anime_utils.hpp"
#include "sync/queue.hpp"
#include "track/library.hpp"

using namespace Qt::StringLiterals;

namespace gui {

HomeWidget::HomeWidget(QWidget* parent) : PageWidget(parent), view_(new QTextBrowser(this)) {
  view_->setFrameShape(QFrame::NoFrame);
  view_->setStyleSheet(u"QTextBrowser { background: transparent; font-size: 11pt; }"_s);
  view_->document()->setDocumentMargin(24);
  view_->setOpenLinks(false);
  // The keyboard stays on the sidebar until Tab is pressed.
  // Themes outline a focused text view, so the page takes the keyboard in its place.
  view_->setFocusPolicy(Qt::NoFocus);
  view_->viewport()->setFocusPolicy(Qt::NoFocus);
  setFocusPolicy(Qt::StrongFocus);
  installEventFilter(this);
  mainWindow()->navigation()->installEventFilter(this);
  layout()->addWidget(view_);
  static_cast<QVBoxLayout*>(layout())->setStretchFactor(view_, 1);
  toolbar_->hide();

  connect(view_, &QTextBrowser::anchorClicked, this, [](const QUrl& url) {
    const auto parts = url.toString().split(u'-');
    if (parts.size() == 2) playEpisode(parts[0].toInt(), parts[1].toInt());
  });
  connect(anime::history(), &anime::History::changed, this, [this] { refresh(); });
  connect(sync::queue(), &sync::Queue::changed, this, [this] { refresh(); });
  connect(track::library(), &track::Library::animeChanged, this, [this] { refresh(); });
  connect(track::library(), &track::Library::scanFinished, this, [this] { refresh(); });
}

void HomeWidget::showEvent(QShowEvent* event) {
  PageWidget::showEvent(event);
  selected_ = -1;
  refresh();
}

// Tab moves between the sidebar and the page. Up and down pick an entry, and Enter plays it.
bool HomeWidget::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() != QEvent::KeyPress) return PageWidget::eventFilter(watched, event);

  const int key = static_cast<QKeyEvent*>(event)->key();
  const bool isTab = key == Qt::Key_Tab || key == Qt::Key_Backtab;

  if (watched == mainWindow()->navigation()) {
    if (!isTab || !isVisible()) return PageWidget::eventFilter(watched, event);
    setFocus(Qt::TabFocusReason);
    if (selected_ < 0 && !episodes_.isEmpty()) {
      selected_ = 0;
      refresh();
    }
    return true;
  }

  if (watched != this) return PageWidget::eventFilter(watched, event);

  if (isTab) {
    mainWindow()->navigation()->setFocus(Qt::TabFocusReason);
    return true;
  }

  if ((key == Qt::Key_Up || key == Qt::Key_Down) && !episodes_.isEmpty()) {
    const int step = key == Qt::Key_Down ? 1 : -1;
    selected_ = std::clamp<int>(selected_ + step, 0, episodes_.size() - 1);
    refresh();
    return true;
  }

  if ((key == Qt::Key_Return || key == Qt::Key_Enter) && selected_ >= 0 &&
      selected_ < episodes_.size()) {
    playEpisode(episodes_[selected_].first, episodes_[selected_].second);
    return true;
  }

  return PageWidget::eventFilter(watched, event);
}

void HomeWidget::refresh() {
  if (!isVisible()) return;

  // Anime being watched whose next episode is in the library
  QSet<int> available;
  for (const auto& entry : anime::db()->entries()) {
    if (entry.status != anime::list::Status::Watching) continue;
    if (track::library()->isNextEpisodeAvailable(entry.animeId)) available.insert(entry.animeId);
  }

  // Most recently watched first
  auto history = anime::history()->items();
  std::ranges::sort(history, std::ranges::greater{}, &anime::HistoryItem::time);

  QList<int> ids;
  for (const auto& item : history) {
    if (available.contains(item.animeId) && !ids.contains(item.animeId))
      ids.push_back(item.animeId);
  }
  for (const int id : available) {
    if (!ids.contains(id)) ids.push_back(id);
  }

  QString text = u"<h2>Now Playing</h2>"_s;
  QString selectedText;
  episodes_.clear();

  if (!ids.isEmpty()) {
    text += u"<p>Continue Watching:</p><ul>"_s;
    for (const int id : ids) {
      const auto* item = anime::db()->item(id);
      const auto* entry = anime::db()->entry(id);
      if (!item || !entry) continue;
      const int next = entry->watchedEpisodes + 1;
      const auto title = QString::fromStdString(anime::preferredTitle(*item));
      const auto label = u"%1 #%2"_s.arg(title, QString::number(next));
      auto style = QString{};
      if (episodes_.size() == selected_) {
        selectedText = label;
        style = u" style=\"background-color:%1; color:%2\""_s.arg(
            palette().highlight().color().name(), palette().highlightedText().color().name());
      }
      episodes_.push_back({id, next});
      text += u"<li><a href=\"%1-%2\"%3>%4</a></li>"_s.arg(
          QString::number(id), QString::number(next), style, label.toHtmlEscaped());
    }
    text += u"</ul>"_s;
  }

  const auto weekAgo = QDateTime::currentSecsSinceEpoch() - qint64{7} * 24 * 60 * 60;
  const auto watched =
      std::ranges::count_if(history, [weekAgo](const auto& item) { return item.time >= weekAgo; });
  text += u"<p>You've watched %1 episodes last week.</p>"_s.arg(watched);

  text += available.isEmpty()
              ? u"<p>There are no new episodes available in library folders.</p>"_s
              : u"<p>There are at least %1 new episodes available in library folders.</p>"_s.arg(
                    available.size());

  const int scrolled = view_->verticalScrollBar()->value();
  view_->setHtml(text);
  view_->verticalScrollBar()->setValue(scrolled);

  // Keep the highlighted entry on screen.
  if (!selectedText.isEmpty()) {
    auto cursor = view_->document()->find(selectedText);
    cursor.clearSelection();
    view_->setTextCursor(cursor);
    view_->ensureCursorVisible();
    if (selected_ == 0) view_->verticalScrollBar()->setValue(0);  // show the heading too
  }
}

}  // namespace gui

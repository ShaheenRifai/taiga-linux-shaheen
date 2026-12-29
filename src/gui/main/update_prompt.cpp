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

#include "update_prompt.hpp"

#include <QMessageBox>
#include <optional>

#include "base/string.hpp"
#include "media/anime_db.hpp"
#include "media/anime_utils.hpp"
#include "track/episode.hpp"
#include "track/media.hpp"
#include "track/update_session.hpp"

namespace gui {

UpdatePrompt::UpdatePrompt(QObject* parent) : QObject(parent) {
  const auto* session = track::updateSession();
  connect(session, &track::UpdateSession::closedUnconfirmed, this, &UpdatePrompt::add);
  // No need to ask anymore once the episode is marked as watched some other way.
  connect(session, &track::UpdateSession::listUpdated, this, &UpdatePrompt::discard);

  // The session handles this signal first, so the question about the closed media is already here.
  connect(track::media::detection(), &track::media::Detection::currentEpisodeChanged, this,
          [this](const std::optional<track::Episode>& episode) {
            if (!episode) show();
          });
}

UpdatePrompt::~UpdatePrompt() {
  for (const auto& question : questions_) {
    delete question.box;
  }
}

void UpdatePrompt::add(const track::UpdateState& state) {
  const auto it = questions_.constFind(state.animeId);
  if (it != questions_.cend()) {
    if (it->state.episode >= state.episode) return;
    if (it->box) it->box->deleteLater();
  }
  questions_.insert(state.animeId, {.state = state, .box = nullptr});
}

void UpdatePrompt::show() {
  for (auto& [state, box] : questions_) {
    if (box) continue;

    const auto* item = anime::db()->item(state.animeId);
    if (!item) continue;

    const auto title = QString::fromStdString(anime::preferredTitle(*item));
    const auto text = state.reason == track::UpdateDecision::Reason::SkipsAhead
                          ? tr("%1: episode %2 is ahead of your progress (%3). Update anyway?")
                                .arg(title)
                                .arg(state.episode)
                                .arg(state.previousEpisode)
                          : tr("%1: do you want to update your list to episode %2?")
                                .arg(title)
                                .arg(state.episode);

    // No parent, so that it's shown even while the main window is in the tray.
    box = new QMessageBox{QMessageBox::Question, tr("Confirm list update"), text,
                          QMessageBox::Yes | QMessageBox::No};
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_QuitOnClose, false);
    box->setWindowFlag(Qt::WindowStaysOnTopHint);

    connect(box, &QMessageBox::finished, this, [this, question = state](const int result) {
      if (const auto answered = questions_.take(question.animeId); answered.box) {
        answered.box->deleteLater();
      }
      auto* session = track::updateSession();
      const auto& current = session->state();
      if (result == QMessageBox::Yes) {
        session->confirm(question);
      } else if (current.animeId == question.animeId && current.episode == question.episode) {
        session->cancel();
      }
    });

    box->show();
    box->raise();
    box->activateWindow();
  }
}

void UpdatePrompt::discard(const track::UpdateState& update) {
  const auto it = questions_.constFind(update.animeId);
  if (it == questions_.cend() || it->state.episode > update.episode) return;
  if (it->box) it->box->deleteLater();
  questions_.erase(it);
}

}  // namespace gui

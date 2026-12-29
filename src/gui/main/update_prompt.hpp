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

#pragma once

#include <QMap>
#include <QObject>
#include <QPointer>

#include "track/update_state.hpp"

class QMessageBox;

namespace gui {

// Asks about list updates that were left unconfirmed when their media was closed. A new window
// takes the focus from a media player, so questions wait until nothing is playing. There's one
// question for each anime, about the latest episode.
class UpdatePrompt final : public QObject {
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(UpdatePrompt)

public:
  explicit UpdatePrompt(QObject* parent);
  ~UpdatePrompt() override;

private:
  struct Question {
    track::UpdateState state;
    QPointer<QMessageBox> box;  // null until it's shown
  };

  void add(const track::UpdateState& state);
  void show();
  void discard(const track::UpdateState& update);

  QMap<int, Question> questions_;  // by anime ID
};

}  // namespace gui

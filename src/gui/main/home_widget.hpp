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

#include "gui/common/page_widget.hpp"

class QTextBrowser;

namespace gui {

// The "Now Playing" page, shown when nothing in particular is selected.
class HomeWidget final : public PageWidget {
public:
  explicit HomeWidget(QWidget* parent);

protected:
  void showEvent(QShowEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void refresh();

  QTextBrowser* view_ = nullptr;
  QList<std::pair<int, int>> episodes_;  // anime ID and next episode, as listed
  int selected_ = -1;
};

}  // namespace gui

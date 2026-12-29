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

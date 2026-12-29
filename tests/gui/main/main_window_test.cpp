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

#include "gui/main/main_window.hpp"

#include <QComboBox>
#include <QLineEdit>
#include <QListView>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <algorithm>

#include "app/application.hpp"
#include "gui/common/anime_list_view_cards.hpp"
#include "gui/list/list_widget.hpp"
#include "gui/search/search_widget.hpp"
#include "media/anime.hpp"
#include "media/anime_db.hpp"
#include "media/anime_list.hpp"
#include "taiga/network.hpp"
#include "track/media.hpp"
#include "track/settings.hpp"
#include "track/update_session.hpp"
#include "utils/data_folder.hpp"
#include "utils/fake_network.hpp"

using namespace Qt::Literals::StringLiterals;

class MainWindowTest : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    window_ = app::get()->mainWindow();
    QVERIFY(window_);
    for (int id = 1; id <= 5; ++id) {
      anime::db()->updateItem(
          Anime{.id = id, .episodeCount = 12, .titles = {.romaji = std::format("Title {}", id)}});
      anime::db()->updateEntry(ListEntry{.animeId = id, .status = anime::list::Status::Watching});
    }
    window_->resize(1200, 800);
    window_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(window_));
  }

  void arrowKeysMoveBetweenCards() {
    window_->navigateTo(gui::MainWindowPage::List);
    auto* list = window_->findChild<gui::ListWidget*>();
    QVERIFY(list);
    list->setViewMode(gui::ListViewMode::Cards);

    auto* cards = list->findChild<gui::ListViewCards*>();
    QVERIFY(cards);
    QTRY_COMPARE(cards->model()->rowCount(), 5);
    cards->setFocus();
    cards->setCurrentIndex(cards->model()->index(0, 0));

    QTest::keyClick(cards, Qt::Key_Right);
    QCOMPARE(cards->currentIndex().row(), 1);
    QTest::keyClick(cards, Qt::Key_Left);
    QCOMPARE(cards->currentIndex().row(), 0);
  }

  void clearedSeasonStaysClearedWhenShownAgain() {
    window_->navigateTo(gui::MainWindowPage::Search);
    auto* year = filter(u"Year"_s);
    auto* season = filter(u"Season"_s);
    QVERIFY(year);
    QVERIFY(season);
    QVERIFY(year->currentIndex() >= 0);
    QVERIFY(season->currentIndex() >= 0);

    year->setCurrentIndex(-1);
    season->setCurrentIndex(-1);
    window_->searchBox()->setText(u"Title"_s);

    window_->hide();
    window_->show();
    QCOMPARE(year->currentIndex(), -1);
    QCOMPARE(season->currentIndex(), -1);
    QCOMPARE(window_->searchBox()->text(), u"Title"_s);

    // Coming back from another page starts from the current season.
    window_->navigateTo(gui::MainWindowPage::List);
    window_->navigateTo(gui::MainWindowPage::Search);
    QVERIFY(year->currentIndex() >= 0);
    QVERIFY(season->currentIndex() >= 0);
  }

  void updateQuestionsWaitForPlaybackToEnd() {
    const auto close = [](const int animeId, const int episode) {
      emit track::updateSession() -> closedUnconfirmed({
          .phase = track::UpdateState::Phase::Confirming,
          .animeId = animeId,
          .episode = episode,
      });
    };

    // A playlist: nothing is shown over the player.
    close(1, 1);
    close(1, 2);
    close(2, 1);
    QCOMPARE(questions().size(), 0);

    // One question for each anime, about its latest episode
    emit track::media::detection() -> currentEpisodeChanged(std::nullopt);
    QCOMPARE(questions().size(), 2);

    // The same episode isn't asked about again.
    close(1, 2);
    emit track::media::detection() -> currentEpisodeChanged(std::nullopt);
    QCOMPARE(questions().size(), 2);

    // A question is dropped once the list is updated some other way.
    emit track::updateSession() -> listUpdated({.animeId = 2, .episode = 1});
    QTRY_COMPARE(questions().size(), 1);

    questions().first()->button(QMessageBox::Yes)->click();
    QTRY_COMPARE(questions().size(), 0);
    QCOMPARE(anime::db()->entry(1)->watchedEpisodes, 2);
    QCOMPARE(anime::db()->entry(2)->watchedEpisodes, 0);
  }

private:
  static QList<QMessageBox*> questions() {
    QList<QMessageBox*> boxes;
    for (auto* widget : QApplication::topLevelWidgets()) {
      if (auto* box = qobject_cast<QMessageBox*>(widget)) boxes.append(box);
    }
    return boxes;
  }

  QComboBox* filter(const QString& name) const {
    const auto* page = window_->findChild<gui::SearchWidget*>();
    if (!page) return nullptr;
    const auto combos = page->findChildren<QComboBox*>();
    const auto it = std::ranges::find(combos, name, &QComboBox::placeholderText);
    return it != combos.end() ? *it : nullptr;
  }

  gui::MainWindow* window_ = nullptr;
};

// The window needs the whole application, which runs with its own folders and without a network or
// D-Bus, so that it can't reach the user's data, media players or another instance.
int main(int argc, char* argv[]) {
  const QTemporaryDir home;
  if (!home.isValid()) return 1;
  for (const auto* name : {"HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME",
                           "XDG_RUNTIME_DIR", "XDG_STATE_HOME"}) {
    qputenv(name, home.path().toUtf8());
  }
  qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");

  const test::DataFolder dataFolder;
  if (!dataFolder.isValid()) return 1;

  int appArgc = 1;  // the other arguments are for the test
  app::Application application{appArgc, argv};
  test::FakeNetwork network;
  taiga::setNetwork(&network);
  track::settings::setDetectionEnabled(false);

  QTimer::singleShot(0, &application, [&] {
    MainWindowTest test;
    QCoreApplication::exit(QTest::qExec(&test, argc, argv));
  });
  return application.run();
}

#include "main_window_test.moc"

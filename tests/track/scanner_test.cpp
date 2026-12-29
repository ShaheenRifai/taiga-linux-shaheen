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

#include "track/scanner.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "media/anime.hpp"
#include "media/anime_db.hpp"
#include "track/settings.hpp"
#include "utils/data_folder.hpp"

using namespace Qt::Literals::StringLiterals;

class ScannerTest : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    QVERIFY(dataFolder_.isValid());
    QVERIFY(library_.isValid());

    anime::db()->init();
    anime::db()->updateItem(Anime{.id = 1, .episodeCount = 12, .titles = {.romaji = "Title"}});
    anime::db()->updateItem(Anime{.id = 2, .episodeCount = 12, .titles = {.romaji = "Other"}});

    for (const auto& path : {
             u"Title/[Group] Title - 01-02 [1080p].mkv"_s,
             u"Title/[Group] Title - 03 [1080p].mkv"_s,
             u"Title/[Group] Title - 04 [1080p].ass"_s,
             u"Downloads/Other - 03.mkv"_s,
         }) {
      QVERIFY(createFile(path));
    }
  }

  void findEpisode_data() {
    QTest::addColumn<int>("animeId");
    QTest::addColumn<int>("number");
    QTest::addColumn<QString>("path");

    QTest::newRow("episode") << 1 << 3 << u"Title/[Group] Title - 03 [1080p].mkv"_s;
    QTest::newRow("within range") << 1 << 2 << u"Title/[Group] Title - 01-02 [1080p].mkv"_s;
    QTest::newRow("other anime") << 2 << 3 << u"Downloads/Other - 03.mkv"_s;
    QTest::newRow("not a video") << 1 << 4 << QString{};
    QTest::newRow("missing") << 1 << 5 << QString{};
    QTest::newRow("unknown anime") << 3 << 1 << QString{};
  }

  void findEpisode() {
    QFETCH(const int, animeId);
    QFETCH(const int, number);
    QFETCH(const QString, path);

    const auto found = track::findEpisode(library_.path(), animeId, number);
    QCOMPARE(found.value_or(QString{}), path.isEmpty() ? QString{} : library_.filePath(path));
  }

  void findFolder() {
    QCOMPARE(track::findFolder(library_.path(), 1), library_.filePath(u"Title"_s));
    QCOMPARE(track::findFolder(library_.path(), 2), std::nullopt);
  }

  void laterSeasonsAndMovies() {
    anime::db()->updateItem(
        Anime{.id = 10, .episodeCount = 12, .titles = {.romaji = "Seihantai na Kimi to Boku"}});
    anime::db()->updateItem(Anime{.id = 11,
                                  .episodeCount = 12,
                                  .titles = {.romaji = "Seihantai na Kimi to Boku 2nd Season"}});
    anime::db()->updateItem(
        Anime{.id = 12,
              .episodeCount = 1,
              .titles = {.romaji = "Shibou Yuugi de Meshi wo Kuu. 44: CLOUDY BEACH"}});

    QTemporaryDir dir;
    for (const auto& name : {u"[G] Seihantai na Kimi to Boku S2 - 01.mkv"_s,
                             u"[G] Shibou Yuugi de Meshi wo Kuu - 44 - CLOUDY BEACH.mkv"_s}) {
      QFile file{dir.filePath(name)};
      QVERIFY(file.open(QIODevice::WriteOnly));
    }

    QVERIFY(track::findEpisode(dir.path(), 11, 1).has_value());
    QVERIFY(!track::findEpisode(dir.path(), 10, 1).has_value());

    QTemporaryDir movie;
    QFile file{movie.filePath(
        u"[Erai-raws] Shibou Yuugi de Meshi wo Kuu - 44-Cloudy Beach [1080p NF WEBRip HEVC AAC][MultiSub][8FE48A70].mkv"_s)};
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(track::findEpisode(movie.path(), 12, 1).has_value());
    QVERIFY(!track::findEpisode(movie.path(), 12, 2).has_value());
  }

  void missingNumberWithUnknownEpisodeCount() {
    anime::db()->updateItem(Anime{.id = 40, .titles = {.romaji = "Ongoing Show"}});

    const QTemporaryDir dir;
    QFile file{dir.filePath(u"[G] Ongoing Show [1080p].mkv"_s)};
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(!track::findEpisode(dir.path(), 40, 1).has_value());
  }

  void audioTagInName() {
    anime::db()->updateItem(
        Anime{.id = 20, .episodeCount = 47, .titles = {.romaji = "Patlabor ON TELEVISION"}});

    QTemporaryDir dir;
    QFile file{dir.filePath(
        u"Patlabor ON TELEVISION - 01 (BDRip 1440x1080p x265 HEVC FLACx2 2.0x2)(Dual Audio)[sxales].mkv"_s)};
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(track::findEpisode(dir.path(), 20, 1).has_value());
    QVERIFY(!track::findEpisode(dir.path(), 20, 2).has_value());
  }

  void shortNameWithSeason() {
    anime::db()->updateItem(Anime{
        .id = 30,
        .episodeCount = 25,
        .titles = {.romaji = "Re:Zero kara Hajimeru Isekai Seikatsu", .synonyms = {"ReZero"}}});
    anime::db()->updateItem(
        Anime{.id = 31,
              .episodeCount = 19,
              .titles = {.romaji = "Re:Zero kara Hajimeru Isekai Seikatsu 4th Season"}});

    QTemporaryDir dir;
    QFile file{dir.filePath(u"[G] Re Zero S04E06 [1080p].mkv"_s)};
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(track::findEpisode(dir.path(), 31, 6).has_value());
    QVERIFY(!track::findEpisode(dir.path(), 30, 6).has_value());
  }

  void isInsideLibraryFolders_data() {
    QTest::addColumn<QString>("path");
    QTest::addColumn<bool>("inside");

    QTest::newRow("inside") << u"C:/Anime/Title/01.mkv"_s << true;
    QTest::newRow("case") << u"c:/anime/Title/01.mkv"_s << true;
#ifdef Q_OS_WINDOWS
    // Elsewhere, a backslash is part of the file name
    QTest::newRow("backslashes") << u"C:\\Anime\\01.mkv"_s << true;
#endif
    QTest::newRow("second folder") << u"D:/Videos/01.mkv"_s << true;
    QTest::newRow("folder itself") << u"C:/Anime"_s << false;
    QTest::newRow("similar name") << u"C:/Anime2/01.mkv"_s << false;
    QTest::newRow("outside") << u"C:/Downloads/01.mkv"_s << false;
  }

  void isInsideLibraryFolders() {
    QFETCH(const QString, path);
    QFETCH(const bool, inside);

    track::settings::setLibraryFolders({"C:/Anime", "D:/Videos/"});
    QCOMPARE(track::isInsideLibraryFolders(path), inside);
  }

  void isInsideNoLibraryFolders() {
    track::settings::setLibraryFolders({});
    QVERIFY(!track::isInsideLibraryFolders(u"C:/Anime/01.mkv"_s));
  }

private:
  bool createFile(const QString& path) const {
    const auto filePath = library_.filePath(path);
    if (!QDir{}.mkpath(QFileInfo{filePath}.path())) return false;
    QFile file{filePath};
    return file.open(QIODevice::WriteOnly);
  }

  test::DataFolder dataFolder_;
  QTemporaryDir library_;
};

QTEST_GUILESS_MAIN(ScannerTest)
#include "scanner_test.moc"

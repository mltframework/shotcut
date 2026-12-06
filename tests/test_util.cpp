/*
 * Copyright (c) 2026 Meltytech, LLC
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "util.h"

#include <QtTest/QtTest>

class TestUtil : public QObject
{
    Q_OBJECT

private slots:
    void removeQueryString_data()
    {
        QTest::addColumn<QString>("resource");
        QTest::addColumn<QString>("path");

        QTest::newRow("plain") << QStringLiteral("clip.mp4") << QStringLiteral("clip.mp4");
        QTest::newRow("escaped query")
            << QStringLiteral("clip.mp4\\?hwaccel=none") << QStringLiteral("clip.mp4");
        QTest::newRow("encoded query")
            << QStringLiteral("clip.mp4%5C?hwaccel=none") << QStringLiteral("clip.mp4");
        QTest::newRow("escaped wins over encoded value")
            << QStringLiteral("clip.mp4\\?hwaccel=%5C?none") << QStringLiteral("clip.mp4");
        QTest::newRow("delimiter at start")
            << QStringLiteral("\\?hwaccel=none") << QStringLiteral("\\?hwaccel=none");
        QTest::newRow("extended path") << QStringLiteral("\\\\?\\Z:\\videos\\clip.mp4")
                                       << QStringLiteral("\\\\?\\Z:\\videos\\clip.mp4");
        QTest::newRow("extended path query")
            << QStringLiteral("\\\\?\\Z:\\videos\\clip.mp4\\?hwaccel=none")
            << QStringLiteral("\\\\?\\Z:\\videos\\clip.mp4");
        QTest::newRow("extended path encoded query")
            << QStringLiteral("\\\\?\\Z:\\videos\\clip.mp4%5C?hwaccel=none")
            << QStringLiteral("\\\\?\\Z:\\videos\\clip.mp4");
    }

    void removeQueryString()
    {
        QFETCH(QString, resource);
        QFETCH(QString, path);
        QCOMPARE(Util::removeQueryString(resource), path);
    }

    void baseNameTrimsQueryBeforeFileName()
    {
        const QString resource = QStringLiteral(
            "Z:/unsorted/videos/gopro/2023-08/GX010530.MP4\\?hwaccel=none");
        QCOMPARE(Util::baseName(resource, true), QStringLiteral("GX010530.MP4"));
        QCOMPARE(Util::baseName(QStringLiteral("/videos/GX010530.MP4\\?hwaccel=none"), true),
                 QStringLiteral("GX010530.MP4"));
        QCOMPARE(Util::baseName(QStringLiteral("GX010530.MP4\\?hwaccel=none"), true),
                 QStringLiteral("GX010530.MP4"));
        // Without trimming, the query stays on a relative name. An absolute
        // Windows path still splits on the backslash inside "\?".
        QCOMPARE(Util::baseName(QStringLiteral("GX010530.MP4\\?hwaccel=none"), false),
                 QStringLiteral("GX010530.MP4\\?hwaccel=none"));
#if defined(Q_OS_WIN)
        QCOMPARE(Util::baseName(resource, false), QStringLiteral("?hwaccel=none"));
        QCOMPARE(Util::baseName(QStringLiteral("Z:\\videos\\GX010530.MP4\\?hwaccel=none"), true),
                 QStringLiteral("GX010530.MP4"));
#else
        QCOMPARE(Util::baseName(resource, false), QStringLiteral("GX010530.MP4\\?hwaccel=none"));
#endif
    }

    void softwareDecodeResource_data()
    {
        QTest::addColumn<QString>("resource");
        QTest::addColumn<QString>("decoded");

        QTest::newRow("empty") << QString() << QString();
        QTest::newRow("plain file")
            << QStringLiteral("clip.mp4") << QStringLiteral("clip.mp4\\?hwaccel=none");
        QTest::newRow("question mark in name")
            << QStringLiteral("clip?.mp4") << QStringLiteral("clip?.mp4\\?hwaccel=none");
        QTest::newRow("existing escaped query")
            << QStringLiteral("clip.mp4\\?audio_index=1")
            << QStringLiteral("clip.mp4\\?audio_index=1&hwaccel=none");
        QTest::newRow("existing encoded query")
            << QStringLiteral("clip.mp4%5C?audio_index=1")
            << QStringLiteral("clip.mp4%5C?audio_index=1&hwaccel=none");
        QTest::newRow("already set") << QStringLiteral("clip.mp4\\?hwaccel=vaapi")
                                     << QStringLiteral("clip.mp4\\?hwaccel=vaapi");
        QTest::newRow("extended path")
            << QStringLiteral("\\\\?\\C:\\videos\\clip.mp4")
            << QStringLiteral("\\\\?\\C:\\videos\\clip.mp4\\?hwaccel=none");
        QTest::newRow("extended path query")
            << QStringLiteral("\\\\?\\C:\\videos\\clip.mp4\\?audio_index=1")
            << QStringLiteral("\\\\?\\C:\\videos\\clip.mp4\\?audio_index=1&hwaccel=none");
        QTest::newRow("drive letter") << QStringLiteral("C:/videos/clip.mp4")
                                      << QStringLiteral("C:/videos/clip.mp4\\?hwaccel=none");
        QTest::newRow("format prefix") << QStringLiteral("avformat:clip.mp4")
                                       << QStringLiteral("avformat:clip.mp4?hwaccel=none");
        QTest::newRow("format prefix query")
            << QStringLiteral("avformat:clip.mp4?audio_index=1")
            << QStringLiteral("avformat:clip.mp4?audio_index=1&hwaccel=none");
        QTest::newRow("format prefix escaped question")
            << QStringLiteral("timewarp:C:/file.mp4\\?foo=1")
            << QStringLiteral("timewarp:C:/file.mp4\\?foo=1?hwaccel=none");
    }

    void softwareDecodeResource()
    {
        QFETCH(QString, resource);
        QFETCH(QString, decoded);
        QCOMPARE(Util::softwareDecodeResource(resource), decoded);
    }
};

QTEST_APPLESS_MAIN(TestUtil)
#include "test_util.moc"

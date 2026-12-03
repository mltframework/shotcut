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

#include "qmltypes/qmlapplication.h"
#include "settings.h"

#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

// settings.cpp references this for an unrelated path. The hardware-decoder
// tests never call it. A stub keeps the test from linking the whole UI.
QDir QmlApplication::dataDir()
{
    return QDir();
}

class TestHardwareDecoderSettings : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        ShotcutSettings::setAppDataForSession(m_dir.path());
    }

    void linearVulkanChoicesStaySeparate()
    {
        const QString iniPath = m_dir.filePath(QStringLiteral("shotcut.ini"));
        const QString previewKey = QStringLiteral("player/previewHardwareDecoder");
        const QString encodeKey = QStringLiteral("encode/hardwareDecoder");
        const QString previewVulkanKey = QStringLiteral("player/vulkanPreviewHardwareDecoder");
        const QString encodeVulkanKey = QStringLiteral("encode/vulkanHardwareDecoder");

        QCOMPARE(Settings.processingMode(), ShotcutSettings::Native8Cpu);
        QCOMPARE(Settings.playerPreviewHardwareDecoder(), true);
        QVERIFY(!Settings.playerPreviewHardwareDecoderIsSet());
        QCOMPARE(Settings.encodeHardwareDecoder(), false);

        // Unset LinearVulkan values turn on at the first entry, and the
        // never-written other-mode keys stay absent.
        Settings.setProcessingMode(ShotcutSettings::LinearVulkan);
        QCOMPARE(Settings.playerPreviewHardwareDecoder(), true);
        QCOMPARE(Settings.encodeHardwareDecoder(), true);
        Settings.sync();
        {
            QSettings stored(iniPath, QSettings::IniFormat);
            QVERIFY(!stored.contains(previewKey));
            QVERIFY(!stored.contains(encodeKey));
            QCOMPARE(stored.value(previewVulkanKey).toBool(), true);
            QCOMPARE(stored.value(encodeVulkanKey).toBool(), true);
            QVERIFY(!stored.contains(QStringLiteral("player/hardwareDecoderNonVulkanCaptured")));
            QVERIFY(!stored.contains(QStringLiteral("player/previewHardwareDecoderNonVulkan")));
            QVERIFY(!stored.contains(QStringLiteral("encode/hardwareDecoderNonVulkan")));
        }

        Settings.setProcessingMode(ShotcutSettings::Native8Cpu);
        QCOMPARE(Settings.playerPreviewHardwareDecoder(), true);
        QVERIFY(!Settings.playerPreviewHardwareDecoderIsSet());
        QCOMPARE(Settings.encodeHardwareDecoder(), false);
        Settings.sync();
        {
            QSettings stored(iniPath, QSettings::IniFormat);
            QVERIFY(!stored.contains(previewKey));
            QVERIFY(!stored.contains(encodeKey));
        }

        // Explicit other-mode values are unchanged by entering LinearVulkan.
        Settings.setPlayerPreviewHardwareDecoder(false);
        Settings.setEncodeHardwareDecoder(true);
        Settings.setProcessingMode(ShotcutSettings::LinearVulkan);
        QCOMPARE(Settings.playerPreviewHardwareDecoder(), true);
        QCOMPARE(Settings.encodeHardwareDecoder(), true);
        Settings.sync();
        {
            QSettings stored(iniPath, QSettings::IniFormat);
            QCOMPARE(stored.value(previewKey).toBool(), false);
            QCOMPARE(stored.value(encodeKey).toBool(), true);
        }

        // A change while LinearVulkan is active does not change the other mode.
        Settings.setPlayerPreviewHardwareDecoder(false);
        Settings.setEncodeHardwareDecoder(false);
        Settings.sync();
        {
            QSettings stored(iniPath, QSettings::IniFormat);
            QCOMPARE(stored.value(previewKey).toBool(), false);
            QCOMPARE(stored.value(encodeKey).toBool(), true);
            QCOMPARE(stored.value(previewVulkanKey).toBool(), false);
            QCOMPARE(stored.value(encodeVulkanKey).toBool(), false);
        }
        Settings.setProcessingMode(ShotcutSettings::Native10Cpu);
        QCOMPARE(Settings.playerPreviewHardwareDecoder(), false);
        QCOMPARE(Settings.encodeHardwareDecoder(), true);

        // The other mode can change without affecting LinearVulkan, and an
        // explicit LinearVulkan off stays off on the next entry.
        Settings.setPlayerPreviewHardwareDecoder(true);
        Settings.setEncodeHardwareDecoder(false);
        Settings.setProcessingMode(ShotcutSettings::LinearVulkan);
        QCOMPARE(Settings.playerPreviewHardwareDecoder(), false);
        QCOMPARE(Settings.encodeHardwareDecoder(), false);
        Settings.setProcessingMode(ShotcutSettings::Native8Cpu);
        QCOMPARE(Settings.playerPreviewHardwareDecoder(), true);
        QCOMPARE(Settings.encodeHardwareDecoder(), false);
        Settings.sync();
        {
            QSettings stored(iniPath, QSettings::IniFormat);
            QCOMPARE(stored.value(previewKey).toBool(), true);
            QCOMPARE(stored.value(encodeKey).toBool(), false);
            QCOMPARE(stored.value(previewVulkanKey).toBool(), false);
            QCOMPARE(stored.value(encodeVulkanKey).toBool(), false);
        }
    }

private:
    QTemporaryDir m_dir;
};

QTEST_GUILESS_MAIN(TestHardwareDecoderSettings)
#include "test_hwdecoder_settings.moc"

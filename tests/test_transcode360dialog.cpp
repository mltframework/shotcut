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

#include "dialogs/transcode360dialog.h"
#include "qmltypes/qmlapplication.h"
#include "settings.h"

#include <QCheckBox>
#include <QDir>
#include <QLabel>
#include <QSlider>
#include <QTemporaryDir>
#include <QtTest>

QDir QmlApplication::dataDir()
{
    return QDir();
}

class TestTranscode360Dialog : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        ShotcutSettings::setAppDataForSession(m_dir.path());
    }

    void defaultsAndStabilizationStates()
    {
        Transcode360Dialog dialog(QStringLiteral("Test message"));

        // Defaults: format LossyHevcMp4, Stabilize ON, Horizon Level ON, Direction Lock OFF -> HorizonLevel.
        QCOMPARE(dialog.format(), GoPro360EncodeRequest::LossyHevcMp4);
        QVERIFY(dialog.stabilize());
        QVERIFY(dialog.horizonLevel());
        QVERIFY(!dialog.directionLock());
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::HorizonLevel);

        auto *stab = dialog.findChild<QCheckBox *>(QStringLiteral("stabilizeCheckBox"));
        auto *horizon = dialog.findChild<QCheckBox *>(QStringLiteral("horizonLevelCheckBox"));
        auto *dirLock = dialog.findChild<QCheckBox *>(QStringLiteral("directionLockCheckBox"));
        QVERIFY(stab && horizon && dirLock);
        QVERIFY(horizon->isEnabled());
        QVERIFY(dirLock->isEnabled());

        // Stabilize ON + Horizon ON + Direction Lock ON -> AllOn
        dirLock->setChecked(true);
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::AllOn);

        // Stabilize ON + Horizon OFF + Direction Lock ON -> WorldLock
        horizon->setChecked(false);
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::WorldLock);

        // Stabilize ON + Horizon OFF + Direction Lock OFF -> AntiShake
        dirLock->setChecked(false);
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::AntiShake);

        // Stabilize OFF disables Horizon Level and Direction Lock and yields AllOff
        horizon->setChecked(true);
        dirLock->setChecked(true);
        stab->setChecked(false);
        QVERIFY(!horizon->isEnabled());
        QVERIFY(!dirLock->isEnabled());
        QVERIFY(!dialog.horizonLevel());
        QVERIFY(!dialog.directionLock());
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::AllOff);
    }

    void formatSliderLabels()
    {
        Transcode360Dialog dialog(QStringLiteral("Test message"));
        auto *slider = dialog.findChild<QSlider *>(QStringLiteral("horizontalSlider"));
        auto *label = dialog.findChild<QLabel *>(QStringLiteral("formatLabel"));
        QVERIFY(slider && label);

        slider->setValue(0);
        QCOMPARE(dialog.format(), GoPro360EncodeRequest::LossyHevcMp4);
        QVERIFY(label->text().contains(QStringLiteral("HEVC/AC-3 MP4")));

        slider->setValue(1);
        QCOMPARE(dialog.format(), GoPro360EncodeRequest::IntermediateProResMov);
        QVERIFY(label->text().contains(QStringLiteral("ProRes/PCM MOV")));

        slider->setValue(2);
        QCOMPARE(dialog.format(), GoPro360EncodeRequest::LosslessFfv1Mov);
        QVERIFY(label->text().contains(QStringLiteral("FFV1/PCM MOV")));
    }
};

QTEST_MAIN(TestTranscode360Dialog)
#include "test_transcode360dialog.moc"

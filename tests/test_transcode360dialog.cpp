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
#include "qmltypes/qmlutilities.h"
#include "settings.h"

#include <QDir>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <memory>

namespace {

std::unique_ptr<QQmlEngine> g_testEngine;

} // namespace

QDir QmlApplication::dataDir()
{
    return QDir();
}

QDir QmlUtilities::qmlDir()
{
    return QDir(QStringLiteral(SHOTCUT_QML_DIR));
}

QQmlEngine *QmlUtilities::sharedEngine()
{
    if (!g_testEngine)
        g_testEngine = std::make_unique<QQmlEngine>();
    return g_testEngine.get();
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
        QQuickStyle::setStyle(QStringLiteral("Fusion"));
    }

    void init()
    {
        // Fail on any Qt/QML warning other than the offscreen QPA plugin's benign size-hint notice.
        QTest::failOnWarning(QRegularExpression(
            QStringLiteral("^(?!This plugin does not support propagateSizeHints\\(\\)$).+")));
    }

    void cleanupTestCase() { g_testEngine.reset(); }

    void defaultsAndStabilizationStates()
    {
        Transcode360Dialog dialog(QStringLiteral("Test message"));
        QQuickItem *root = dialog.rootObject();
        QVERIFY(root != nullptr);

        // Defaults: format LossyHevcMp4, Stabilize ON, Horizon Level ON, Direction Lock OFF -> HorizonLevel.
        QCOMPARE(dialog.format(), GoPro360EncodeRequest::LossyHevcMp4);
        QVERIFY(dialog.stabilize());
        QVERIFY(dialog.horizonLevel());
        QVERIFY(!dialog.directionLock());
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::HorizonLevel);

        auto *stab = root->findChild<QQuickItem *>(QStringLiteral("stabilizeCheckBox"));
        auto *horizon = root->findChild<QQuickItem *>(QStringLiteral("horizonLevelCheckBox"));
        auto *dirLock = root->findChild<QQuickItem *>(QStringLiteral("directionLockCheckBox"));
        QVERIFY(stab && horizon && dirLock);
        QVERIFY(stab->property("checked").toBool());
        QVERIFY(horizon->property("checked").toBool());
        QVERIFY(!dirLock->property("checked").toBool());
        QVERIFY(horizon->isEnabled());
        QVERIFY(dirLock->isEnabled());

        // Stabilize ON + Horizon ON + Direction Lock ON -> AllOn
        dialog.setDirectionLock(true);
        QVERIFY(dirLock->property("checked").toBool());
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::AllOn);

        // Stabilize ON + Horizon OFF + Direction Lock ON -> WorldLock
        dialog.setHorizonLevel(false);
        QVERIFY(!horizon->property("checked").toBool());
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::WorldLock);

        // Stabilize ON + Horizon OFF + Direction Lock OFF -> AntiShake
        dialog.setDirectionLock(false);
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::AntiShake);

        // Stabilize OFF disables Horizon Level and Direction Lock and yields AllOff,
        // while their tooltip wrapper Items stay enabled so hover tips still show.
        dialog.setHorizonLevel(true);
        dialog.setDirectionLock(true);
        dialog.setStabilize(false);
        QVERIFY(!horizon->isEnabled());
        QVERIFY(!dirLock->isEnabled());
        QVERIFY(horizon->parentItem() && horizon->parentItem()->isEnabled());
        QVERIFY(dirLock->parentItem() && dirLock->parentItem()->isEnabled());
        QVERIFY(!dialog.horizonLevel());
        QVERIFY(!dialog.directionLock());
        QCOMPARE(dialog.stabilizationState(), GpmfEuler::State::AllOff);
    }

    void formatSliderLabelsAndAdvancedResize()
    {
        Settings.setConvertAdvanced(false);
        const QString longMessage = QStringLiteral(
            "This file uses a proprietary spherical format and needs to be converted to standard "
            "equirectangular. Do you want to convert it to standard equirectangular now?\n\n"
            "If yes, choose a format below and then click OK to choose a file name. "
            "After choosing a file name, a job is created. "
            "When it is done, it automatically replaces clips, or you can double-click "
            "the job to open it.\n");
        Transcode360Dialog dialog(longMessage);
        QQuickItem *root = dialog.rootObject();
        QVERIFY(root != nullptr);

        auto *messageLabel = root->findChild<QQuickItem *>(QStringLiteral("messageLabel"));
        auto *slider = root->findChild<QQuickItem *>(QStringLiteral("formatSlider"));
        auto *label = root->findChild<QQuickItem *>(QStringLiteral("formatLabel"));
        auto *dontShow = root->findChild<QQuickItem *>(QStringLiteral("dontShowCheckBox"));
        auto *advSection = root->findChild<QQuickItem *>(QStringLiteral("advancedSection"));
        auto *advButton = root->findChild<QQuickItem *>(QStringLiteral("advancedButton"));
        QVERIFY(messageLabel && slider && label && dontShow && advSection && advButton);

        QVERIFY(!dontShow->property("visible").toBool());
        dialog.showCheckBox();
        QVERIFY(dontShow->property("visible").toBool());

        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTRY_COMPARE(dialog.height(), qRound(root->height()));
        QVERIFY2(dialog.width() <= 600,
                 qPrintable(QStringLiteral("Long message inflated dialog width to %1")
                                .arg(dialog.width())));
        QVERIFY2(messageLabel->property("lineCount").toInt() > 1,
                 "Long message should wrap across multiple lines");
        const int collapsedHeight = dialog.height();

        QVERIFY(!advSection->property("visible").toBool());
        QVERIFY(!advButton->property("checked").toBool());
        dialog.setAdvancedVisible(true);
        QVERIFY(advSection->property("visible").toBool());
        QVERIFY(advButton->property("checked").toBool());
        QTRY_VERIFY(dialog.height() > collapsedHeight);
        QTRY_COMPARE(dialog.height(), qRound(root->height()));

        dialog.setAdvancedVisible(false);
        QTRY_COMPARE(dialog.height(), collapsedHeight);

        // Verify hide/re-show stays visible with matching settled height and no warnings.
        dialog.hide();
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QCOMPARE(dialog.windowOpacity(), 1.0);
        QTRY_COMPARE(dialog.height(), collapsedHeight);

        dialog.setKeepAdvancedOpen(true);
        QVERIFY(Settings.convertAdvanced());

        slider->setProperty("value", 1);
        QVERIFY(QMetaObject::invokeMethod(slider, "moved"));
        QCOMPARE(dialog.format(), GoPro360EncodeRequest::IntermediateProResMov);
        QVERIFY(label->property("text").toString().contains(QStringLiteral("ProRes/PCM MOV")));

        slider->setProperty("value", 2);
        QVERIFY(QMetaObject::invokeMethod(slider, "moved"));
        QCOMPARE(dialog.format(), GoPro360EncodeRequest::LosslessFfv1Mov);
        QVERIFY(label->property("text").toString().contains(QStringLiteral("FFV1/PCM MOV")));

        // Verify Binding still syncs slider from C++ after user moves it.
        dialog.setFormatIndex(0);
        QCOMPARE(slider->property("value").toInt(), 0);
        QVERIFY(label->property("text").toString().contains(QStringLiteral("HEVC/AC-3 MP4")));
    }

    void qmlInteractionsAndExecResults()
    {
        Settings.setConvertAdvanced(false);
        Transcode360Dialog dialog(QStringLiteral("Test message"));
        dialog.showCheckBox();
        QQuickItem *root = dialog.rootObject();
        QVERIFY(root != nullptr);

        auto *slider = root->findChild<QQuickItem *>(QStringLiteral("formatSlider"));
        auto *dontShow = root->findChild<QQuickItem *>(QStringLiteral("dontShowCheckBox"));
        auto *stab = root->findChild<QQuickItem *>(QStringLiteral("stabilizeCheckBox"));
        auto *horizon = root->findChild<QQuickItem *>(QStringLiteral("horizonLevelCheckBox"));
        auto *dirLock = root->findChild<QQuickItem *>(QStringLiteral("directionLockCheckBox"));
        auto *keepAdv = root->findChild<QQuickItem *>(QStringLiteral("keepAdvancedCheckBox"));
        auto *advButton = root->findChild<QQuickItem *>(QStringLiteral("advancedButton"));
        auto *okButton = root->findChild<QQuickItem *>(QStringLiteral("okButton"));
        auto *cancelButton = root->findChild<QQuickItem *>(QStringLiteral("cancelButton"));
        QVERIFY(slider && dontShow && stab && horizon && dirLock && keepAdv && advButton && okButton
                && cancelButton);

        // Simulate clicking Advanced (also triggered by Shotcut.Button Enter/Return handler).
        QVERIFY(QMetaObject::invokeMethod(advButton, "clicked"));
        QVERIFY(dialog.advancedVisible());
        QVERIFY(advButton->property("checked").toBool());
        dialog.setAdvancedVisible(false);
        QVERIFY(!advButton->property("checked").toBool());

        // Simulate user toggling checkboxes via QML toggled() signal and verify C++ + Binding sync.
        dontShow->setProperty("checked", true);
        QVERIFY(QMetaObject::invokeMethod(dontShow, "toggled"));
        QVERIFY(dialog.isCheckBoxChecked());

        keepAdv->setProperty("checked", true);
        QVERIFY(QMetaObject::invokeMethod(keepAdv, "toggled"));
        QVERIFY(dialog.keepAdvancedOpen());
        QVERIFY(Settings.convertAdvanced());

        dirLock->setProperty("checked", true);
        QVERIFY(QMetaObject::invokeMethod(dirLock, "toggled"));
        QVERIFY(dialog.directionLock());

        horizon->setProperty("checked", false);
        QVERIFY(QMetaObject::invokeMethod(horizon, "toggled"));
        QVERIFY(!dialog.horizonLevel());

        stab->setProperty("checked", false);
        QVERIFY(QMetaObject::invokeMethod(stab, "toggled"));
        QVERIFY(!dialog.stabilize());
        dialog.setStabilize(true);
        QVERIFY(stab->property("checked").toBool());

        // Verify exec() resolves on OK click, Cancel click, Return key, Escape key, and close().
        QTimer::singleShot(0, okButton, [okButton]() {
            QMetaObject::invokeMethod(okButton, "clicked");
        });
        QCOMPARE(dialog.exec(), static_cast<int>(QDialog::Accepted));

        QTimer::singleShot(0, cancelButton, [cancelButton]() {
            QMetaObject::invokeMethod(cancelButton, "clicked");
        });
        QCOMPARE(dialog.exec(), static_cast<int>(QDialog::Rejected));

        // Verify Return from initial slider focus accepts, Return from Cancel rejects,
        // Return from OK accepts, Escape rejects, and close() rejects.
        QWidget *returnTarget = nullptr;
        bool sliderHadFocus = false;
        QTimer::singleShot(0, &dialog, [&dialog, slider, &returnTarget, &sliderHadFocus]() {
            dialog.activateWindow();
            QCoreApplication::processEvents();
            returnTarget = dialog.focusWidget();
            sliderHadFocus = slider->hasActiveFocus();
            if (returnTarget)
                QTest::keyClick(returnTarget, Qt::Key_Return);
        });
        QCOMPARE(dialog.exec(), static_cast<int>(QDialog::Accepted));
        QVERIFY(returnTarget != nullptr);
        QVERIFY(sliderHadFocus);

        QTimer::singleShot(0, &dialog, [&dialog, cancelButton]() {
            dialog.activateWindow();
            QCoreApplication::processEvents();
            cancelButton->forceActiveFocus();
            if (QWidget *target = dialog.focusWidget())
                QTest::keyClick(target, Qt::Key_Return);
        });
        QCOMPARE(dialog.exec(), static_cast<int>(QDialog::Rejected));

        QTimer::singleShot(0, &dialog, [&dialog, okButton]() {
            dialog.activateWindow();
            QCoreApplication::processEvents();
            okButton->forceActiveFocus();
            if (QWidget *target = dialog.focusWidget())
                QTest::keyClick(target, Qt::Key_Return);
        });
        QCOMPARE(dialog.exec(), static_cast<int>(QDialog::Accepted));

        QWidget *escapeTarget = nullptr;
        QTimer::singleShot(0, &dialog, [&dialog, &escapeTarget]() {
            dialog.activateWindow();
            QCoreApplication::processEvents();
            escapeTarget = dialog.focusWidget();
            if (escapeTarget)
                QTest::keyClick(escapeTarget, Qt::Key_Escape);
        });
        QCOMPARE(dialog.exec(), static_cast<int>(QDialog::Rejected));
        QVERIFY(escapeTarget != nullptr);

        QTimer::singleShot(0, &dialog, [&dialog]() { dialog.close(); });
        QCOMPARE(dialog.exec(), static_cast<int>(QDialog::Rejected));
    }
};

QTEST_MAIN(TestTranscode360Dialog)
#include "test_transcode360dialog.moc"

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

#ifndef TRANSCODE360DIALOG_H
#define TRANSCODE360DIALOG_H

#include "gopro360encode.h"
#include "gpmf/gpmfeuler.h"

#include <QDialog>
#include <QString>

class QQuickItem;
class QQuickWidget;

class Transcode360Dialog : public QDialog
{
    Q_OBJECT
    Q_PROPERTY(QString message READ message CONSTANT)
    Q_PROPERTY(int formatIndex READ formatIndex WRITE setFormatIndex NOTIFY formatIndexChanged)
    Q_PROPERTY(QString formatLabel READ formatLabel NOTIFY formatIndexChanged)
    Q_PROPERTY(bool showCheckBox READ isCheckBoxVisible NOTIFY showCheckBoxChanged)
    Q_PROPERTY(bool checkBoxChecked READ isCheckBoxChecked WRITE setCheckBoxChecked NOTIFY
                   checkBoxCheckedChanged)
    Q_PROPERTY(bool advancedVisible READ advancedVisible WRITE setAdvancedVisible NOTIFY
                   advancedVisibleChanged)
    Q_PROPERTY(bool keepAdvancedOpen READ keepAdvancedOpen WRITE setKeepAdvancedOpen NOTIFY
                   keepAdvancedOpenChanged)
    Q_PROPERTY(bool stabilize READ stabilize WRITE setStabilize NOTIFY stabilizeChanged)
    Q_PROPERTY(
        bool horizonLevelRaw READ horizonLevelRaw WRITE setHorizonLevel NOTIFY horizonLevelChanged)
    Q_PROPERTY(bool directionLockRaw READ directionLockRaw WRITE setDirectionLock NOTIFY
                   directionLockChanged)

public:
    explicit Transcode360Dialog(const QString &message, QWidget *parent = nullptr);
    ~Transcode360Dialog() override;

    QString message() const { return m_message; }

    GoPro360EncodeRequest::Format format() const { return m_format; }
    int formatIndex() const { return static_cast<int>(m_format); }
    void setFormatIndex(int index);
    QString formatLabel() const;

    void showCheckBox();
    bool isCheckBoxVisible() const { return m_showCheckBox; }
    bool isCheckBoxChecked() const { return m_checkBoxChecked; }
    void setCheckBoxChecked(bool checked);

    bool advancedVisible() const { return m_advancedVisible; }
    void setAdvancedVisible(bool visible);
    bool keepAdvancedOpen() const { return m_keepAdvancedOpen; }
    void setKeepAdvancedOpen(bool checked);

    bool stabilize() const { return m_stabilize; }
    void setStabilize(bool enabled);
    bool horizonLevelRaw() const { return m_horizonLevel; }
    bool horizonLevel() const { return m_stabilize && m_horizonLevel; }
    void setHorizonLevel(bool enabled);
    bool directionLockRaw() const { return m_directionLock; }
    bool directionLock() const { return m_stabilize && m_directionLock; }
    void setDirectionLock(bool enabled);
    GpmfEuler::State stabilizationState() const;

    QQuickItem *rootObject() const;

protected:
    void changeEvent(QEvent *event) override;

signals:
    void formatIndexChanged();
    void showCheckBoxChanged();
    void checkBoxCheckedChanged();
    void advancedVisibleChanged();
    void keepAdvancedOpenChanged();
    void stabilizeChanged();
    void horizonLevelChanged();
    void directionLockChanged();

private:
    QString m_message;
    GoPro360EncodeRequest::Format m_format = GoPro360EncodeRequest::LossyHevcMp4;
    bool m_showCheckBox = false;
    bool m_checkBoxChecked = false;
    bool m_advancedVisible = false;
    bool m_keepAdvancedOpen = false;
    bool m_stabilize = true;
    bool m_horizonLevel = true;
    bool m_directionLock = false;
    QQuickWidget *m_quickWidget = nullptr;
};

#endif // TRANSCODE360DIALOG_H

/*
 * Copyright (c) 2026-2027 Meltytech, LLC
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

#ifndef GOPRO360ENCODE_H
#define GOPRO360ENCODE_H

#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>

// Hardware policy controlling decode/encode attempt selection. Defaults to
// nativeGoPro360HwPolicy(); explicit values allow testing all targets on any host.
enum class GoPro360HwPolicy { Vulkan, MacArm, MacIntel };

GoPro360HwPolicy nativeGoPro360HwPolicy();

struct GoPro360EncodeRequest
{
    enum Format {
        LossyHevcMp4 = 0,
        IntermediateProResMov = 1,
        LosslessFfv1Mov = 2,
    };

    QString inputFile;
    QString outputFile;
    QString sendcmdFile; // Empty when stabilization is disabled or unavailable.
    Format format = LossyHevcMp4;
    int sourceHeight = 1344;
    bool is10Bit = false;
    bool fullRange = true;
    int colorspace = 709;
    GoPro360HwPolicy hwPolicy = nativeGoPro360HwPolicy();
};

struct GoPro360EncodePlan
{
    struct Attempt
    {
        QString description;
        QStringList args;
    };

    int outputWidth = 0;
    int outputHeight = 0;
    QList<Attempt> attempts;
};

// Compute maximized 2:1 ERP dimensions by stacking both tracks vertically.
QSize computeGoPro360ErpSize(int sourceHeight);

// Escape a file path for FFmpeg's single-quoted filter option syntax (e.g. sendcmd=f='...').
QString escapeFfmpegFilterPath(const QString &path);

// Build an ordered list of FFmpeg argument vectors (primary hardware pipeline + fallbacks).
GoPro360EncodePlan buildGoPro360EncodePlan(const GoPro360EncodeRequest &request);

#endif // GOPRO360ENCODE_H

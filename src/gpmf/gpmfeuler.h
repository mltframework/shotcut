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

#ifndef GPMFEULER_H
#define GPMFEULER_H

#include <QString>
#include <QVector>

#include <atomic>
#include <cstdint>

namespace GpmfEuler {

enum class State {
    AllOff,
    AntiShake,
    WorldLock,
    HorizonLevel,
    AllOn,
};

struct Vec3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

// Quaternion stored as (x, y, z, w) matching SciPy and gpmf2euler.py.
struct Quat
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

// Intrinsic YXZ Euler angles in degrees (matching SciPy Rotation.as_euler("YXZ", degrees=True)).
struct EulerAngles
{
    double yaw = 0.0;
    double pitch = 0.0;
    double roll = 0.0;
};

struct Telemetry
{
    QVector<Quat> cori;
    QVector<Quat> iori;
    QVector<Vec3> grav;
    double fps = 0.0;
    uint32_t videoFrames = 0;
    double timewarpRate = 0.0; // > 0 when udta RATE is e.g. "5X"
    bool fsfb = false;         // true when udta PRJT is "FSFB"
};

struct Result
{
    bool ok = false;
    QString error;
    QString warning;
    double fps = 0.0;
    QVector<EulerAngles> euler;
};

// Snap near-NTSC frame rates to exact rationals so per-frame timestamps do not drift.
double exactFps(double fps);

// Convert unit (or unnormalized) quaternion (x, y, z, w) to intrinsic YXZ Euler degrees.
EulerAngles quatToEulerYXZ(const Quat &q);

// Compute per-frame Euler angles directly from raw telemetry samples.
Result computeFromTelemetry(const Telemetry &telemetry, State state);

// Read GPMF telemetry from a GoPro .360 MP4 file and compute per-frame Euler angles.
Result computeFromFile(const QString &filePath,
                       State state,
                       const std::atomic<bool> *cancel = nullptr);

// Write an FFmpeg sendcmd file targeting v360_vulkan (negated angles for rorder=rpy).
bool writeSendcmdFile(const QString &filePath,
                      const QVector<EulerAngles> &euler,
                      double fps,
                      QString *errorOut = nullptr);

} // namespace GpmfEuler

#endif // GPMFEULER_H

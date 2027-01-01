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

#include "gpmfeuler.h"

#include "GPMF_parser.h"
#include "gpmfmp4reader.h"

#include <QByteArray>
#include <QFile>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace GpmfEuler {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kRadToDeg = 180.0 / kPi;
constexpr Quat kIdentity{0.0f, 0.0f, 0.0f, 1.0f};
constexpr Quat kIdentityZ180{0.0f, 0.0f, 1.0f, 0.0f};

Quat qmul(const Quat &a, const Quat &b)
{
    return {
        a.x * b.w + a.y * b.z - a.z * b.y + a.w * b.x,
        -a.x * b.z + a.y * b.w + a.z * b.x + a.w * b.y,
        a.x * b.y - a.y * b.x + a.z * b.w + a.w * b.z,
        -a.x * b.x - a.y * b.y - a.z * b.z + a.w * b.w,
    };
}

Quat conj(const Quat &q)
{
    return {-q.x, -q.y, -q.z, q.w};
}

float normSq(const Quat &q)
{
    return q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
}

float magnitude(const Quat &q)
{
    return std::sqrt(normSq(q));
}

Quat inverted(const Quat &q)
{
    const float ls = normSq(q);
    if (ls == 0.0f)
        return kIdentity;
    const float inv = 1.0f / ls;
    return {-q.x * inv, -q.y * inv, -q.z * inv, q.w * inv};
}

Quat normalized(const Quat &q)
{
    const float ls = normSq(q);
    if (ls == 0.0f)
        return kIdentity;
    const float inv = 1.0f / std::sqrt(ls);
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

Vec3 vnormalized(const Vec3 &v)
{
    const float ls = v.x * v.x + v.y * v.y + v.z * v.z;
    if (ls == 0.0f)
        return {0.0f, 0.0f, 0.0f};
    const float inv = 1.0f / std::sqrt(ls);
    return {v.x * inv, v.y * inv, v.z * inv};
}

float vlength(const Vec3 &v)
{
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

Vec3 cross(const Vec3 &a, const Vec3 &b)
{
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

Vec3 rotatedVector(const Quat &q, const Vec3 &v)
{
    const Quat r = qmul(qmul(q, Quat{v.x, v.y, v.z, 0.0f}), conj(q));
    return {r.x, r.y, r.z};
}

Quat fromAxisAngle(const Vec3 &axis, float radians)
{
    const float t = radians * 0.5f;
    const float s = std::sin(t);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(t)};
}

Quat fromAxes(const Vec3 &xa, const Vec3 &ya, const Vec3 &za)
{
    const float m00 = xa.x, m01 = ya.x, m02 = za.x;
    const float m10 = xa.y, m11 = ya.y, m12 = za.y;
    const float m20 = xa.z, m21 = ya.z, m22 = za.z;
    const float trace = m00 + m11 + m22;
    if (trace > 0.0f) {
        const float s = 0.5f / std::sqrt(trace + 1.0f);
        return {(m21 - m12) * s, (m02 - m20) * s, (m10 - m01) * s, 0.25f / s};
    }
    if (m00 > m11 && m00 > m22) {
        const float s = 2.0f * std::sqrt(1.0f + m00 - m11 - m22);
        return {0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    }
    if (m11 > m22) {
        const float s = 2.0f * std::sqrt(1.0f + m11 - m00 - m22);
        return {(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
    }
    const float s = 2.0f * std::sqrt(1.0f + m22 - m00 - m11);
    return {(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
}

float rotationAngle(const Quat &q)
{
    const float mag = magnitude(q);
    if (mag == 0.0f)
        return 0.0f;
    const float invMag = 1.0f / mag;
    const Quat u{q.x * invMag, q.y * invMag, q.z * invMag, q.w * invMag};
    if (std::sqrt(u.x * u.x + u.y * u.y + u.z * u.z) == 0.0f)
        return 0.0f;
    return 2.0f * std::acos(std::clamp(std::abs(u.w), 0.0f, 1.0f));
}

float asinClamped(float x)
{
    if (x > 1.0f)
        return std::asin(1.0f);
    if (x < -1.0f)
        return std::asin(-1.0f);
    return std::asin(x);
}

QVector<Quat> coriFilter(const QVector<Quat> &cori, float frameRate)
{
    QVector<Quat> out(cori.size(), kIdentity);
    if (frameRate < 0.0f)
        return out;

    Quat prev = kIdentity;
    Quat cur = kIdentity;
    int steady = 0;
    for (int i = 0; i < cori.size(); ++i) {
        const Quat &c = cori[i];
        const Quat r = qmul(c, inverted(prev));
        prev = c;
        const float speed = static_cast<float>(static_cast<double>(rotationAngle(r)) * kRadToDeg
                                               * static_cast<double>(frameRate));
        steady = (speed < 0.5f) ? (steady + 1) : 0;
        if (steady < 5)
            cur = qmul(r, cur);
        out[i] = cur;
    }
    return out;
}

Quat processRoll(const Quat &cam,
                 const Quat &prevCam,
                 const Quat &prevRoll,
                 float prevAngle,
                 int index,
                 float &angleOut)
{
    constexpr float kRollMax = static_cast<float>(20.0 * kPi / 180.0);
    constexpr float kRollLock = static_cast<float>(20.0 * kPi / 180.0);
    constexpr float kRollStrength = 0.8f;

    float camAngle = prevAngle;
    float angle = prevAngle;
    if (index > 0) {
        const Quat d = qmul(qmul(qmul(conj(prevRoll), conj(cam)), prevCam), prevRoll);
        const float x = 2.0f * d.x * d.y - 2.0f * d.z * d.w;
        const float y = 1.0f - 2.0f * d.x * d.x - 2.0f * d.z * d.z;
        camAngle = std::atan2(x, y);
        angle = prevAngle - camAngle;
    }

    angle *= kRollStrength;
    angle = std::clamp(angle, -kRollMax, kRollMax);
    if (std::abs(camAngle) > kRollLock)
        angle = prevAngle;

    angleOut = angle;
    const float half = angle * 0.5f;
    return {0.0f, 0.0f, std::sin(half), std::cos(half)};
}

class Clip
{
public:
    Clip(const QVector<Quat> &cori,
         const QVector<Quat> &iori,
         const QVector<Vec3> &grav,
         float frameRate)
        : m_cori(cori)
        , m_iori(iori)
        , m_grav(grav)
        , m_frameRate(frameRate)
        , m_coriFiltered(coriFilter(cori, frameRate))
        , m_n(cori.size())
    {}

    QVector<Quat> meld(State state) const
    {
        QVector<Quat> out;
        out.reserve(m_n);
        if (m_n == 0)
            return out;

        // The pole is picked once from frame 0 (raw cori) to avoid discontinuities.
        const Vec3 g0 = vnormalized(rotatedVector(inverted(m_cori[0]), m_grav[0]));
        const bool north = g0.y > 0.0f;

        QVector<Quat> stab;
        if (state == State::AntiShake) {
            stab = antishakeStates();
        } else if (state == State::HorizonLevel) {
            stab = worldlockStates();
        }

        for (int i = 0; i < m_n; ++i) {
            const Quat &c = coriAt(i);
            const Quat &io = m_iori[i];
            switch (state) {
            case State::AllOff:
                out.append(kIdentity);
                break;
            case State::AntiShake:
                out.append(qmul(qmul(io, c), window(stab, i, 30)));
                break;
            case State::WorldLock:
                out.append(normalized(qmul(io, c)));
                break;
            case State::HorizonLevel:
                out.append(qmul(qmul(io, c), window(stab, i, 20)));
                break;
            case State::AllOn:
                out.append(allOn(c, io, m_grav[i], north));
                break;
            }
        }
        return out;
    }

private:
    const Quat &coriAt(int i) const
    {
        return (m_frameRate > -1.0f) ? m_coriFiltered[i] : m_cori[i];
    }

    Quat orient(int i) const { return conj(normalized(qmul(m_iori[i], coriAt(i)))); }

    static Quat alignHemisphere(const Quat &q, const Quat &reference)
    {
        const float dot = reference.x * q.x + reference.y * q.y + reference.z * q.z
                          + reference.w * q.w;
        if (dot < 0.0f)
            return {-q.x, -q.y, -q.z, -q.w};
        return q;
    }

    QVector<Quat> antishakeStates() const
    {
        QVector<Quat> out;
        out.reserve(m_n);
        Quat prevCam = kIdentity;
        Quat prevRoll = kIdentity;
        Quat follow = kIdentity;
        float prevAngle = 0.0f;
        for (int i = 0; i < m_n; ++i) {
            const Quat cam = orient(i);
            float nextAngle = 0.0f;
            const Quat roll = processRoll(cam, prevCam, prevRoll, prevAngle, i, nextAngle);
            prevCam = cam;
            prevRoll = roll;
            prevAngle = nextAngle;
            const Quat s = alignHemisphere(qmul(cam, roll), follow);
            follow = s;
            out.append(s);
        }
        return out;
    }

    Quat horizonQuat(int i) const
    {
        const Vec3 g = vnormalized(m_grav[i]);
        const Vec3 x = vnormalized(cross(Vec3{0.0f, 0.0f, 1.0f}, g));
        const Vec3 z = vnormalized(cross(g, x));
        return qmul(inverted(coriAt(i)), fromAxes(Vec3{-x.x, -x.y, -x.z}, g, z));
    }

    QVector<Quat> worldlockStates() const
    {
        QVector<Quat> out;
        out.reserve(m_n);
        Quat follow = kIdentity;
        for (int i = 0; i < m_n; ++i) {
            const Quat s = alignHemisphere(horizonQuat(i), follow);
            follow = s;
            out.append(s);
        }
        return out;
    }

    Quat window(const QVector<Quat> &states, int i, int half) const
    {
        const int lo = std::max(0, i - half);
        const int hi = std::min(m_n - 1, i + half);
        Quat q{0.0f, 0.0f, 0.0f, 0.0f};
        for (int k = lo; k <= hi; ++k) {
            const float w = static_cast<float>(half + 1 - std::abs(k - i));
            q.x += states[k].x * w;
            q.y += states[k].y * w;
            q.z += states[k].z * w;
            q.w += states[k].w * w;
        }
        return normalized(q);
    }

    static Quat allOn(const Quat &cori, const Quat &iori, const Vec3 &grav, bool north)
    {
        const Quat cam = normalized(qmul(iori, cori));
        const Vec3 g = vnormalized(rotatedVector(inverted(cori), grav));
        Quat gravRot = kIdentity;
        if (north) {
            const Vec3 axe = cross(Vec3{0.0f, 1.0f, 0.0f}, g);
            float angle = asinClamped(vlength(axe));
            if (g.y < 0.0f)
                angle = static_cast<float>(kPi - static_cast<double>(angle));
            gravRot = fromAxisAngle(vnormalized(axe), angle);
        } else {
            const Vec3 axe = cross(Vec3{0.0f, -1.0f, 0.0f}, g);
            float angle = asinClamped(vlength(axe));
            if (g.y > 0.0f)
                angle = static_cast<float>(kPi - static_cast<double>(angle));
            gravRot = qmul(fromAxisAngle(vnormalized(axe), angle), kIdentityZ180);
        }
        return qmul(cam, normalized(gravRot));
    }

    const QVector<Quat> &m_cori;
    const QVector<Quat> &m_iori;
    const QVector<Vec3> &m_grav;
    float m_frameRate;
    QVector<Quat> m_coriFiltered;
    int m_n;
};

QByteArray extractRawBytes(GPMF_stream &search, const QByteArray &backing)
{
    const char *raw = static_cast<const char *>(GPMF_RawData(&search));
    const char *base = backing.constData();
    const char *end = base + backing.size();
    if (!raw || raw < base || raw > end)
        return {};
    const uint64_t wanted = static_cast<uint64_t>(GPMF_StructSize(&search))
                            * static_cast<uint64_t>(GPMF_Repeat(&search));
    const uint64_t available = static_cast<uint64_t>(end - raw);
    const uint64_t clamped = std::min(wanted, available);
    return QByteArray(raw, static_cast<qsizetype>(clamped));
}

void parseUdtaMetadata(const QByteArray &udta, Telemetry &out)
{
    if (udta.size() < 8)
        return;

    QByteArray aligned = udta;
    while (aligned.size() % 4 != 0)
        aligned.append('\0');

    GPMF_stream stream = {};
    if (GPMF_Init(&stream,
                  reinterpret_cast<uint32_t *>(aligned.data()),
                  static_cast<uint32_t>(aligned.size()))
        != GPMF_OK) {
        return;
    }

    static const uint32_t kPrjt = STR2FOURCC("PRJT");
    static const uint32_t kRate = STR2FOURCC("RATE");
    static const QRegularExpression kTimewarpRe(QStringLiteral("^([0-9]+(?:\\.[0-9]+)?)X$"),
                                                QRegularExpression::CaseInsensitiveOption);

    GPMF_stream search = {};
    GPMF_CopyState(&stream, &search);
    if (GPMF_FindNext(&search, kPrjt, static_cast<GPMF_LEVELS>(GPMF_RECURSE_LEVELS | GPMF_TOLERANT))
        == GPMF_OK) {
        const QByteArray prjtBytes = extractRawBytes(search, aligned);
        if (prjtBytes.size() >= 4 && std::memcmp(prjtBytes.constData(), "FSFB", 4) == 0)
            out.fsfb = true;
    }

    GPMF_CopyState(&stream, &search);
    if (GPMF_FindNext(&search, kRate, static_cast<GPMF_LEVELS>(GPMF_RECURSE_LEVELS | GPMF_TOLERANT))
        == GPMF_OK) {
        const QByteArray rateBytes = extractRawBytes(search, aligned);
        if (!rateBytes.isEmpty()) {
            QString rateStr = QString::fromLatin1(rateBytes);
            const int nul = rateStr.indexOf(QChar('\0'));
            if (nul >= 0)
                rateStr.truncate(nul);
            rateStr = rateStr.trimmed();
            const QRegularExpressionMatch m = kTimewarpRe.match(rateStr);
            if (m.hasMatch())
                out.timewarpRate = m.captured(1).toDouble();
        }
    }

    GPMF_Free(&stream);
}

bool isAllZeroQuats(const QVector<Quat> &v)
{
    for (const Quat &q : v) {
        if (q.x != 0.0f || q.y != 0.0f || q.z != 0.0f || q.w != 0.0f)
            return false;
    }
    return true;
}

bool isAllZeroVecs(const QVector<Vec3> &v)
{
    for (const Vec3 &g : v) {
        if (g.x != 0.0f || g.y != 0.0f || g.z != 0.0f)
            return false;
    }
    return true;
}

bool parseGpmfPayload(QByteArray &payload,
                      Telemetry &telemetry,
                      QVector<double> &scaled,
                      QString &errorOut)
{
    static const uint32_t kCori = STR2FOURCC("CORI");
    static const uint32_t kIori = STR2FOURCC("IORI");
    static const uint32_t kGrav = STR2FOURCC("GRAV");

    while (payload.size() % 4 != 0)
        payload.append('\0');

    GPMF_stream ms = {};
    if (GPMF_Init(&ms,
                  reinterpret_cast<uint32_t *>(payload.data()),
                  static_cast<uint32_t>(payload.size()))
        != GPMF_OK) {
        errorOut = QStringLiteral("Invalid GPMF payload");
        return false;
    }
    const auto freeStream = qScopeGuard([&ms] { GPMF_Free(&ms); });

    const GPMF_ERR valErr = GPMF_Validate(&ms, GPMF_RECURSE_LEVELS);
    if (valErr != GPMF_OK && valErr != GPMF_ERROR_UNKNOWN_TYPE) {
        errorOut = QStringLiteral("Malformed GPMF payload");
        return false;
    }
    GPMF_ResetState(&ms);

    GPMF_ERR findErr = GPMF_OK;
    while ((findErr = GPMF_FindNext(&ms,
                                    GPMF_KEY_STREAM,
                                    static_cast<GPMF_LEVELS>(GPMF_RECURSE_LEVELS | GPMF_TOLERANT)))
           == GPMF_OK) {
        const GPMF_ERR seekErr = GPMF_SeekToSamples(&ms);
        if (seekErr != GPMF_OK) {
            if (seekErr == GPMF_ERROR_BAD_STRUCTURE || seekErr == GPMF_ERROR_MEMORY) {
                errorOut = QStringLiteral("Malformed GPMF stream");
                return false;
            }
            continue;
        }
        const uint32_t key = GPMF_Key(&ms);
        if (key != kCori && key != kIori && key != kGrav)
            continue;

        const uint32_t minElements = (key == kGrav) ? 3u : 4u;
        GPMF_ERR nextErr = GPMF_OK;
        for (; nextErr == GPMF_OK;
             nextErr = GPMF_FindNext(&ms,
                                     key,
                                     static_cast<GPMF_LEVELS>(GPMF_CURRENT_LEVEL | GPMF_TOLERANT))) {
            const uint32_t samples = GPMF_Repeat(&ms);
            const uint32_t elements = GPMF_ElementsInStruct(&ms);
            if (samples == 0)
                continue;
            if (elements < minElements) {
                errorOut = QStringLiteral("Invalid GPMF telemetry element count");
                return false;
            }

            const uint64_t totalValues = static_cast<uint64_t>(samples)
                                         * static_cast<uint64_t>(elements);
            if (totalValues > std::numeric_limits<uint32_t>::max() / sizeof(double)) {
                errorOut = QStringLiteral("GPMF telemetry sample buffer overflow");
                return false;
            }
            scaled.resize(static_cast<qsizetype>(totalValues));
            const uint32_t bufBytes = static_cast<uint32_t>(totalValues * sizeof(double));
            if (GPMF_ScaledData(&ms, scaled.data(), bufBytes, 0, samples, GPMF_TYPE_DOUBLE)
                != GPMF_OK) {
                errorOut = QStringLiteral("Failed to decode GPMF telemetry");
                return false;
            }

            if (key == kCori) {
                for (uint32_t i = 0; i < samples; ++i) {
                    const double *v = &scaled[static_cast<qsizetype>(i) * elements];
                    // GPMF stores (w, x, y, z); internal Quat is (x, y, z, w).
                    telemetry.cori.append({static_cast<float>(v[1]),
                                           static_cast<float>(v[2]),
                                           static_cast<float>(v[3]),
                                           static_cast<float>(v[0])});
                }
            } else if (key == kIori) {
                for (uint32_t i = 0; i < samples; ++i) {
                    const double *v = &scaled[static_cast<qsizetype>(i) * elements];
                    telemetry.iori.append({static_cast<float>(v[1]),
                                           static_cast<float>(v[2]),
                                           static_cast<float>(v[3]),
                                           static_cast<float>(v[0])});
                }
            } else if (key == kGrav) {
                for (uint32_t i = 0; i < samples; ++i) {
                    const double *v = &scaled[static_cast<qsizetype>(i) * elements];
                    telemetry.grav.append({static_cast<float>(v[0]),
                                           static_cast<float>(v[1]),
                                           static_cast<float>(v[2])});
                }
            }
        }
        if (nextErr != GPMF_ERROR_FIND && nextErr != GPMF_ERROR_BUFFER_END
            && nextErr != GPMF_ERROR_LAST) {
            errorOut = QStringLiteral("Malformed GPMF stream");
            return false;
        }
    }

    if (findErr != GPMF_ERROR_FIND && findErr != GPMF_ERROR_BUFFER_END
        && findErr != GPMF_ERROR_LAST) {
        errorOut = QStringLiteral("Malformed GPMF traversal");
        return false;
    }
    return true;
}

} // namespace

double exactFps(double fps)
{
    static constexpr double kNtscNumerators[] = {24000.0, 30000.0, 60000.0, 120000.0, 240000.0};
    for (double num : kNtscNumerators) {
        const double ntsc = num / 1001.0;
        if (std::abs(fps - ntsc) < 0.001)
            return ntsc;
    }
    return fps;
}

EulerAngles quatToEulerYXZ(const Quat &q)
{
    // Compute in double precision matching SciPy Rotation.from_quat(q.astype(float64)).as_euler("YXZ", degrees=True).
    double x = static_cast<double>(q.x);
    double y = static_cast<double>(q.y);
    double z = static_cast<double>(q.z);
    double w = static_cast<double>(q.w);
    const double n = std::sqrt(x * x + y * y + z * z + w * w);
    if (n == 0.0)
        return {0.0, 0.0, 0.0};
    x /= n;
    y /= n;
    z /= n;
    w /= n;

    // Rotation matrix R = R_y(yaw) * R_x(pitch) * R_z(roll).
    const double r00 = 1.0 - 2.0 * (y * y + z * z);
    const double r02 = 2.0 * (x * z + y * w);
    const double r10 = 2.0 * (x * y + z * w);
    const double r11 = 1.0 - 2.0 * (x * x + z * z);
    const double r12 = 2.0 * (y * z - x * w);
    const double r20 = 2.0 * (x * z - y * w);
    const double r22 = 1.0 - 2.0 * (x * x + y * y);

    const double sinPitch = std::clamp(-r12, -1.0, 1.0);
    const double pitch = std::asin(sinPitch);
    double yaw = 0.0;
    double roll = 0.0;

    if (std::abs(std::cos(pitch)) > 1e-7) {
        yaw = std::atan2(r02, r22);
        roll = std::atan2(r10, r11);
    } else {
        // Gimbal lock: set third angle (roll) to 0.
        yaw = std::atan2(-r20, r00);
        roll = 0.0;
    }

    return {yaw * kRadToDeg, pitch * kRadToDeg, roll * kRadToDeg};
}

Result computeFromTelemetry(const Telemetry &telemetry, State state)
{
    Result res;
    res.fps = telemetry.fps;

    if (telemetry.grav.isEmpty()) {
        res.error = QStringLiteral("No GRAV samples in GPMF telemetry.");
        return res;
    }

    const int nCori = telemetry.cori.size();
    const int nIori = telemetry.iori.size();
    const int nGrav = telemetry.grav.size();
    const int n = std::min({nCori, nIori, nGrav});
    const int maxCount = std::max({nCori, nIori, nGrav});
    if (n == 0) {
        res.error = QStringLiteral("Missing CORI, IORI, or GRAV samples in GPMF telemetry.");
        return res;
    }
    if (maxCount - n > 2) {
        res.error = QStringLiteral("CORI/IORI/GRAV sample counts differ by more than 2 (%1/%2/%3).")
                        .arg(nCori)
                        .arg(nIori)
                        .arg(nGrav);
        return res;
    }

    if (telemetry.fps > 0.0 && telemetry.videoFrames > 0) {
        const uint64_t maxMissing = (!std::isfinite(telemetry.fps)
                                     || telemetry.fps >= static_cast<double>(telemetry.videoFrames))
                                        ? static_cast<uint64_t>(telemetry.videoFrames)
                                        : static_cast<uint64_t>(std::ceil(telemetry.fps));
        const uint64_t needed = static_cast<uint64_t>(telemetry.videoFrames) - maxMissing;
        if (static_cast<uint64_t>(n) < needed) {
            res.error = QStringLiteral("Too few GPMF orientation samples (%1) for %2 video frames.")
                            .arg(n)
                            .arg(telemetry.videoFrames);
            return res;
        }
    }

    QVector<Quat> cori = telemetry.cori.mid(0, n);
    QVector<Quat> iori = telemetry.iori.mid(0, n);
    QVector<Vec3> grav = telemetry.grav.mid(0, n);

    if (isAllZeroQuats(cori)) {
        res.error = QStringLiteral("All CORI samples are zero.");
        return res;
    }
    if (telemetry.fsfb) {
        iori.fill(kIdentity);
    } else if (isAllZeroQuats(iori)) {
        res.error = QStringLiteral("All IORI samples are zero.");
        return res;
    }

    State effectiveState = state;
    if (isAllZeroVecs(grav) && state != State::AllOff && state != State::AntiShake) {
        res.warning = QStringLiteral("GRAV is all zero; falling back to anti-shake stabilization.");
        effectiveState = State::AntiShake;
    }

    float clipFrameRate = -1.0f;
    if (telemetry.timewarpRate > 0.0) {
        if (telemetry.fps <= 0.0) {
            res.error = QStringLiteral("TimeWarp RATE requires video frame rate.");
            return res;
        }
        clipFrameRate = static_cast<float>(std::floor(telemetry.fps + 1e-6))
                        / static_cast<float>(telemetry.timewarpRate);
    }

    const Clip clip(cori, iori, grav, clipFrameRate);
    const QVector<Quat> quats = clip.meld(effectiveState);

    res.euler.reserve(quats.size());
    for (const Quat &q : quats)
        res.euler.append(quatToEulerYXZ(q));
    res.ok = true;
    return res;
}

Result computeFromFile(const QString &filePath, State state, const std::atomic<bool> *cancel)
{
    Result res;
    if (cancel && cancel->load()) {
        res.error = QStringLiteral("Canceled.");
        return res;
    }
    GpmfMp4Reader reader;
    QString err;
    if (!reader.open(filePath, &err)) {
        res.error = err;
        return res;
    }

    Telemetry telemetry;
    telemetry.fps = reader.videoFps();
    telemetry.videoFrames = reader.videoFrames();
    parseUdtaMetadata(reader.udtaGpmf(), telemetry);

    QByteArray payload;
    QVector<double> scaled;
    const int payloadCount = reader.payloadCount();
    for (int p = 0; p < payloadCount; ++p) {
        if (cancel && cancel->load()) {
            res.error = QStringLiteral("Canceled.");
            return res;
        }
        if (!reader.readPayload(p, payload) || payload.isEmpty()) {
            res.error = QStringLiteral("Failed to read GPMF payload %1 of %2.")
                            .arg(p + 1)
                            .arg(payloadCount);
            return res;
        }
        QString payloadErr;
        if (!parseGpmfPayload(payload, telemetry, scaled, payloadErr)) {
            res.error = QStringLiteral("%1 in payload %2 of %3.")
                            .arg(payloadErr)
                            .arg(p + 1)
                            .arg(payloadCount);
            return res;
        }
    }

    return computeFromTelemetry(telemetry, state);
}

bool writeSendcmdFile(const QString &filePath,
                      const QVector<EulerAngles> &euler,
                      double fps,
                      QString *errorOut)
{
    if (fps <= 0.0) {
        if (errorOut)
            *errorOut = QStringLiteral("Invalid video frame rate for sendcmd generation.");
        return false;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        if (errorOut)
            *errorOut = QStringLiteral("Unable to open sendcmd file for writing: %1").arg(filePath);
        return false;
    }

    const double snappedFps = exactFps(fps);
    QTextStream out(&file);
    out.setRealNumberNotation(QTextStream::FixedNotation);
    out.setRealNumberPrecision(6);

    // v360_vulkan has no reset_rot and applies the inverse rotation: negated angles with rorder=rpy.
    for (int i = 0; i < euler.size(); ++i) {
        const double t = std::max(0.0, (static_cast<double>(i) - 0.5) / snappedFps);
        const EulerAngles &e = euler[i];
        out << t << " v360_vulkan yaw " << (-e.yaw) << ", v360_vulkan pitch " << (-e.pitch)
            << ", v360_vulkan roll " << (-e.roll) << ";\n";
    }
    out.flush();
    return file.error() == QFileDevice::NoError;
}

} // namespace GpmfEuler

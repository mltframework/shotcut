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

#include "gpmf/gpmfeuler.h"
#include "gpmf/gpmfmp4reader.h"

#include <QByteArray>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <array>
#include <cmath>
#include <cstring>

namespace {

constexpr double kPi = 3.14159265358979323846;

using Mat3 = std::array<std::array<double, 3>, 3>;

Mat3 matMul(const Mat3 &a, const Mat3 &b)
{
    Mat3 c{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k)
                c[i][j] += a[i][k] * b[k][j];
    return c;
}

Mat3 eulerYXZToMat(const GpmfEuler::EulerAngles &e)
{
    const double yr = e.yaw * kPi / 180.0;
    const double pr = e.pitch * kPi / 180.0;
    const double rr = e.roll * kPi / 180.0;
    const Mat3 ry{{
        {std::cos(yr), 0.0, std::sin(yr)},
        {0.0, 1.0, 0.0},
        {-std::sin(yr), 0.0, std::cos(yr)},
    }};
    const Mat3 rx{{
        {1.0, 0.0, 0.0},
        {0.0, std::cos(pr), -std::sin(pr)},
        {0.0, std::sin(pr), std::cos(pr)},
    }};
    const Mat3 rz{{
        {std::cos(rr), -std::sin(rr), 0.0},
        {std::sin(rr), std::cos(rr), 0.0},
        {0.0, 0.0, 1.0},
    }};
    return matMul(matMul(ry, rx), rz);
}

Mat3 quatToMat(const GpmfEuler::Quat &q)
{
    double x = q.x, y = q.y, z = q.z, w = q.w;
    const double n = std::sqrt(x * x + y * y + z * z + w * w);
    x /= n;
    y /= n;
    z /= n;
    w /= n;
    return {{
        {1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y - z * w), 2.0 * (x * z + y * w)},
        {2.0 * (x * y + z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z - x * w)},
        {2.0 * (x * z - y * w), 2.0 * (y * z + x * w), 1.0 - 2.0 * (x * x + y * y)},
    }};
}

void appendBE32(QByteArray &buf, uint32_t v)
{
    const uint32_t be = qToBigEndian(v);
    buf.append(reinterpret_cast<const char *>(&be), 4);
}

void appendBE64(QByteArray &buf, uint64_t v)
{
    const uint64_t be = qToBigEndian(v);
    buf.append(reinterpret_cast<const char *>(&be), 8);
}

void appendBE16(QByteArray &buf, int16_t v)
{
    const int16_t be = qToBigEndian(v);
    buf.append(reinterpret_cast<const char *>(&be), 2);
}

QByteArray makeBox(const char (&tag)[5], const QByteArray &content)
{
    QByteArray out;
    appendBE32(out, static_cast<uint32_t>(8 + content.size()));
    out.append(tag, 4);
    out.append(content);
    return out;
}

QByteArray makeGpmfKlv(
    const char (&tag)[5], char type, uint8_t structSize, uint16_t repeat, const QByteArray &data)
{
    QByteArray out;
    out.append(tag, 4);
    out.append(type);
    out.append(static_cast<char>(structSize));
    const uint16_t repBE = qToBigEndian(repeat);
    out.append(reinterpret_cast<const char *>(&repBE), 2);
    out.append(data);
    while (out.size() % 4 != 0)
        out.append('\0');
    return out;
}

GpmfEuler::Telemetry makeSyntheticTelemetry(int frames = 60)
{
    GpmfEuler::Telemetry t;
    t.fps = 30000.0 / 1001.0;
    t.videoFrames = static_cast<uint32_t>(frames);
    for (int i = 0; i < frames; ++i) {
        const float a = static_cast<float>(i) * 0.03f;
        const float yaw = 0.4f * std::sin(a);
        const float pitch = 0.15f * std::cos(a * 1.3f);
        const float roll = 0.1f * std::sin(a * 2.0f);
        // Simple unit quaternion from axis angles.
        const float cy = std::cos(yaw * 0.5f), sy = std::sin(yaw * 0.5f);
        const float cp = std::cos(pitch * 0.5f), sp = std::sin(pitch * 0.5f);
        const float cr = std::cos(roll * 0.5f), sr = std::sin(roll * 0.5f);
        t.cori.append({
            cy * sp * cr + sy * cp * sr,
            sy * cp * cr - cy * sp * sr,
            cy * cp * sr - sy * sp * cr,
            cy * cp * cr + sy * sp * sr,
        });
        t.iori.append({0.0f, 0.0f, 0.0f, 1.0f});
        t.grav.append({0.05f * std::sin(a), 0.99f, 0.05f * std::cos(a)});
    }
    return t;
}

} // namespace

class TestGpmf360 : public QObject
{
    Q_OBJECT

private slots:
    void quatToEulerMatchesMatrix()
    {
        const QVector<GpmfEuler::Quat> cases = {
            {0.0f, 0.0f, 0.0f, 1.0f},
            {0.0f, std::sin(0.5f * 0.7f), 0.0f, std::cos(0.5f * 0.7f)},
            {std::sin(0.5f * -0.4f), 0.0f, 0.0f, std::cos(0.5f * -0.4f)},
            {0.0f, 0.0f, std::sin(0.5f * 1.1f), std::cos(0.5f * 1.1f)},
            {0.2f, -0.35f, 0.45f, 0.79f},
            {-0.5f, 0.5f, -0.5f, 0.5f},
            // Gimbal lock +90 deg pitch
            {std::sqrt(0.5f), 0.0f, 0.0f, std::sqrt(0.5f)},
            // Gimbal lock -90 deg pitch
            {-std::sqrt(0.5f), 0.0f, 0.0f, std::sqrt(0.5f)},
        };

        for (const GpmfEuler::Quat &q : cases) {
            const GpmfEuler::EulerAngles e = GpmfEuler::quatToEulerYXZ(q);
            const Mat3 mQ = quatToMat(q);
            const Mat3 mE = eulerYXZToMat(e);
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    QVERIFY2(std::abs(mQ[r][c] - mE[r][c]) < 1e-6,
                             qPrintable(QStringLiteral("Mismatch at [%1][%2]: %3 vs %4")
                                            .arg(r)
                                            .arg(c)
                                            .arg(mQ[r][c])
                                            .arg(mE[r][c])));
                }
            }
        }
    }

    void allFiveStatesProduceExpectedOutput()
    {
        const GpmfEuler::Telemetry t = makeSyntheticTelemetry(60);

        const auto allOff = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::AllOff);
        QVERIFY(allOff.ok);
        QCOMPARE(allOff.euler.size(), 60);
        for (const auto &e : allOff.euler) {
            QCOMPARE(e.yaw, 0.0);
            QCOMPARE(e.pitch, 0.0);
            QCOMPARE(e.roll, 0.0);
        }

        const auto anti = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::AntiShake);
        const auto world = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::WorldLock);
        const auto horizon = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::HorizonLevel);
        const auto allOn = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::AllOn);

        for (const auto *r : {&anti, &world, &horizon, &allOn}) {
            QVERIFY(r->ok);
            QCOMPARE(r->euler.size(), 60);
            for (const auto &e : r->euler) {
                QVERIFY(std::isfinite(e.yaw));
                QVERIFY(std::isfinite(e.pitch));
                QVERIFY(std::isfinite(e.roll));
            }
        }
        // Modes should produce distinct trajectories on non-trivial motion.
        QVERIFY(std::abs(horizon.euler[30].yaw - world.euler[30].yaw) > 1e-3
                || std::abs(horizon.euler[30].pitch - world.euler[30].pitch) > 1e-3);
        QVERIFY(std::abs(allOn.euler[30].yaw - horizon.euler[30].yaw) > 1e-3
                || std::abs(allOn.euler[30].roll - horizon.euler[30].roll) > 1e-3);
    }

    void gravZeroFallsBackToAntiShake()
    {
        GpmfEuler::Telemetry t = makeSyntheticTelemetry(30);
        t.grav.fill({0.0f, 0.0f, 0.0f});

        const auto expected = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::AntiShake);
        const auto fallback = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::HorizonLevel);
        QVERIFY(expected.ok);
        QVERIFY(fallback.ok);
        QVERIFY(!fallback.warning.isEmpty());
        for (int i = 0; i < expected.euler.size(); ++i) {
            QCOMPARE(fallback.euler[i].yaw, expected.euler[i].yaw);
            QCOMPARE(fallback.euler[i].pitch, expected.euler[i].pitch);
            QCOMPARE(fallback.euler[i].roll, expected.euler[i].roll);
        }
    }

    void fsfbIgnoresIori()
    {
        GpmfEuler::Telemetry t = makeSyntheticTelemetry(20);
        t.iori.fill({0.0f, 0.0f, 0.0f, 0.0f});
        const auto failed = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::WorldLock);
        QVERIFY(!failed.ok);

        t.fsfb = true;
        const auto ok = GpmfEuler::computeFromTelemetry(t, GpmfEuler::State::WorldLock);
        QVERIFY(ok.ok);
        QCOMPARE(ok.euler.size(), 20);
    }

    void exactFpsAndSendcmdFormat()
    {
        QVERIFY(std::abs(GpmfEuler::exactFps(29.97) - (30000.0 / 1001.0)) < 1e-12);
        QVERIFY(std::abs(GpmfEuler::exactFps(59.94) - (60000.0 / 1001.0)) < 1e-12);
        QCOMPARE(GpmfEuler::exactFps(25.0), 25.0);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cmdPath = dir.filePath(QStringLiteral("cmds.txt"));
        const QVector<GpmfEuler::EulerAngles> euler = {
            {10.5, -2.25, 3.0},
            {-1.0, 4.0, -0.5},
        };
        QString err;
        QVERIFY(GpmfEuler::writeSendcmdFile(cmdPath, euler, 30.0, &err));

        QFile f(cmdPath);
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
        const QStringList lines = QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 2);
        QCOMPARE(lines[0],
                 QStringLiteral("0.000000 v360_vulkan yaw -10.500000, v360_vulkan pitch 2.250000, "
                                "v360_vulkan roll -3.000000;"));
        // Frame 1 timestamp = (1 - 0.5) / 30 = 0.016667
        QVERIFY(lines[1].startsWith(QStringLiteral("0.016667 v360_vulkan yaw 1.000000,")));
    }

    void syntheticMp4WithCo64AndUdta()
    {
        // Build a synthetic GPMF payload with 4 frames of CORI, IORI, GRAV.
        QByteArray scalData;
        appendBE16(scalData, 32767);
        const QByteArray scalKlv = makeGpmfKlv("SCAL", 's', 2, 1, scalData);

        QByteArray coriData, ioriData, gravData;
        for (int i = 0; i < 4; ++i) {
            appendBE16(coriData, 32767);
            appendBE16(coriData, static_cast<int16_t>(i * 100));
            appendBE16(coriData, 0);
            appendBE16(coriData, 0);

            appendBE16(ioriData, 32767);
            appendBE16(ioriData, 0);
            appendBE16(ioriData, 0);
            appendBE16(ioriData, 0);

            appendBE16(gravData, 0);
            appendBE16(gravData, 32767);
            appendBE16(gravData, 0);
        }

        const QByteArray strmCori = makeGpmfKlv("STRM",
                                                0,
                                                1,
                                                static_cast<uint16_t>(scalKlv.size() + 8
                                                                      + coriData.size()),
                                                scalKlv + makeGpmfKlv("CORI", 's', 8, 4, coriData));
        const QByteArray strmIori = makeGpmfKlv("STRM",
                                                0,
                                                1,
                                                static_cast<uint16_t>(scalKlv.size() + 8
                                                                      + ioriData.size()),
                                                scalKlv + makeGpmfKlv("IORI", 's', 8, 4, ioriData));
        const QByteArray strmGrav = makeGpmfKlv("STRM",
                                                0,
                                                1,
                                                static_cast<uint16_t>(scalKlv.size() + 8
                                                                      + gravData.size()),
                                                scalKlv + makeGpmfKlv("GRAV", 's', 6, 4, gravData));
        const QByteArray devcBody = strmCori + strmIori + strmGrav;
        const QByteArray gpmfPayload
            = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(devcBody.size()), devcBody);

        // UDTA GPMF with PRJT=FSFB and RATE=5X
        const QByteArray prjtKlv = makeGpmfKlv("PRJT", 'F', 4, 1, QByteArray("FSFB", 4));
        const QByteArray rateKlv = makeGpmfKlv("RATE", 'c', 1, 2, QByteArray("5X", 2));
        const QByteArray udtaDevcBody = prjtKlv + rateKlv;
        const QByteArray udtaGpmf
            = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(udtaDevcBody.size()), udtaDevcBody);

        const QByteArray ftyp = makeBox("ftyp", QByteArray("mp41\0\0\0\0mp41", 12));
        const QByteArray mdat = makeBox("mdat", gpmfPayload);
        const uint64_t payloadOffset = static_cast<uint64_t>(ftyp.size()) + 8;

        // Video track: timescale=90000, delta=3003, 4 frames -> 29.97 fps
        QByteArray mdhdVideo(24, '\0');
        {
            const uint32_t ts = qToBigEndian<uint32_t>(90000);
            std::memcpy(mdhdVideo.data() + 12, &ts, 4);
        }
        QByteArray hdlrVideo(12, '\0');
        std::memcpy(hdlrVideo.data() + 8, "vide", 4);
        QByteArray sttsVideo;
        appendBE32(sttsVideo, 0);
        appendBE32(sttsVideo, 1);
        appendBE32(sttsVideo, 4);
        appendBE32(sttsVideo, 3003);
        const QByteArray trakVideo
            = makeBox("trak",
                      makeBox("mdia",
                              makeBox("mdhd", mdhdVideo) + makeBox("hdlr", hdlrVideo)
                                  + makeBox("minf", makeBox("stbl", makeBox("stts", sttsVideo)))));

        // Meta track (gpmd) using co64
        QByteArray hdlrMeta(12, '\0');
        std::memcpy(hdlrMeta.data() + 8, "meta", 4);
        QByteArray stsdMeta;
        appendBE32(stsdMeta, 0);
        appendBE32(stsdMeta, 1);
        appendBE32(stsdMeta, 8);
        stsdMeta.append("gpmd", 4);
        QByteArray stszMeta;
        appendBE32(stszMeta, 0);
        appendBE32(stszMeta, static_cast<uint32_t>(gpmfPayload.size()));
        appendBE32(stszMeta, 1);
        QByteArray stscMeta;
        appendBE32(stscMeta, 0);
        appendBE32(stscMeta, 1);
        appendBE32(stscMeta, 1);
        appendBE32(stscMeta, 1);
        appendBE32(stscMeta, 1);
        QByteArray co64Meta;
        appendBE32(co64Meta, 0);
        appendBE32(co64Meta, 1);
        appendBE64(co64Meta, payloadOffset);
        const QByteArray trakMeta
            = makeBox("trak",
                      makeBox("mdia",
                              makeBox("hdlr", hdlrMeta)
                                  + makeBox("minf",
                                            makeBox("stbl",
                                                    makeBox("stsd", stsdMeta)
                                                        + makeBox("stsz", stszMeta)
                                                        + makeBox("stsc", stscMeta)
                                                        + makeBox("co64", co64Meta)))));

        const QByteArray udta = makeBox("udta", makeBox("GPMF", udtaGpmf));
        const QByteArray moov = makeBox("moov", trakVideo + trakMeta + udta);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString mp4Path = dir.filePath(QStringLiteral("test.360"));
        QFile f(mp4Path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(ftyp + mdat + moov);
        f.close();

        GpmfMp4Reader reader;
        QString err;
        QVERIFY2(reader.open(mp4Path, &err), qPrintable(err));
        QCOMPARE(reader.videoFpsNum(), 90000u);
        QCOMPARE(reader.videoFpsDen(), 3003u);
        QCOMPARE(reader.videoFrames(), 4u);
        QCOMPARE(reader.payloadCount(), 1);
        QVERIFY(!reader.udtaGpmf().isEmpty());

        const auto res = GpmfEuler::computeFromFile(mp4Path, GpmfEuler::State::HorizonLevel);
        QVERIFY2(res.ok, qPrintable(res.error));
        QCOMPARE(res.euler.size(), 4);
        QVERIFY(std::abs(GpmfEuler::exactFps(res.fps) - (30000.0 / 1001.0)) < 1e-9);
    }

    void variableStszAndMultiChunkStsc()
    {
        auto buildPayload = [](int frames, int16_t startX, const QByteArray &coriScalOverride = {}) {
            QByteArray scalData;
            appendBE16(scalData, 32767);
            const QByteArray scalKlv = makeGpmfKlv("SCAL", 's', 2, 1, scalData);
            const QByteArray coriScal = coriScalOverride.isEmpty() ? scalKlv : coriScalOverride;
            QByteArray coriData, ioriData, gravData;
            for (int i = 0; i < frames; ++i) {
                appendBE16(coriData, 32767);
                appendBE16(coriData, static_cast<int16_t>(startX + i * 50));
                appendBE16(coriData, 0);
                appendBE16(coriData, 0);
                appendBE16(ioriData, 32767);
                appendBE16(ioriData, 0);
                appendBE16(ioriData, 0);
                appendBE16(ioriData, 0);
                appendBE16(gravData, 0);
                appendBE16(gravData, 32767);
                appendBE16(gravData, 0);
            }
            const QByteArray strmCori = makeGpmfKlv(
                "STRM",
                0,
                1,
                static_cast<uint16_t>(coriScal.size() + 8 + coriData.size()),
                coriScal + makeGpmfKlv("CORI", 's', 8, static_cast<uint16_t>(frames), coriData));
            const QByteArray strmIori = makeGpmfKlv(
                "STRM",
                0,
                1,
                static_cast<uint16_t>(scalKlv.size() + 8 + ioriData.size()),
                scalKlv + makeGpmfKlv("IORI", 's', 8, static_cast<uint16_t>(frames), ioriData));
            const QByteArray strmGrav = makeGpmfKlv(
                "STRM",
                0,
                1,
                static_cast<uint16_t>(scalKlv.size() + 8 + gravData.size()),
                scalKlv + makeGpmfKlv("GRAV", 's', 6, static_cast<uint16_t>(frames), gravData));
            const QByteArray body = strmCori + strmIori + strmGrav;
            return makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(body.size()), body);
        };

        // 3 variable-size payloads across 2 chunks (chunk 1 has 2 samples, chunk 2 has 1 sample).
        const QByteArray p0 = buildPayload(2, 0);
        const QByteArray p1 = buildPayload(3, 100);
        const QByteArray p2 = buildPayload(1, 250);
        const QByteArray pad("PADDING!", 8);

        const QByteArray ftyp = makeBox("ftyp", QByteArray("mp41\0\0\0\0mp41", 12));
        const QByteArray mdat = makeBox("mdat", p0 + p1 + pad + p2);
        const uint32_t chunk0Off = static_cast<uint32_t>(ftyp.size() + 8);
        const uint32_t chunk1Off = chunk0Off
                                   + static_cast<uint32_t>(p0.size() + p1.size() + pad.size());

        QByteArray mdhdVideo(24, '\0');
        {
            const uint32_t ts = qToBigEndian<uint32_t>(30000);
            std::memcpy(mdhdVideo.data() + 12, &ts, 4);
        }
        QByteArray hdlrVideo(12, '\0');
        std::memcpy(hdlrVideo.data() + 8, "vide", 4);
        QByteArray sttsVideo;
        appendBE32(sttsVideo, 0);
        appendBE32(sttsVideo, 2);
        appendBE32(sttsVideo, 1);
        appendBE32(sttsVideo, 500); // atypical first frame
        appendBE32(sttsVideo, 5);
        appendBE32(sttsVideo, 1001); // dominant 29.97 fps
        const QByteArray trakVideo
            = makeBox("trak",
                      makeBox("mdia",
                              makeBox("mdhd", mdhdVideo) + makeBox("hdlr", hdlrVideo)
                                  + makeBox("minf", makeBox("stbl", makeBox("stts", sttsVideo)))));

        QByteArray hdlrMeta(12, '\0');
        std::memcpy(hdlrMeta.data() + 8, "meta", 4);
        QByteArray stsdMeta;
        appendBE32(stsdMeta, 0);
        appendBE32(stsdMeta, 1);
        appendBE32(stsdMeta, 8);
        stsdMeta.append("gpmd", 4);
        QByteArray stszMeta;
        appendBE32(stszMeta, 0);
        appendBE32(stszMeta, 0); // variable per-sample sizes
        appendBE32(stszMeta, 3);
        appendBE32(stszMeta, static_cast<uint32_t>(p0.size()));
        appendBE32(stszMeta, static_cast<uint32_t>(p1.size()));
        appendBE32(stszMeta, static_cast<uint32_t>(p2.size()));
        QByteArray stscMeta;
        appendBE32(stscMeta, 0);
        appendBE32(stscMeta, 2);
        appendBE32(stscMeta, 1);
        appendBE32(stscMeta, 2);
        appendBE32(stscMeta, 1);
        appendBE32(stscMeta, 2);
        appendBE32(stscMeta, 1);
        appendBE32(stscMeta, 1);
        QByteArray stcoMeta;
        appendBE32(stcoMeta, 0);
        appendBE32(stcoMeta, 2);
        appendBE32(stcoMeta, chunk0Off);
        appendBE32(stcoMeta, chunk1Off);
        const QByteArray trakMeta
            = makeBox("trak",
                      makeBox("mdia",
                              makeBox("hdlr", hdlrMeta)
                                  + makeBox("minf",
                                            makeBox("stbl",
                                                    makeBox("stsd", stsdMeta)
                                                        + makeBox("stsz", stszMeta)
                                                        + makeBox("stsc", stscMeta)
                                                        + makeBox("stco", stcoMeta)))));

        const QByteArray moov = makeBox("moov", trakVideo + trakMeta);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString mp4Path = dir.filePath(QStringLiteral("multichunk.360"));
        QFile f(mp4Path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(ftyp + mdat + moov);
        f.close();

        GpmfMp4Reader reader;
        QString err;
        QVERIFY2(reader.open(mp4Path, &err), qPrintable(err));
        QCOMPARE(reader.payloadCount(), 3);
        QCOMPARE(reader.videoFrames(), 6u);
        QCOMPARE(reader.videoFpsNum(), 30000u);
        QCOMPARE(reader.videoFpsDen(), 1001u);

        const auto res = GpmfEuler::computeFromFile(mp4Path, GpmfEuler::State::AllOn);
        QVERIFY2(res.ok, qPrintable(res.error));
        QCOMPARE(res.euler.size(), 6);

        // Corrupt the middle payload (invalid GPMF header) and verify extraction aborts rather
        // than skipping it and shifting subsequent timestamps onto earlier frames.
        QByteArray badBytes = ftyp + mdat + moov;
        const int p1Offset = static_cast<int>(chunk0Off) + p0.size();
        badBytes.replace(p1Offset, p1.size(), QByteArray(p1.size(), '\xFF'));
        const QString badPath = dir.filePath(QStringLiteral("corrupt_payload.360"));
        QFile bf(badPath);
        QVERIFY(bf.open(QIODevice::WriteOnly));
        bf.write(badBytes);
        bf.close();
        const auto badRes = GpmfEuler::computeFromFile(badPath, GpmfEuler::State::AllOn);
        QVERIFY(!badRes.ok);

        auto writeMetaMp4 = [&](const QString &name,
                                const QByteArray &mdatBody,
                                const QByteArray &stszBox,
                                const QByteArray &stscBox,
                                const QByteArray &stcoBox) {
            const QByteArray trakMetaX
                = makeBox("trak",
                          makeBox("mdia",
                                  makeBox("hdlr", hdlrMeta)
                                      + makeBox("minf",
                                                makeBox("stbl",
                                                        makeBox("stsd", stsdMeta) + stszBox
                                                            + stscBox + stcoBox))));
            const QString outPath = dir.filePath(name);
            QFile f(outPath);
            if (!f.open(QIODevice::WriteOnly))
                return QString();
            f.write(ftyp + makeBox("mdat", mdatBody) + makeBox("moov", trakVideo + trakMetaX));
            f.close();
            return outPath;
        };
        const uint32_t singleMdatOff = static_cast<uint32_t>(ftyp.size()) + 8;

        // Corrupt SCAL on a single CORI record (1-sample CORI drop would otherwise be tolerated by
        // the <= 2 sample-count allowance) and verify GPMF_ScaledData failure aborts extraction.
        {
            QByteArray badScalData;
            appendBE16(badScalData, 32767);
            appendBE16(badScalData, 32767);
            const QByteArray badScalKlv = makeGpmfKlv("SCAL", 's', 2, 2, badScalData);
            const QByteArray pBadScal = buildPayload(1, 0, badScalKlv);

            QByteArray stsz2, stsc2, stco2;
            appendBE32(stsz2, 0);
            appendBE32(stsz2, 0);
            appendBE32(stsz2, 2);
            appendBE32(stsz2, static_cast<uint32_t>(p0.size()));
            appendBE32(stsz2, static_cast<uint32_t>(pBadScal.size()));
            appendBE32(stsc2, 0);
            appendBE32(stsc2, 1);
            appendBE32(stsc2, 1);
            appendBE32(stsc2, 2);
            appendBE32(stsc2, 1);
            appendBE32(stco2, 0);
            appendBE32(stco2, 1);
            appendBE32(stco2, singleMdatOff);
            const QString badScalPath = writeMetaMp4(QStringLiteral("bad_scal.360"),
                                                     p0 + pBadScal,
                                                     makeBox("stsz", stsz2),
                                                     makeBox("stsc", stsc2),
                                                     makeBox("stco", stco2));
            QVERIFY(!badScalPath.isEmpty());
            const auto badScalRes = GpmfEuler::computeFromFile(badScalPath, GpmfEuler::State::AllOn);
            QVERIFY(!badScalRes.ok);
            QVERIFY2(badScalRes.error.contains(QStringLiteral("Failed to decode GPMF telemetry")),
                     qPrintable(badScalRes.error));
        }

        // Out-of-bounds sample, uniform-stsz sample count exceeding file size, and truncated stsc
        // must all fail open() with "invalid sample layout" rather than returning partial lists.
        {
            QByteArray stszOob, stsc2, stco1;
            appendBE32(stszOob, 0);
            appendBE32(stszOob, 0);
            appendBE32(stszOob, 2);
            appendBE32(stszOob, static_cast<uint32_t>(p0.size()));
            appendBE32(stszOob, 100000u);
            appendBE32(stsc2, 0);
            appendBE32(stsc2, 1);
            appendBE32(stsc2, 1);
            appendBE32(stsc2, 2);
            appendBE32(stsc2, 1);
            appendBE32(stco1, 0);
            appendBE32(stco1, 1);
            appendBE32(stco1, singleMdatOff);

            auto assertInvalidLayout = [](const QString &path) {
                QVERIFY(!path.isEmpty());
                GpmfMp4Reader r;
                QString e;
                QVERIFY(!r.open(path, &e));
                QVERIFY2(e.contains(QStringLiteral("invalid sample layout")), qPrintable(e));
            };

            assertInvalidLayout(writeMetaMp4(QStringLiteral("oob_sample.360"),
                                             p0,
                                             makeBox("stsz", stszOob),
                                             makeBox("stsc", stsc2),
                                             makeBox("stco", stco1)));

            // Uniform stsz: 3 samples of 1000 bytes in a <2500-byte file (must not clamp to 2).
            QByteArray stszUniform, stsc3;
            appendBE32(stszUniform, 0);
            appendBE32(stszUniform, 1000u);
            appendBE32(stszUniform, 3u);
            appendBE32(stsc3, 0);
            appendBE32(stsc3, 1);
            appendBE32(stsc3, 1);
            appendBE32(stsc3, 3);
            appendBE32(stsc3, 1);
            assertInvalidLayout(writeMetaMp4(QStringLiteral("uniform_oob.360"),
                                             QByteArray(2000, '\0'),
                                             makeBox("stsz", stszUniform),
                                             makeBox("stsc", stsc3),
                                             makeBox("stco", stco1)));

            // Truncated stsc (declares 2 entries but box only holds header) must not fall back to 1.
            QByteArray stsz1, stscTrunc;
            appendBE32(stsz1, 0);
            appendBE32(stsz1, static_cast<uint32_t>(p0.size()));
            appendBE32(stsz1, 1u);
            appendBE32(stscTrunc, 0);
            appendBE32(stscTrunc, 2u);
            assertInvalidLayout(writeMetaMp4(QStringLiteral("trunc_stsc.360"),
                                             p0,
                                             makeBox("stsz", stsz1),
                                             makeBox("stsc", stscTrunc),
                                             makeBox("stco", stco1)));

            // Missing stsc box must fail rather than defaulting to 1 sample per chunk.
            assertInvalidLayout(writeMetaMp4(QStringLiteral("missing_stsc.360"),
                                             p0,
                                             makeBox("stsz", stsz1),
                                             QByteArray(),
                                             makeBox("stco", stco1)));

            // Empty stsc box (entry_count == 0) must fail.
            QByteArray stscEmpty;
            appendBE32(stscEmpty, 0);
            appendBE32(stscEmpty, 0u);
            assertInvalidLayout(writeMetaMp4(QStringLiteral("empty_stsc.360"),
                                             p0,
                                             makeBox("stsz", stsz1),
                                             makeBox("stsc", stscEmpty),
                                             makeBox("stco", stco1)));

            // stsc whose first entry starts at chunk 2 (instead of 1) must fail.
            QByteArray stscFirstChunk2;
            appendBE32(stscFirstChunk2, 0);
            appendBE32(stscFirstChunk2, 1u);
            appendBE32(stscFirstChunk2, 2u);
            appendBE32(stscFirstChunk2, 1u);
            appendBE32(stscFirstChunk2, 1u);
            assertInvalidLayout(writeMetaMp4(QStringLiteral("stsc_first_chunk_2.360"),
                                             p0,
                                             makeBox("stsz", stsz1),
                                             makeBox("stsc", stscFirstChunk2),
                                             makeBox("stco", stco1)));

            // stsc with non-increasing firstChunk (1, 1) must fail.
            QByteArray stscNonInc;
            appendBE32(stscNonInc, 0);
            appendBE32(stscNonInc, 2u);
            appendBE32(stscNonInc, 1u);
            appendBE32(stscNonInc, 1u);
            appendBE32(stscNonInc, 1u);
            appendBE32(stscNonInc, 1u);
            appendBE32(stscNonInc, 1u);
            appendBE32(stscNonInc, 1u);
            assertInvalidLayout(writeMetaMp4(QStringLiteral("stsc_non_increasing.360"),
                                             p0,
                                             makeBox("stsz", stsz1),
                                             makeBox("stsc", stscNonInc),
                                             makeBox("stco", stco1)));

            // stsc with zero samplesPerChunk must fail.
            QByteArray stscZeroSamples;
            appendBE32(stscZeroSamples, 0);
            appendBE32(stscZeroSamples, 1u);
            appendBE32(stscZeroSamples, 1u);
            appendBE32(stscZeroSamples, 0u);
            appendBE32(stscZeroSamples, 1u);
            assertInvalidLayout(writeMetaMp4(QStringLiteral("stsc_zero_samples.360"),
                                             p0,
                                             makeBox("stsz", stsz1),
                                             makeBox("stsc", stscZeroSamples),
                                             makeBox("stco", stco1)));
        }

        // STRM containing only CORI/IORI/GRAV (no preceding SCAL/metadata child) must be found
        // by GPMF_SeekToSamples() without skipping the first child.
        {
            QByteArray coriData, ioriData, gravData;
            for (int i = 0; i < 6; ++i) {
                appendBE16(coriData, 1);
                appendBE16(coriData, 0);
                appendBE16(coriData, 0);
                appendBE16(coriData, 0);
                appendBE16(ioriData, 1);
                appendBE16(ioriData, 0);
                appendBE16(ioriData, 0);
                appendBE16(ioriData, 0);
                appendBE16(gravData, 0);
                appendBE16(gravData, 1);
                appendBE16(gravData, 0);
            }
            const QByteArray coriKlv = makeGpmfKlv("CORI", 's', 8, 6, coriData);
            const QByteArray ioriKlv = makeGpmfKlv("IORI", 's', 8, 6, ioriData);
            const QByteArray gravKlv = makeGpmfKlv("GRAV", 's', 6, 6, gravData);
            const QByteArray strmCori
                = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(coriKlv.size()), coriKlv);
            const QByteArray strmIori
                = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(ioriKlv.size()), ioriKlv);
            const QByteArray strmGrav
                = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(gravKlv.size()), gravKlv);
            const QByteArray body = strmCori + strmIori + strmGrav;
            const QByteArray payloadOnly
                = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(body.size()), body);

            QByteArray stszSingle, stscSingle, stcoSingle;
            appendBE32(stszSingle, 0);
            appendBE32(stszSingle, static_cast<uint32_t>(payloadOnly.size()));
            appendBE32(stszSingle, 1u);
            appendBE32(stscSingle, 0);
            appendBE32(stscSingle, 1u);
            appendBE32(stscSingle, 1u);
            appendBE32(stscSingle, 1u);
            appendBE32(stscSingle, 1u);
            appendBE32(stcoSingle, 0);
            appendBE32(stcoSingle, 1u);
            appendBE32(stcoSingle, singleMdatOff);

            const QString singleChildPath = writeMetaMp4(QStringLiteral("strm_single_child.360"),
                                                         payloadOnly,
                                                         makeBox("stsz", stszSingle),
                                                         makeBox("stsc", stscSingle),
                                                         makeBox("stco", stcoSingle));
            QVERIFY(!singleChildPath.isEmpty());
            const auto singleChildRes = GpmfEuler::computeFromFile(singleChildPath,
                                                                   GpmfEuler::State::AllOn);
            QVERIFY2(singleChildRes.ok, qPrintable(singleChildRes.error));
            QCOMPARE(singleChildRes.euler.size(), 6);
        }

        // Consecutive same-key CORI/IORI/GRAV records inside a single STRM (including an empty
        // repeat=0 record and a mid-stream SCAL update) must all be decoded.
        {
            QByteArray coriA, coriB, ioriA, ioriB, gravA, gravB;
            for (int i = 0; i < 2; ++i) {
                appendBE16(coriA, 100);
                appendBE16(coriA, 0);
                appendBE16(coriA, 0);
                appendBE16(coriA, 0);
                appendBE16(ioriA, 1);
                appendBE16(ioriA, 0);
                appendBE16(ioriA, 0);
                appendBE16(ioriA, 0);
                appendBE16(gravA, 0);
                appendBE16(gravA, 1);
                appendBE16(gravA, 0);
            }
            for (int i = 0; i < 4; ++i) {
                appendBE16(coriB, 200);
                appendBE16(coriB, 0);
                appendBE16(coriB, 0);
                appendBE16(coriB, 0);
                appendBE16(ioriB, 1);
                appendBE16(ioriB, 0);
                appendBE16(ioriB, 0);
                appendBE16(ioriB, 0);
                // Tilted gravity (45 deg roll) on the second GRAV record so dropping it changes roll.
                appendBE16(gravB, 100);
                appendBE16(gravB, 100);
                appendBE16(gravB, 0);
            }
            QByteArray scal100, scal200;
            appendBE16(scal100, 100);
            appendBE16(scal200, 200);

            const QByteArray coriBody = makeGpmfKlv("SCAL", 's', 2, 1, scal100)
                                        + makeGpmfKlv("CORI", 's', 8, 0, QByteArray())
                                        + makeGpmfKlv("CORI", 's', 8, 2, coriA)
                                        + makeGpmfKlv("SCAL", 's', 2, 1, scal200)
                                        + makeGpmfKlv("CORI", 's', 8, 4, coriB);
            const QByteArray ioriBody = makeGpmfKlv("IORI", 's', 8, 2, ioriA)
                                        + makeGpmfKlv("IORI", 's', 8, 4, ioriB);
            const QByteArray gravBody = makeGpmfKlv("GRAV", 's', 6, 2, gravA)
                                        + makeGpmfKlv("GRAV", 's', 6, 4, gravB);

            const QByteArray strmCori
                = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(coriBody.size()), coriBody);
            const QByteArray strmIori
                = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(ioriBody.size()), ioriBody);
            const QByteArray strmGrav
                = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(gravBody.size()), gravBody);
            const QByteArray body = strmCori + strmIori + strmGrav;
            const QByteArray payloadMulti
                = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(body.size()), body);

            QByteArray stszMulti, stscMulti, stcoMulti;
            appendBE32(stszMulti, 0);
            appendBE32(stszMulti, static_cast<uint32_t>(payloadMulti.size()));
            appendBE32(stszMulti, 1u);
            appendBE32(stscMulti, 0);
            appendBE32(stscMulti, 1u);
            appendBE32(stscMulti, 1u);
            appendBE32(stscMulti, 1u);
            appendBE32(stscMulti, 1u);
            appendBE32(stcoMulti, 0);
            appendBE32(stcoMulti, 1u);
            appendBE32(stcoMulti, singleMdatOff);

            const QString multiRecPath = writeMetaMp4(QStringLiteral("strm_multi_records.360"),
                                                      payloadMulti,
                                                      makeBox("stsz", stszMulti),
                                                      makeBox("stsc", stscMulti),
                                                      makeBox("stco", stcoMulti));
            QVERIFY(!multiRecPath.isEmpty());
            const auto multiRes = GpmfEuler::computeFromFile(multiRecPath,
                                                             GpmfEuler::State::HorizonLevel);
            QVERIFY2(multiRes.ok, qPrintable(multiRes.error));
            QCOMPARE(multiRes.euler.size(), 6);
            QVERIFY(std::abs(multiRes.euler.last().roll) > 20.0);
        }
    }

    void timewarpRateShortStringsAndEdgeCases()
    {
        // Build a synthetic MP4 with subtle drift across 10 frames so coriFilter triggers when
        // udta RATE is parsed ("5X" -> 2 bytes, "10.5X" -> 5 bytes) vs ignored (no RATE).
        auto buildMp4WithRate = [](const QByteArray &rateBytes) {
            QByteArray scalData;
            appendBE16(scalData, 32767);
            const QByteArray scalKlv = makeGpmfKlv("SCAL", 's', 2, 1, scalData);

            // 10 frames with tiny 0.005 deg/frame yaw drift (< 0.5 deg/s at 30/5 = 6 fps).
            QByteArray coriData, ioriData, gravData;
            for (int i = 0; i < 10; ++i) {
                const double halfAngle = (i * 0.005) * (3.14159265358979323846 / 180.0) * 0.5;
                const int16_t qw = static_cast<int16_t>(std::lround(std::cos(halfAngle) * 32767.0));
                const int16_t qy = static_cast<int16_t>(std::lround(std::sin(halfAngle) * 32767.0));
                appendBE16(coriData, qw);
                appendBE16(coriData, 0);
                appendBE16(coriData, qy);
                appendBE16(coriData, 0);

                appendBE16(ioriData, 32767);
                appendBE16(ioriData, 0);
                appendBE16(ioriData, 0);
                appendBE16(ioriData, 0);

                appendBE16(gravData, 0);
                appendBE16(gravData, 32767);
                appendBE16(gravData, 0);
            }

            const QByteArray strmCori
                = makeGpmfKlv("STRM",
                              0,
                              1,
                              static_cast<uint16_t>(scalKlv.size() + 8 + coriData.size()),
                              scalKlv + makeGpmfKlv("CORI", 's', 8, 10, coriData));
            const QByteArray strmIori
                = makeGpmfKlv("STRM",
                              0,
                              1,
                              static_cast<uint16_t>(scalKlv.size() + 8 + ioriData.size()),
                              scalKlv + makeGpmfKlv("IORI", 's', 8, 10, ioriData));
            const QByteArray strmGrav
                = makeGpmfKlv("STRM",
                              0,
                              1,
                              static_cast<uint16_t>(scalKlv.size() + 8 + gravData.size()),
                              scalKlv + makeGpmfKlv("GRAV", 's', 6, 10, gravData));
            const QByteArray devcBody = strmCori + strmIori + strmGrav;
            const QByteArray gpmfPayload
                = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(devcBody.size()), devcBody);

            const QByteArray ftyp = makeBox("ftyp", QByteArray("mp41\0\0\0\0mp41", 12));
            const QByteArray mdat = makeBox("mdat", gpmfPayload);
            const uint32_t payloadOffset = static_cast<uint32_t>(ftyp.size()) + 8;

            QByteArray mdhdVideo(24, '\0');
            {
                const uint32_t ts = qToBigEndian<uint32_t>(30000);
                std::memcpy(mdhdVideo.data() + 12, &ts, 4);
            }
            QByteArray hdlrVideo(12, '\0');
            std::memcpy(hdlrVideo.data() + 8, "vide", 4);
            QByteArray sttsVideo;
            appendBE32(sttsVideo, 0);
            appendBE32(sttsVideo, 1);
            appendBE32(sttsVideo, 10);
            appendBE32(sttsVideo, 1000);
            const QByteArray trakVideo
                = makeBox("trak",
                          makeBox("mdia",
                                  makeBox("mdhd", mdhdVideo) + makeBox("hdlr", hdlrVideo)
                                      + makeBox("minf",
                                                makeBox("stbl", makeBox("stts", sttsVideo)))));

            QByteArray hdlrMeta(12, '\0');
            std::memcpy(hdlrMeta.data() + 8, "meta", 4);
            QByteArray stsdMeta;
            appendBE32(stsdMeta, 0);
            appendBE32(stsdMeta, 1);
            appendBE32(stsdMeta, 8);
            stsdMeta.append("gpmd", 4);
            QByteArray stszMeta;
            appendBE32(stszMeta, 0);
            appendBE32(stszMeta, static_cast<uint32_t>(gpmfPayload.size()));
            appendBE32(stszMeta, 1);
            QByteArray stscMeta;
            appendBE32(stscMeta, 0);
            appendBE32(stscMeta, 1);
            appendBE32(stscMeta, 1);
            appendBE32(stscMeta, 1);
            appendBE32(stscMeta, 1);
            QByteArray stcoMeta;
            appendBE32(stcoMeta, 0);
            appendBE32(stcoMeta, 1);
            appendBE32(stcoMeta, payloadOffset);
            const QByteArray trakMeta
                = makeBox("trak",
                          makeBox("mdia",
                                  makeBox("hdlr", hdlrMeta)
                                      + makeBox("minf",
                                                makeBox("stbl",
                                                        makeBox("stsd", stsdMeta)
                                                            + makeBox("stsz", stszMeta)
                                                            + makeBox("stsc", stscMeta)
                                                            + makeBox("stco", stcoMeta)))));

            QByteArray udta;
            if (!rateBytes.isEmpty()) {
                const QByteArray rateKlv = makeGpmfKlv("RATE",
                                                       'c',
                                                       1,
                                                       static_cast<uint16_t>(rateBytes.size()),
                                                       rateBytes);
                const QByteArray udtaGpmf
                    = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(rateKlv.size()), rateKlv);
                udta = makeBox("udta", makeBox("GPMF", udtaGpmf));
            }
            const QByteArray moov = makeBox("moov", trakVideo + trakMeta + udta);
            return ftyp + mdat + moov;
        };

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto writeFile = [&](const QString &name, const QByteArray &bytes) -> QString {
            const QString path = dir.filePath(name);
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly))
                return {};
            f.write(bytes);
            f.close();
            return path;
        };

        const QString noRatePath = writeFile(QStringLiteral("norate.360"), buildMp4WithRate({}));
        const QString rate5xPath = writeFile(QStringLiteral("rate5x.360"),
                                             buildMp4WithRate(QByteArray("5X", 2)));
        const QString rate105xPath = writeFile(QStringLiteral("rate105x.360"),
                                               buildMp4WithRate(QByteArray("10.5X", 5)));
        QVERIFY(!noRatePath.isEmpty());
        QVERIFY(!rate5xPath.isEmpty());
        QVERIFY(!rate105xPath.isEmpty());

        const auto rNone = GpmfEuler::computeFromFile(noRatePath, GpmfEuler::State::WorldLock);
        const auto r5x = GpmfEuler::computeFromFile(rate5xPath, GpmfEuler::State::WorldLock);
        const auto r105x = GpmfEuler::computeFromFile(rate105xPath, GpmfEuler::State::WorldLock);
        QVERIFY2(rNone.ok, qPrintable(rNone.error));
        QVERIFY2(r5x.ok, qPrintable(r5x.error));
        QVERIFY2(r105x.ok, qPrintable(r105x.error));

        // Without TimeWarp RATE, coriFilter is disabled so yaw increases linearly across frames.
        // With TimeWarp RATE ("5X" or "10.5X"), steady drift freezes after 5 steady frames.
        QVERIFY(std::abs(rNone.euler.last().yaw - r5x.euler.last().yaw) > 1e-3);
        QVERIFY(std::abs(rNone.euler.last().yaw - r105x.euler.last().yaw) > 1e-3);
        QVERIFY(std::abs(r5x.euler.last().yaw - r5x.euler[5].yaw) < 1e-5);
        QVERIFY(std::abs(r105x.euler.last().yaw - r105x.euler[5].yaw) < 1e-5);

        // TimeWarp with alternating q/-q quaternion signs must still suppress steady drift.
        GpmfEuler::Telemetry twBase;
        twBase.fps = 30.0;
        twBase.videoFrames = 10;
        twBase.timewarpRate = 5.0;
        for (int i = 0; i < 10; ++i) {
            const double halfAngle = (i * 0.005) * (kPi / 180.0) * 0.5;
            twBase.cori.append({0.0f,
                                static_cast<float>(std::sin(halfAngle)),
                                0.0f,
                                static_cast<float>(std::cos(halfAngle))});
            twBase.iori.append({0.0f, 0.0f, 0.0f, 1.0f});
            twBase.grav.append({0.0f, 1.0f, 0.0f});
        }
        GpmfEuler::Telemetry twFlipped = twBase;
        for (int i = 1; i < twFlipped.cori.size(); i += 2) {
            auto &q = twFlipped.cori[i];
            q = {-q.x, -q.y, -q.z, -q.w};
        }
        const auto rTwBase = GpmfEuler::computeFromTelemetry(twBase, GpmfEuler::State::WorldLock);
        const auto rTwFlipped = GpmfEuler::computeFromTelemetry(twFlipped,
                                                                GpmfEuler::State::WorldLock);
        QVERIFY2(rTwBase.ok, qPrintable(rTwBase.error));
        QVERIFY2(rTwFlipped.ok, qPrintable(rTwFlipped.error));
        QVERIFY(std::abs(rTwFlipped.euler.last().yaw - rTwFlipped.euler[5].yaw) < 1e-5);
        QVERIFY(std::abs(rTwBase.euler.last().yaw - rTwFlipped.euler.last().yaw) < 1e-5);

        // Single-frame telemetry must still apply horizon leveling (not empty window -> identity).
        GpmfEuler::Telemetry one;
        one.fps = 30.0;
        one.videoFrames = 1;
        one.cori.append({0.0f, 0.0f, 0.0f, 1.0f});
        one.iori.append({0.0f, 0.0f, 0.0f, 1.0f});
        // Tilted gravity vector (45 deg roll) so horizonQuat is non-identity.
        one.grav.append({0.70710678f, 0.70710678f, 0.0f});
        const auto rOne = GpmfEuler::computeFromTelemetry(one, GpmfEuler::State::HorizonLevel);
        QVERIFY2(rOne.ok, qPrintable(rOne.error));
        QCOMPARE(rOne.euler.size(), 1);
        QVERIFY(std::abs(rOne.euler[0].roll) > 30.0);

        // Huge fps / uint32_t videoFrames must not trigger UB or bypass the missing-sample check.
        GpmfEuler::Telemetry hugeFrames = one;
        hugeFrames.fps = 30.0;
        hugeFrames.videoFrames = 0xFFFFFFFFu;
        const auto rHugeFrames = GpmfEuler::computeFromTelemetry(hugeFrames,
                                                                 GpmfEuler::State::AllOn);
        QVERIFY(!rHugeFrames.ok);

        GpmfEuler::Telemetry hugeFps = one;
        hugeFps.fps = 4294967295.0; // > INT_MAX
        hugeFps.videoFrames = 10;
        const auto rHugeFps = GpmfEuler::computeFromTelemetry(hugeFps, GpmfEuler::State::AllOn);
        QVERIFY2(rHugeFps.ok, qPrintable(rHugeFps.error));
    }

    void antiShakeHemisphereAlignmentAndFinalSampleWindow()
    {
        // Alternating sign-flipped cori quaternions represent identical rotations; AntiShake must
        // align hemispheres before averaging so output matches the unflipped sequence.
        GpmfEuler::Telemetry base;
        base.fps = 30.0;
        base.videoFrames = 6;
        for (int i = 0; i < 6; ++i) {
            const double angle = (10.0 + i * 2.0) * (kPi / 180.0) * 0.5;
            base.cori.append({0.0f,
                              static_cast<float>(std::sin(angle)),
                              0.0f,
                              static_cast<float>(std::cos(angle))});
            base.iori.append({0.0f, 0.0f, 0.0f, 1.0f});
            base.grav.append({0.0f, 1.0f, 0.0f});
        }
        GpmfEuler::Telemetry flipped = base;
        for (int i = 1; i < flipped.cori.size(); i += 2) {
            auto &q = flipped.cori[i];
            q = {-q.x, -q.y, -q.z, -q.w};
        }

        const auto rBase = GpmfEuler::computeFromTelemetry(base, GpmfEuler::State::AntiShake);
        const auto rFlipped = GpmfEuler::computeFromTelemetry(flipped, GpmfEuler::State::AntiShake);
        QVERIFY2(rBase.ok, qPrintable(rBase.error));
        QVERIFY2(rFlipped.ok, qPrintable(rFlipped.error));
        QCOMPARE(rBase.euler.size(), rFlipped.euler.size());
        for (int i = 0; i < rBase.euler.size(); ++i) {
            QVERIFY(std::abs(rBase.euler[i].yaw - rFlipped.euler[i].yaw) < 1e-4);
            QVERIFY(std::abs(rBase.euler[i].pitch - rFlipped.euler[i].pitch) < 1e-4);
            QVERIFY(std::abs(rBase.euler[i].roll - rFlipped.euler[i].roll) < 1e-4);
        }

        // Two-frame input must include states[1] in the smoothing window (m_n - 1).
        GpmfEuler::Telemetry twoSame;
        twoSame.fps = 30.0;
        twoSame.videoFrames = 2;
        twoSame.cori = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
        twoSame.iori = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
        twoSame.grav = {{0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};

        GpmfEuler::Telemetry twoTiltedSecond = twoSame;
        twoTiltedSecond.grav[1] = {0.70710678f, 0.70710678f, 0.0f}; // 45 deg roll on frame 1

        const auto rSame = GpmfEuler::computeFromTelemetry(twoSame, GpmfEuler::State::HorizonLevel);
        const auto rTilted = GpmfEuler::computeFromTelemetry(twoTiltedSecond,
                                                             GpmfEuler::State::HorizonLevel);
        QVERIFY2(rSame.ok, qPrintable(rSame.error));
        QVERIFY2(rTilted.ok, qPrintable(rTilted.error));
        QVERIFY(std::abs(rSame.euler[0].roll) < 1e-4);
        QVERIFY(std::abs(rTilted.euler[1].roll) > 10.0);
    }

    void realSampleFileIfConfigured()
    {
        const QString sample = qEnvironmentVariable("SHOTCUT_TEST_GOPRO360_FILE");
        if (sample.isEmpty() || !QFile::exists(sample))
            QSKIP("Set SHOTCUT_TEST_GOPRO360_FILE to test against a real GoPro .360 file");

        GpmfMp4Reader reader;
        QString err;
        QVERIFY2(reader.open(sample, &err), qPrintable(err));
        QVERIFY(reader.videoFrames() > 0);
        QVERIFY(reader.videoFps() > 0.0);

        const auto res = GpmfEuler::computeFromFile(sample, GpmfEuler::State::HorizonLevel);
        QVERIFY2(res.ok, qPrintable(res.error));
        QVERIFY(!res.euler.isEmpty());
        for (const auto &e : res.euler) {
            QVERIFY(std::isfinite(e.yaw));
            QVERIFY(std::isfinite(e.pitch));
            QVERIFY(std::isfinite(e.roll));
        }
    }
};

QTEST_APPLESS_MAIN(TestGpmf360)
#include "test_gpmf360.moc"

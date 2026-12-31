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

#include "gpmf/gpmfeuler.h"
#include "gpmf/gpmfmp4reader.h"

extern "C" {
#include "gpmf/GPMF_parser.h"
}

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
        auto buildPayload = [](int frames, int16_t startX) {
            QByteArray scalData;
            appendBE16(scalData, 32767);
            const QByteArray scalKlv = makeGpmfKlv("SCAL", 's', 2, 1, scalData);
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
                static_cast<uint16_t>(scalKlv.size() + 8 + coriData.size()),
                scalKlv + makeGpmfKlv("CORI", 's', 8, static_cast<uint16_t>(frames), coriData));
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

    void gpmfNestLimitRejectedWithoutOverflow()
    {
        // Build a GPMF payload nested GPMF_NEST_LIMIT (16) levels deep inside an outer DEVC
        // (so nest_level reaches 16, which must be rejected rather than indexing nest_size[16]).
        QByteArray payload = makeGpmfKlv("TEST", 'L', 4, 1, QByteArray(4, '\0'));
        for (int depth = 0; depth < GPMF_NEST_LIMIT; ++depth) {
            payload = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(payload.size()), payload);
        }
        payload = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(payload.size()), payload);
        while (payload.size() % 4 != 0)
            payload.append('\0');

        GPMF_stream stream = {};
        QCOMPARE(GPMF_Init(&stream,
                           reinterpret_cast<uint32_t *>(payload.data()),
                           static_cast<uint32_t>(payload.size())),
                 GPMF_OK);
        QCOMPARE(GPMF_Validate(&stream, GPMF_RECURSE_LEVELS), GPMF_ERROR_BAD_STRUCTURE);
        QVERIFY(stream.nest_level < GPMF_NEST_LIMIT);

        GPMF_ResetState(&stream);
        QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("TEST"), GPMF_RECURSE_LEVELS),
                 GPMF_ERROR_BAD_STRUCTURE);
        QVERIFY(stream.nest_level < GPMF_NEST_LIMIT);
        GPMF_Free(&stream);
    }

    void gpmfScaledAndCompressedBoundsRejected()
    {
        auto makeStream = [](const QByteArray &strmBody) {
            const QByteArray strm
                = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(strmBody.size()), strmBody);
            QByteArray devc = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(strm.size()), strm);
            while (devc.size() % 4 != 0)
                devc.append('\0');
            return devc;
        };

        // 1. 65-element sample with 65 float SCAL values (260 bytes > 256-byte scal_buffer).
        {
            QByteArray scalBytes(65 * 4, '\0');
            QByteArray dataBytes(65 * 2, '\0');
            QByteArray body = makeGpmfKlv("SCAL", 'f', 4, 65, scalBytes)
                              + makeGpmfKlv("CORI", 's', 130, 1, dataBytes);
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            QVector<double> out(65, 0.0);
            QCOMPARE(GPMF_ScaledData(&stream,
                                     out.data(),
                                     static_cast<uint32_t>(out.size() * sizeof(double)),
                                     0,
                                     1,
                                     GPMF_TYPE_DOUBLE),
                     GPMF_ERROR_MEMORY);
            GPMF_Free(&stream);
        }

        // 2. 6-element sample with 6x6 double MTRX (288 bytes > 256-byte mtrx_buffer).
        {
            QByteArray mtrxBytes(36 * 8, '\0');
            QByteArray dataBytes(6 * 2, '\0');
            QByteArray body = makeGpmfKlv("MTRX", 'd', 48, 6, mtrxBytes)
                              + makeGpmfKlv("CORI", 's', 12, 1, dataBytes);
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            QVector<double> out(6, 0.0);
            QCOMPARE(GPMF_ScaledData(&stream,
                                     out.data(),
                                     static_cast<uint32_t>(out.size() * sizeof(double)),
                                     0,
                                     1,
                                     GPMF_TYPE_DOUBLE),
                     GPMF_ERROR_MEMORY);
            GPMF_Free(&stream);
        }

        // 3. 6-element sample with matching ORIN/ORIO strings and double output (6x6x8 = 288 > 256).
        {
            QByteArray dataBytes(6 * 2, '\0');
            QByteArray body = makeGpmfKlv("ORIN", 'c', 6, 1, QByteArray("ABCDEF", 6))
                              + makeGpmfKlv("ORIO", 'c', 6, 1, QByteArray("ABCDEF", 6))
                              + makeGpmfKlv("CORI", 's', 12, 1, dataBytes);
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            QVector<double> out(6, 0.0);
            QCOMPARE(GPMF_ScaledData(&stream,
                                     out.data(),
                                     static_cast<uint32_t>(out.size() * sizeof(double)),
                                     0,
                                     1,
                                     GPMF_TYPE_DOUBLE),
                     GPMF_ERROR_MEMORY);
            GPMF_Free(&stream);
        }

        // 4. Truncated compressed CORI: declares 2x 8-byte samples but only contains descriptor + 1st sample.
        {
            QByteArray compData;
            compData.append('s');
            compData.append(static_cast<char>(8));
            appendBE16(compData, 2); // uncompressed header: 2 samples of 8 bytes = 16 bytes
            compData.append(QByteArray(8, '\0')); // 1st sample only; missing quantizer & bitstream
            QByteArray body
                = makeGpmfKlv("CORI", '#', static_cast<uint8_t>(compData.size()), 1, compData);
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            uint32_t outBuf[16] = {};
            QCOMPARE(GPMF_Decompress(&stream, outBuf, sizeof(outBuf)), GPMF_ERROR_MEMORY);
            GPMF_Free(&stream);
        }

        // 5. 256-float SCAL record must not narrow to uint8_t(0) and bypass count/buffer checks.
        {
            QByteArray scalBytes(256 * 4, '\0');
            QByteArray dataBytes(4 * 2, '\0');
            QByteArray body = makeGpmfKlv("SCAL", 'f', 4, 256, scalBytes)
                              + makeGpmfKlv("CORI", 's', 8, 1, dataBytes);
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            QVector<double> out(4, 0.0);
            QCOMPARE(GPMF_ScaledData(&stream,
                                     out.data(),
                                     static_cast<uint32_t>(out.size() * sizeof(double)),
                                     0,
                                     1,
                                     GPMF_TYPE_DOUBLE),
                     GPMF_ERROR_SCALE_COUNT);
            GPMF_Free(&stream);
        }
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

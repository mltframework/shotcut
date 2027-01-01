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

#include "spatialmedia/box.h"
#include "spatialmedia/spatialmedia.h"

#include <QByteArray>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <atomic>
#include <cstring>
#include <limits>

namespace {

void appendBE16(QByteArray &buf, uint16_t v)
{
    const uint16_t be = qToBigEndian(v);
    buf.append(reinterpret_cast<const char *>(&be), 2);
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

QByteArray makeBox(const char (&tag)[5], const QByteArray &content)
{
    QByteArray out;
    appendBE32(out, static_cast<uint32_t>(8 + content.size()));
    out.append(tag, 4);
    out.append(content);
    return out;
}

QByteArray makeBox64(const char (&tag)[5], const QByteArray &content)
{
    QByteArray out;
    appendBE32(out, 1u);
    out.append(tag, 4);
    appendBE64(out, static_cast<uint64_t>(16 + content.size()));
    out.append(content);
    return out;
}

} // namespace

class TestSpatialMedia64 : public QObject
{
    Q_OBJECT

private slots:
    void injectSphericalAndSa3dWithCo64And64BitMdat()
    {
        const QByteArray ftyp = makeBox("ftyp", QByteArray("qt  \0\0\0\0qt  ", 12));
        const QByteArray mdatPayload("0123456789ABCDEF0123456789ABCDEF", 32);
        const QByteArray mdat = makeBox64("mdat", mdatPayload);
        const uint64_t origChunkOffset = static_cast<uint64_t>(ftyp.size()) + 16;

        // Video track with co64 chunk offset table.
        QByteArray hdlrVideo(12, '\0');
        std::memcpy(hdlrVideo.data() + 8, "vide", 4);
        QByteArray co64;
        appendBE32(co64, 0);
        appendBE32(co64, 1);
        appendBE64(co64, origChunkOffset);
        const QByteArray trakVideo
            = makeBox("trak",
                      makeBox("mdia",
                              makeBox("hdlr", hdlrVideo)
                                  + makeBox("minf", makeBox("stbl", makeBox("co64", co64)))));

        // 4-channel PCM audio track (fl32 v0 sample description with NO child boxes) -> should still load & get SA3D!
        QByteArray hdlrAudio(12, '\0');
        std::memcpy(hdlrAudio.data() + 8, "soun", 4);
        QByteArray fl32Content(28, '\0');
        // version = 0 at offset 8, channels = 4 at offset 16 (version(2)+rev(2)+vendor(4) = 8..16)
        {
            const uint16_t ch = qToBigEndian<uint16_t>(4);
            std::memcpy(fl32Content.data() + 16, &ch, 2);
        }
        QByteArray stsdAudio;
        appendBE32(stsdAudio, 0);
        appendBE32(stsdAudio, 1);
        stsdAudio.append(makeBox("fl32", fl32Content));
        const QByteArray trakAudio
            = makeBox("trak",
                      makeBox("mdia",
                              makeBox("hdlr", hdlrAudio)
                                  + makeBox("minf", makeBox("stbl", makeBox("stsd", stsdAudio)))));

        const QByteArray moov = makeBox("moov", trakVideo + trakAudio);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString inPath = dir.filePath(QStringLiteral("in.mov"));
        const QString outPath = dir.filePath(QStringLiteral("out.mov"));
        {
            QFile inFile(inPath);
            QVERIFY(inFile.open(QIODevice::WriteOnly));
            inFile.write(ftyp + mdat + moov);
        }

        QVERIFY(SpatialMedia::injectSpherical(inPath.toStdString(), outPath.toStdString()));

        QFile outFile(outPath);
        QVERIFY(outFile.open(QIODevice::ReadOnly));
        const QByteArray outBytes = outFile.readAll();
        QVERIFY(outBytes.contains(
            "<GSpherical:ProjectionType>equirectangular</GSpherical:ProjectionType>"));
        QVERIFY(outBytes.contains("SA3D"));
        QVERIFY(outBytes.contains(mdatPayload));
        // mdat precedes moov, so chunk offset delta must be 0 and co64 entry preserved.
        const int co64Idx = outBytes.indexOf("co64");
        QVERIFY(co64Idx > 0);
        uint64_t savedOffsetBE = 0;
        std::memcpy(&savedOffsetBE, outBytes.constData() + co64Idx + 12, 8);
        QCOMPARE(qFromBigEndian(savedOffsetBE), origChunkOffset);
    }

    void injectSphericalUpdatesCo64WhenMoovPrecedesMdat()
    {
        const QByteArray ftyp = makeBox("ftyp", QByteArray("isom\0\0\0\0isom", 12));
        const QByteArray mdatPayload("ABCDEF0123456789", 16);
        const QByteArray mdat = makeBox("mdat", mdatPayload);

        // Compute initial moov size with placeholder co64.
        QByteArray hdlrVideo(12, '\0');
        std::memcpy(hdlrVideo.data() + 8, "vide", 4);
        auto makeMoov = [&](uint64_t chunkOff) {
            QByteArray co64;
            appendBE32(co64, 0);
            appendBE32(co64, 1);
            appendBE64(co64, chunkOff);
            const QByteArray trakVideo
                = makeBox("trak",
                          makeBox("mdia",
                                  makeBox("hdlr", hdlrVideo)
                                      + makeBox("minf", makeBox("stbl", makeBox("co64", co64)))));
            return makeBox("moov", trakVideo);
        };

        const QByteArray placeholderMoov = makeMoov(0);
        const uint64_t origChunkOffset = static_cast<uint64_t>(ftyp.size() + placeholderMoov.size()
                                                               + 8);
        const QByteArray moov = makeMoov(origChunkOffset);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString inPath = dir.filePath(QStringLiteral("faststart.mp4"));
        const QString outPath = dir.filePath(QStringLiteral("faststart-erp.mp4"));
        {
            QFile inFile(inPath);
            QVERIFY(inFile.open(QIODevice::WriteOnly));
            inFile.write(ftyp + moov + mdat);
        }

        QVERIFY(SpatialMedia::injectSpherical(inPath.toStdString(), outPath.toStdString()));

        QFile outFile(outPath);
        QVERIFY(outFile.open(QIODevice::ReadOnly));
        const QByteArray outBytes = outFile.readAll();
        QVERIFY(outBytes.contains(
            "<GSpherical:ProjectionType>equirectangular</GSpherical:ProjectionType>"));

        const int mdatDataPos = outBytes.indexOf(mdatPayload);
        QVERIFY(mdatDataPos > static_cast<int>(origChunkOffset));
        const int co64Idx = outBytes.indexOf("co64");
        QVERIFY(co64Idx > 0);
        uint64_t savedOffsetBE = 0;
        std::memcpy(&savedOffsetBE, outBytes.constData() + co64Idx + 12, 8);
        QCOMPARE(qFromBigEndian(savedOffsetBE), static_cast<uint64_t>(mdatDataPos));
    }

    void headerPromotionAndCancellationAndStcoOverflow()
    {
        // Verify 32-bit -> 64-bit outputHeaderSize() promotion keeps size() consistent.
        Box bigBox;
        bigBox.m_iHeaderSize = 8;
        bigBox.m_iContentSize = static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()) + 100;
        QCOMPARE(bigBox.outputHeaderSize(), 16u);
        QCOMPARE(bigBox.inputSize(), 8ULL + bigBox.m_iContentSize);
        QCOMPARE(bigBox.size(), 16ULL + bigBox.m_iContentSize);

        // Verify stco overflow returns false instead of silently succeeding.
        const QByteArray ftyp = makeBox("ftyp", QByteArray("isom\0\0\0\0isom", 12));
        const QByteArray mdat = makeBox("mdat", QByteArray(16, 'X'));
        QByteArray hdlrVideo(12, '\0');
        std::memcpy(hdlrVideo.data() + 8, "vide", 4);
        QByteArray stcoOverflow;
        appendBE32(stcoOverflow, 0);
        appendBE32(stcoOverflow, 1);
        appendBE32(stcoOverflow,
                   std::numeric_limits<uint32_t>::max()); // adding positive delta overflows!
        const QByteArray moovOverflow
            = makeBox("moov",
                      makeBox("trak",
                              makeBox("mdia",
                                      makeBox("hdlr", hdlrVideo)
                                          + makeBox("minf",
                                                    makeBox("stbl",
                                                            makeBox("stco", stcoOverflow))))));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString inOverflow = dir.filePath(QStringLiteral("overflow.mp4"));
        const QString outOverflow = dir.filePath(QStringLiteral("overflow-out.mp4"));
        {
            QFile f(inOverflow);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(ftyp + moovOverflow + mdat);
        }
        QVERIFY(!SpatialMedia::injectSpherical(inOverflow.toStdString(), outOverflow.toStdString()));

        // Verify cancellation flag aborts injectSpherical cleanly.
        const QString outCanceled = dir.filePath(QStringLiteral("canceled.mp4"));
        std::atomic<bool> canceled{true};
        QVERIFY(!SpatialMedia::injectSpherical(inOverflow.toStdString(),
                                               outCanceled.toStdString(),
                                               &canceled));
    }

    void injectSphericalWithNonPcmAudioAndHevcStsd()
    {
        // Regression test: sound_samples_contains() must not read past
        // constants::SOUND_SAMPLE_DESCRIPTIONS when stsd contains tags such as
        // "hvc1" or "ac-3" that are not in the list.
        const QByteArray ftyp = makeBox("ftyp", QByteArray("isom\0\0\0\0isom", 12));
        const QByteArray mdatPayload("0123456789ABCDEF", 16);
        const QByteArray mdat = makeBox("mdat", mdatPayload);

        // Place minf before hdlr so "hvc1" also exercises sound_samples_contains().
        QByteArray hdlrVideo(12, '\0');
        std::memcpy(hdlrVideo.data() + 8, "vide", 4);
        QByteArray stsdVideo;
        appendBE32(stsdVideo, 0);
        appendBE32(stsdVideo, 1);
        stsdVideo.append(makeBox("hvc1", QByteArray(78, '\0')));
        const QByteArray trakVideo
            = makeBox("trak",
                      makeBox("mdia",
                              makeBox("minf", makeBox("stbl", makeBox("stsd", stsdVideo)))
                                  + makeBox("hdlr", hdlrVideo)));

        QByteArray hdlrAudio(12, '\0');
        std::memcpy(hdlrAudio.data() + 8, "soun", 4);
        QByteArray stsdAudio;
        appendBE32(stsdAudio, 0);
        appendBE32(stsdAudio, 1);
        stsdAudio.append(makeBox("ac-3", QByteArray(28, '\0')));
        const QByteArray trakAudio
            = makeBox("trak",
                      makeBox("mdia",
                              makeBox("hdlr", hdlrAudio)
                                  + makeBox("minf", makeBox("stbl", makeBox("stsd", stsdAudio)))));

        const QByteArray moov = makeBox("moov", trakVideo + trakAudio);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString inPath = dir.filePath(QStringLiteral("hevc_ac3.mp4"));
        const QString outPath = dir.filePath(QStringLiteral("hevc_ac3_out.mp4"));
        {
            QFile inFile(inPath);
            QVERIFY(inFile.open(QIODevice::WriteOnly));
            inFile.write(ftyp + mdat + moov);
        }

        QVERIFY(SpatialMedia::injectSpherical(inPath.toStdString(), outPath.toStdString()));

        QFile outFile(outPath);
        QVERIFY(outFile.open(QIODevice::ReadOnly));
        const QByteArray outBytes = outFile.readAll();
        QVERIFY(outBytes.contains(
            "<GSpherical:ProjectionType>equirectangular</GSpherical:ProjectionType>"));
        QVERIFY(!outBytes.contains("SA3D"));
    }
};

QTEST_APPLESS_MAIN(TestSpatialMedia64)
#include "test_spatialmedia64.moc"

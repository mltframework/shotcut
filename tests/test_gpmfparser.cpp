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

extern "C" {
#include "gpmf/GPMF_parser.h"
}

#include <QByteArray>
#include <QVector>
#include <QtEndian>
#include <QtTest>

#include <cstring>
#include <limits>

namespace {

void appendBE16(QByteArray &buf, int16_t v)
{
    const int16_t be = qToBigEndian(v);
    buf.append(reinterpret_cast<const char *>(&be), 2);
}

QByteArray makeGpmfKlv(
    const char fourcc[4], char type, uint8_t structSize, uint16_t repeat, const QByteArray &data)
{
    QByteArray out;
    out.append(fourcc, 4);
    out.append(type);
    out.append(static_cast<char>(structSize));
    const uint16_t repBE = qToBigEndian(repeat);
    out.append(reinterpret_cast<const char *>(&repBE), 2);
    out.append(data);
    while (out.size() % 4 != 0)
        out.append('\0');
    return out;
}

QByteArray makeStream(const QByteArray &strmBody)
{
    const QByteArray strm
        = makeGpmfKlv("STRM", 0, 1, static_cast<uint16_t>(strmBody.size()), strmBody);
    QByteArray devc = makeGpmfKlv("DEVC", 0, 1, static_cast<uint16_t>(strm.size()), strm);
    while (devc.size() % 4 != 0)
        devc.append('\0');
    return devc;
}

} // namespace

class TestGpmfParser : public QObject
{
    Q_OBJECT

private slots:
    void nestLimitRejectedWithoutOverflow()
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

    void scaledAndCompressedBoundsRejected()
    {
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

    void expandComplexTypeBounds()
    {
        char dst[16] = {};
        uint32_t dstSize = sizeof(dst);

        // Null and zero-size arguments.
        QCOMPARE(GPMF_ExpandComplexTYPE(nullptr, 1, dst, &dstSize),
                 static_cast<uint32_t>(GPMF_ERROR_MEMORY));
        char dummy[2] = {'f', 's'};
        QCOMPARE(GPMF_ExpandComplexTYPE(dummy, 2, nullptr, &dstSize),
                 static_cast<uint32_t>(GPMF_ERROR_MEMORY));
        QCOMPARE(GPMF_ExpandComplexTYPE(dummy, 2, dst, nullptr),
                 static_cast<uint32_t>(GPMF_ERROR_MEMORY));
        dstSize = 0;
        QCOMPARE(GPMF_ExpandComplexTYPE(dummy, 2, dst, &dstSize),
                 static_cast<uint32_t>(GPMF_ERROR_MEMORY));

        // Truncated and malformed bracket counts.
        dstSize = sizeof(dst);
        char trunc1[2] = {'f', '['};
        QCOMPARE(GPMF_ExpandComplexTYPE(trunc1, 2, dst, &dstSize),
                 static_cast<uint32_t>(GPMF_ERROR_BAD_STRUCTURE));

        dstSize = sizeof(dst);
        char trunc2[3] = {'f', '[', '4'};
        QCOMPARE(GPMF_ExpandComplexTYPE(trunc2, 3, dst, &dstSize),
                 static_cast<uint32_t>(GPMF_ERROR_BAD_STRUCTURE));

        dstSize = sizeof(dst);
        char emptyCount[3] = {'f', '[', ']'};
        QCOMPARE(GPMF_ExpandComplexTYPE(emptyCount, 3, dst, &dstSize),
                 static_cast<uint32_t>(GPMF_ERROR_BAD_STRUCTURE));

        dstSize = sizeof(dst);
        char zeroCount[4] = {'f', '[', '0', ']'};
        QCOMPARE(GPMF_ExpandComplexTYPE(zeroCount, 4, dst, &dstSize),
                 static_cast<uint32_t>(GPMF_ERROR_BAD_STRUCTURE));

        // Count exceeding dstsize and uint32_t digit-multiplication wrap with huge dstsize.
        dstSize = sizeof(dst);
        char tooLarge[5] = {'f', '[', '1', '6', ']'};
        QCOMPARE(GPMF_ExpandComplexTYPE(tooLarge, 5, dst, &dstSize),
                 static_cast<uint32_t>(GPMF_ERROR_MEMORY));

        uint32_t hugeDstSize = 500000000u;
        char wrapCount[13] = {'f', '[', '4', '2', '9', '4', '9', '6', '7', '2', '9', '7', ']'};
        QCOMPARE(GPMF_ExpandComplexTYPE(wrapCount, 13, dst, &hugeDstSize),
                 static_cast<uint32_t>(GPMF_ERROR_MEMORY));

        // Valid complex TYPE expansion.
        dstSize = sizeof(dst);
        char valid[5] = {'f', '[', '3', ']', 's'};
        QCOMPARE(GPMF_ExpandComplexTYPE(valid, 5, dst, &dstSize), static_cast<uint32_t>(GPMF_OK));
        QCOMPARE(dstSize, 4u);
        QCOMPARE(QByteArray(dst, static_cast<int>(dstSize)), QByteArray("fffs"));
    }

    void complexTypeByteSizeAndCompressedScaledData()
    {
        // 1. Complex TYPE="ssss": GPMF_RawDataSize must return bytes (4), not longs (1),
        // so GPMF_ElementsInStruct reports 4 and GPMF_ScaledData decodes all 4 components.
        {
            QByteArray sampleBytes;
            appendBE16(sampleBytes, 100);
            appendBE16(sampleBytes, -200);
            appendBE16(sampleBytes, 300);
            appendBE16(sampleBytes, -400);
            QByteArray body = makeGpmfKlv("TYPE", 'c', 4, 1, QByteArray("ssss", 4))
                              + makeGpmfKlv("CORI", '?', 8, 1, sampleBytes);
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            QCOMPARE(GPMF_ElementsInStruct(&stream), 4u);
            double out[4] = {};
            QCOMPARE(GPMF_ScaledData(&stream, out, sizeof(out), 0, 1, GPMF_TYPE_DOUBLE), GPMF_OK);
            QCOMPARE(out[0], 100.0);
            QCOMPARE(out[1], -200.0);
            QCOMPARE(out[2], 300.0);
            QCOMPARE(out[3], -400.0);
            GPMF_Free(&stream);
        }

        // 2. Compressed CORI with outer size (30 bytes) > uncompressed sample_size (8 bytes, 2 samples):
        // GPMF_ScaledData must update sample_size from the uncompressed descriptor.
        {
            QByteArray compData;
            compData.append('s');
            compData.append(static_cast<char>(8));
            appendBE16(compData,
                       2); // uncompressed: 2 samples x 8 bytes = 16 bytes (4 int16 channels)
            // First sample: (10, 20, 30, 40)
            appendBE16(compData, 10);
            appendBE16(compData, 20);
            appendBE16(compData, 30);
            appendBE16(compData, 40);
            // For each of the 4 channels: quant=1 (2 bytes) + END codeword 0xE3C5 (2 bytes).
            // Append one extra 16-bit word at the end for the final channel's nextWord lookahead.
            for (int ch = 0; ch < 4; ++ch) {
                appendBE16(compData, 1);                             // quant
                appendBE16(compData, static_cast<int16_t>(0xE3C5u)); // END codeword
            }
            appendBE16(compData, 0); // trailing lookahead word
            QByteArray body
                = makeGpmfKlv("CORI", '#', static_cast<uint8_t>(compData.size()), 1, compData);
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            double out[8] = {};
            QCOMPARE(GPMF_ScaledData(&stream, out, sizeof(out), 0, 2, GPMF_TYPE_DOUBLE), GPMF_OK);
            QCOMPARE(out[0], 10.0);
            QCOMPARE(out[1], 20.0);
            QCOMPARE(out[2], 30.0);
            QCOMPARE(out[3], 40.0);
            QCOMPARE(out[4], 10.0);
            QCOMPARE(out[5], 20.0);
            QCOMPARE(out[6], 30.0);
            QCOMPARE(out[7], 40.0);
            GPMF_Free(&stream);
        }

        // 3. Compressed channel starting at 10 with 1 leading zero delta followed by +1 delta
        // must decode as [10, 10, 11] (not [10, 11, 11]).
        {
            QByteArray compData;
            compData.append('s');
            compData.append(static_cast<char>(2));
            appendBE16(compData, 3);  // uncompressed: 3 samples x 2 bytes (1 int16 channel)
            appendBE16(compData, 10); // first sample = 10
            appendBE16(compData, 1);  // quant = 1
            // Bitstream: 0 (1 zero) + 100 (+1 delta) + 0xE3C5 (END) -> 0x4E3C, 0x5000, 0x0000
            appendBE16(compData, static_cast<int16_t>(0x4E3Cu));
            appendBE16(compData, static_cast<int16_t>(0x5000u));
            appendBE16(compData, 0);
            QByteArray body
                = makeGpmfKlv("CORI", '#', static_cast<uint8_t>(compData.size()), 1, compData);
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            double out[3] = {};
            QCOMPARE(GPMF_ScaledData(&stream, out, sizeof(out), 0, 3, GPMF_TYPE_DOUBLE), GPMF_OK);
            QCOMPARE(out[0], 10.0);
            QCOMPARE(out[1], 10.0);
            QCOMPARE(out[2], 11.0);
            GPMF_Free(&stream);
        }
    }

    void formattedAndScaledOverflowAndDecompressedSizeBounds()
    {
        // Build a valid 1-sample CORI stream (4 int16 elements = 8 bytes).
        QByteArray dataBytes(8, '\0');
        QByteArray payload = makeStream(makeGpmfKlv("CORI", 's', 8, 1, dataBytes));
        GPMF_stream stream = {};
        QCOMPARE(GPMF_Init(&stream,
                           reinterpret_cast<uint32_t *>(payload.data()),
                           static_cast<uint32_t>(payload.size())),
                 GPMF_OK);
        QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);

        // 1. 32-bit wrap in read_samples * sample_size (0x20000000 * 8 == 0 mod 2^32).
        uint8_t smallBuf[64] = {};
        QCOMPARE(GPMF_FormattedData(&stream, smallBuf, sizeof(smallBuf), 0, 0x20000000u),
                 GPMF_ERROR_MEMORY);

        // 2. Out-of-bounds sample_offset must not underflow remaining_sample_size.
        QCOMPARE(GPMF_FormattedData(&stream, smallBuf, sizeof(smallBuf), 10, 1), GPMF_ERROR_MEMORY);
        QCOMPARE(GPMF_ScaledData(&stream, smallBuf, sizeof(smallBuf), 10, 1, GPMF_TYPE_DOUBLE),
                 GPMF_ERROR_MEMORY);

        // 3. 32-bit wrap in both sample_size * read_samples (8 * 0x20000000 == 0)
        // and output_sample_size * elements * read_samples (32 * 0x20000000 == 0).
        QCOMPARE(GPMF_ScaledData(&stream,
                                 smallBuf,
                                 sizeof(smallBuf),
                                 0,
                                 0x20000000u,
                                 GPMF_TYPE_DOUBLE),
                 GPMF_ERROR_MEMORY);

        // 4. GPMF_DecompressedSize rejects non-compressed records and truncated streams.
        uint32_t needed = 0;
        QCOMPARE(GPMF_DecompressedSize(&stream, &needed), GPMF_ERROR_BAD_STRUCTURE);

        GPMF_stream trunc = {};
        uint32_t twoWords[2] = {STR2FOURCC("CORI"), 0};
        trunc.buffer = twoWords;
        trunc.buffer_size_longs = 2;
        trunc.pos = 0;
        QCOMPARE(GPMF_DecompressedSize(&trunc, &needed), GPMF_ERROR_MEMORY);
        QCOMPARE(GPMF_FormattedData(&trunc, smallBuf, sizeof(smallBuf), 0, 1), GPMF_ERROR_MEMORY);
        QCOMPARE(GPMF_ScaledData(&trunc, smallBuf, sizeof(smallBuf), 0, 1, GPMF_TYPE_DOUBLE),
                 GPMF_ERROR_MEMORY);

        GPMF_Free(&stream);
    }

    void iterativeUnknownSkipAndNonIntegralSampleWidths()
    {
        // 1. Many unknown-type records in tolerant mode must skip iteratively without stack overflow.
        {
            const QByteArray unk = makeGpmfKlv("UNKN", 'z', 4, 1, QByteArray(4, '\0'));
            QByteArray body;
            body.reserve(unk.size() * 4000 + 32);
            for (int i = 0; i < 4000; ++i)
                body.append(unk);
            body.append(makeGpmfKlv("CORI", 's', 8, 1, QByteArray(8, '\0')));
            QByteArray payload = makeStream(body);

            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream,
                                   STR2FOURCC("CORI"),
                                   static_cast<GPMF_LEVELS>(GPMF_RECURSE_LEVELS | GPMF_TOLERANT)),
                     GPMF_OK);
            GPMF_Free(&stream);
        }

        // 2. Float SCAL with structSize=1, repeat=4 (non-multiple of 4) must be rejected.
        {
            QByteArray body = makeGpmfKlv("SCAL", 'f', 1, 4, QByteArray(4, '\0'))
                              + makeGpmfKlv("CORI", 's', 8, 1, QByteArray(8, '\0'));
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            double out[4] = {};
            QCOMPARE(GPMF_ScaledData(&stream, out, sizeof(out), 0, 1, GPMF_TYPE_DOUBLE),
                     GPMF_ERROR_BAD_STRUCTURE);
            GPMF_Free(&stream);
        }

        // 3. Int16 CORI with structSize=9 (non-multiple of 2) must be rejected in both
        // GPMF_FormattedData and GPMF_ScaledData.
        {
            QByteArray body = makeGpmfKlv("CORI", 's', 9, 2, QByteArray(18, '\0'));
            QByteArray payload = makeStream(body);
            GPMF_stream stream = {};
            QCOMPARE(GPMF_Init(&stream,
                               reinterpret_cast<uint32_t *>(payload.data()),
                               static_cast<uint32_t>(payload.size())),
                     GPMF_OK);
            QCOMPARE(GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS), GPMF_OK);
            uint8_t raw[32] = {};
            QCOMPARE(GPMF_FormattedData(&stream, raw, sizeof(raw), 0, 2), GPMF_ERROR_BAD_STRUCTURE);
            double out[8] = {};
            QCOMPARE(GPMF_ScaledData(&stream, out, sizeof(out), 0, 2, GPMF_TYPE_DOUBLE),
                     GPMF_ERROR_BAD_STRUCTURE);
            GPMF_Free(&stream);
        }
    }

    void zeroAndInvalidScaleValuesRejected()
    {
        auto runScaled = [](const QByteArray &scalKlv,
                            GPMF_SampleType outType,
                            void *outBuf,
                            uint32_t outSize) -> GPMF_ERR {
            QByteArray dataBytes;
            appendBE16(dataBytes, 100);
            appendBE16(dataBytes, 200);
            appendBE16(dataBytes, 300);
            appendBE16(dataBytes, 400);
            QByteArray payload = makeStream(scalKlv + makeGpmfKlv("CORI", 's', 8, 1, dataBytes));
            GPMF_stream stream = {};
            if (GPMF_Init(&stream,
                          reinterpret_cast<uint32_t *>(payload.data()),
                          static_cast<uint32_t>(payload.size()))
                != GPMF_OK)
                return GPMF_ERROR_MEMORY;
            if (GPMF_FindNext(&stream, STR2FOURCC("CORI"), GPMF_RECURSE_LEVELS) != GPMF_OK) {
                GPMF_Free(&stream);
                return GPMF_ERROR_FIND;
            }
            const GPMF_ERR err = GPMF_ScaledData(&stream, outBuf, outSize, 0, 1, outType);
            GPMF_Free(&stream);
            return err;
        };

        // 1. Single zero SCAL across all supported integer and float SCAL types.
        const struct
        {
            char type;
            uint8_t size;
        } scalTypes[] = {
            {'b', 1},
            {'B', 1},
            {'s', 2},
            {'S', 2},
            {'l', 4},
            {'L', 4},
            {'f', 4},
        };
        for (const auto &st : scalTypes) {
            int32_t outInt[4] = {};
            double outDbl[4] = {};
            const QByteArray scal
                = makeGpmfKlv("SCAL", st.type, st.size, 1, QByteArray(st.size, '\0'));
            QCOMPARE(runScaled(scal, GPMF_TYPE_SIGNED_LONG, outInt, sizeof(outInt)),
                     GPMF_ERROR_BAD_STRUCTURE);
            QCOMPARE(runScaled(scal, GPMF_TYPE_DOUBLE, outDbl, sizeof(outDbl)),
                     GPMF_ERROR_BAD_STRUCTURE);
        }

        // 2. Multi-element SCAL where a non-first element is zero.
        {
            QByteArray scalBytes;
            appendBE16(scalBytes, 10);
            appendBE16(scalBytes, 10);
            appendBE16(scalBytes, 0);
            appendBE16(scalBytes, 10);
            int32_t outInt[4] = {};
            QCOMPARE(runScaled(makeGpmfKlv("SCAL", 's', 2, 4, scalBytes),
                               GPMF_TYPE_SIGNED_LONG,
                               outInt,
                               sizeof(outInt)),
                     GPMF_ERROR_BAD_STRUCTURE);
        }

        auto makeFloatScal = [](float value) -> QByteArray {
            uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            const uint32_t bitsBE = qToBigEndian(bits);
            const QByteArray scalBytes(reinterpret_cast<const char *>(&bitsBE), 4);
            return makeGpmfKlv("SCAL", 'f', 4, 1, scalBytes);
        };

        // 3. Non-finite float SCAL (NaN, +Inf, -Inf) and -0.0f rejected for all output types.
        const float invalidFloats[] = {
            std::numeric_limits<float>::quiet_NaN(),
            std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity(),
            -0.0f,
        };
        for (float f : invalidFloats) {
            const QByteArray scal = makeFloatScal(f);
            int32_t outInt[4] = {};
            double outDbl[4] = {};
            QCOMPARE(runScaled(scal, GPMF_TYPE_SIGNED_LONG, outInt, sizeof(outInt)),
                     GPMF_ERROR_BAD_STRUCTURE);
            QCOMPARE(runScaled(scal, GPMF_TYPE_DOUBLE, outDbl, sizeof(outDbl)),
                     GPMF_ERROR_BAD_STRUCTURE);
        }

        // 4. Fractional float SCAL (+/-0.5f) works for double output, rejected for integer output
        //    where truncation to integer would produce 0 and divide by zero.
        for (float frac : {0.5f, -0.5f}) {
            const QByteArray scal = makeFloatScal(frac);
            int32_t outInt[4] = {};
            QCOMPARE(runScaled(scal, GPMF_TYPE_SIGNED_LONG, outInt, sizeof(outInt)),
                     GPMF_ERROR_BAD_STRUCTURE);

            double outDbl[4] = {};
            QCOMPARE(runScaled(scal, GPMF_TYPE_DOUBLE, outDbl, sizeof(outDbl)), GPMF_OK);
            QCOMPARE(outDbl[0], 100.0 / static_cast<double>(frac));
        }

        // 5. Out-of-range float SCAL rejected for integer outputs.
        {
            uint8_t outU8[4] = {};
            QCOMPARE(runScaled(makeFloatScal(-1.0f), GPMF_TYPE_UNSIGNED_BYTE, outU8, sizeof(outU8)),
                     GPMF_ERROR_BAD_STRUCTURE);

            int32_t outInt[4] = {};
            QCOMPARE(runScaled(makeFloatScal(2147483648.0f),
                               GPMF_TYPE_SIGNED_LONG,
                               outInt,
                               sizeof(outInt)),
                     GPMF_ERROR_BAD_STRUCTURE);
        }

        // 6. Integer SCAL that narrows to zero when cast to narrow integer outputType (256 -> uint8_t).
        {
            const int32_t scale256BE = qToBigEndian<int32_t>(256);
            const QByteArray scalBytes(reinterpret_cast<const char *>(&scale256BE), 4);
            const QByteArray scal = makeGpmfKlv("SCAL", 'l', 4, 1, scalBytes);
            uint8_t outU8[4] = {};
            QCOMPARE(runScaled(scal, GPMF_TYPE_UNSIGNED_BYTE, outU8, sizeof(outU8)),
                     GPMF_ERROR_BAD_STRUCTURE);
        }

        // 7. Valid non-zero integer SCAL continues to succeed.
        {
            QByteArray scalBytes;
            appendBE16(scalBytes, 100);
            int32_t outInt[4] = {};
            QCOMPARE(runScaled(makeGpmfKlv("SCAL", 's', 2, 1, scalBytes),
                               GPMF_TYPE_SIGNED_LONG,
                               outInt,
                               sizeof(outInt)),
                     GPMF_OK);
            QCOMPARE(outInt[0], 1);
            QCOMPARE(outInt[3], 4);
        }
    }
};

QTEST_APPLESS_MAIN(TestGpmfParser)
#include "test_gpmfparser.moc"

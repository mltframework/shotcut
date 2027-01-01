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

#include "gpmfmp4reader.h"

#include <QtEndian>

#include <algorithm>
#include <cstring>

namespace {

constexpr uint64_t kMaxUdtaGpmfBytes = 16 * 1024 * 1024;
constexpr uint32_t kMaxPayloadBytes = 64 * 1024 * 1024;
constexpr uint32_t kMaxTableEntries = 10000000u;

bool boxEquals(const char type[4], const char (&tag)[5])
{
    return std::memcmp(type, tag, 4) == 0;
}

} // namespace

GpmfMp4Reader::~GpmfMp4Reader()
{
    close();
}

void GpmfMp4Reader::close()
{
    if (m_file.isOpen())
        m_file.close();
    m_fileSize = 0;
    m_videoFpsNum = 0;
    m_videoFpsDen = 0;
    m_videoFrames = 0;
    m_payloads.clear();
    m_udtaGpmf.clear();
    m_gpmdMalformed = false;
}

bool GpmfMp4Reader::readUint32BE(uint32_t &value)
{
    uint32_t raw = 0;
    if (m_file.read(reinterpret_cast<char *>(&raw), sizeof(raw)) != sizeof(raw))
        return false;
    value = qFromBigEndian(raw);
    return true;
}

bool GpmfMp4Reader::readUint64BE(uint64_t &value)
{
    uint64_t raw = 0;
    if (m_file.read(reinterpret_cast<char *>(&raw), sizeof(raw)) != sizeof(raw))
        return false;
    value = qFromBigEndian(raw);
    return true;
}

bool GpmfMp4Reader::readBoxHeader(uint64_t pos, uint64_t parentEnd, BoxHeader &box)
{
    if (pos + 8 > parentEnd)
        return false;
    if (!m_file.seek(static_cast<qint64>(pos)))
        return false;

    uint32_t size32 = 0;
    if (!readUint32BE(size32))
        return false;
    if (m_file.read(box.type, 4) != 4)
        return false;

    uint64_t headerSize = 8;
    uint64_t boxSize = size32;
    if (size32 == 1) {
        if (pos + 16 > parentEnd || !readUint64BE(boxSize))
            return false;
        headerSize = 16;
    } else if (size32 == 0) {
        boxSize = parentEnd - pos;
    }

    if (boxSize < headerSize || boxSize > parentEnd - pos)
        return false;

    box.start = pos;
    box.contentStart = pos + headerSize;
    box.end = pos + boxSize;
    return true;
}

bool GpmfMp4Reader::open(const QString &filePath, QString *errorOut)
{
    close();
    m_file.setFileName(filePath);
    if (!m_file.open(QIODevice::ReadOnly)) {
        if (errorOut)
            *errorOut = QStringLiteral("Unable to open MP4 file: %1").arg(filePath);
        return false;
    }
    const qint64 sz = m_file.size();
    if (sz < 8) {
        if (errorOut)
            *errorOut = QStringLiteral("File is too small to be a valid MP4.");
        close();
        return false;
    }
    m_fileSize = static_cast<uint64_t>(sz);

    bool foundMoov = false;
    uint64_t pos = 0;
    BoxHeader box;
    while (readBoxHeader(pos, m_fileSize, box)) {
        if (boxEquals(box.type, "moov")) {
            foundMoov = true;
            parseMoov(box.contentStart, box.end);
            break;
        }
        pos = box.end;
    }

    if (!foundMoov) {
        if (errorOut)
            *errorOut = QStringLiteral("MP4 file does not contain a moov box.");
        close();
        return false;
    }
    if (m_gpmdMalformed) {
        if (errorOut)
            *errorOut = QStringLiteral("GPMF (gpmd) telemetry track has invalid sample layout.");
        close();
        return false;
    }
    if (m_payloads.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("MP4 file does not contain a GPMF (gpmd) telemetry track.");
        close();
        return false;
    }
    return true;
}

void GpmfMp4Reader::parseMoov(uint64_t start, uint64_t end)
{
    uint64_t pos = start;
    BoxHeader box;
    while (readBoxHeader(pos, end, box)) {
        if (boxEquals(box.type, "trak")) {
            parseTrak(box.contentStart, box.end);
        } else if (boxEquals(box.type, "udta")) {
            parseUdta(box.contentStart, box.end);
        }
        pos = box.end;
    }
}

void GpmfMp4Reader::parseUdta(uint64_t start, uint64_t end)
{
    uint64_t pos = start;
    BoxHeader box;
    while (readBoxHeader(pos, end, box)) {
        if (boxEquals(box.type, "GPMF")) {
            const uint64_t contentSize = box.end - box.contentStart;
            if (contentSize > 0 && contentSize <= kMaxUdtaGpmfBytes
                && m_file.seek(static_cast<qint64>(box.contentStart))) {
                m_udtaGpmf = m_file.read(static_cast<qint64>(contentSize));
            }
            return;
        }
        pos = box.end;
    }
}

void GpmfMp4Reader::parseTrak(uint64_t start, uint64_t end)
{
    uint64_t pos = start;
    BoxHeader box;
    while (readBoxHeader(pos, end, box)) {
        if (boxEquals(box.type, "mdia")) {
            parseMdia(box.contentStart, box.end);
            return;
        }
        pos = box.end;
    }
}

void GpmfMp4Reader::parseMdia(uint64_t start, uint64_t end)
{
    uint32_t timescale = 0;
    char handlerType[4] = {0, 0, 0, 0};
    BoxHeader minfBox;
    bool hasMinf = false;

    uint64_t pos = start;
    BoxHeader box;
    while (readBoxHeader(pos, end, box)) {
        if (boxEquals(box.type, "mdhd")) {
            if (box.end - box.contentStart >= 16
                && m_file.seek(static_cast<qint64>(box.contentStart))) {
                uint8_t version = 0;
                if (m_file.read(reinterpret_cast<char *>(&version), 1) == 1) {
                    const uint64_t skip = (version == 1) ? (3 + 16) : (3 + 8);
                    if (box.contentStart + 1 + skip + 4 <= box.end
                        && m_file.seek(static_cast<qint64>(box.contentStart + 1 + skip))) {
                        readUint32BE(timescale);
                    }
                }
            }
        } else if (boxEquals(box.type, "hdlr")) {
            if (box.contentStart + 12 <= box.end
                && m_file.seek(static_cast<qint64>(box.contentStart + 8))) {
                m_file.read(handlerType, 4);
            }
        } else if (boxEquals(box.type, "minf")) {
            minfBox = box;
            hasMinf = true;
        }
        pos = box.end;
    }

    const bool isVideo = boxEquals(handlerType, "vide");
    const bool isMeta = boxEquals(handlerType, "meta");
    if (!hasMinf || (!isVideo && !isMeta))
        return;

    // Locate stbl inside minf.
    BoxHeader stblBox;
    bool hasStbl = false;
    pos = minfBox.contentStart;
    while (readBoxHeader(pos, minfBox.end, box)) {
        if (boxEquals(box.type, "stbl")) {
            stblBox = box;
            hasStbl = true;
            break;
        }
        pos = box.end;
    }
    if (!hasStbl)
        return;

    bool isGpmd = false;
    bool tableMalformed = false;
    uint64_t sttsTotalSamples = 0;
    uint32_t sttsDominantDelta = 0;
    uint32_t sttsDominantCount = 0;
    QVector<uint32_t> sampleSizes;
    QVector<StscEntry> stscEntries;
    QVector<uint64_t> chunkOffsets;

    pos = stblBox.contentStart;
    while (readBoxHeader(pos, stblBox.end, box)) {
        const uint64_t avail = box.end - box.contentStart;
        if (isMeta && boxEquals(box.type, "stsd")) {
            // version/flags (4) + entryCount (4) + first entry size (4) + format (4)
            if (avail >= 16 && m_file.seek(static_cast<qint64>(box.contentStart + 12))) {
                char fmt[4] = {0, 0, 0, 0};
                if (m_file.read(fmt, 4) == 4 && boxEquals(fmt, "gpmd"))
                    isGpmd = true;
            }
        } else if (isVideo && boxEquals(box.type, "stts")) {
            if (avail >= 8 && m_file.seek(static_cast<qint64>(box.contentStart + 4))) {
                uint32_t count = 0;
                if (readUint32BE(count) && count <= (avail - 8) / 8 && count <= kMaxTableEntries) {
                    for (uint32_t i = 0; i < count; ++i) {
                        uint32_t sampleCount = 0;
                        uint32_t sampleDelta = 0;
                        if (!readUint32BE(sampleCount) || !readUint32BE(sampleDelta))
                            break;
                        sttsTotalSamples += sampleCount;
                        if (sampleDelta > 0 && sampleCount > sttsDominantCount) {
                            sttsDominantCount = sampleCount;
                            sttsDominantDelta = sampleDelta;
                        }
                    }
                }
            }
        } else if (isMeta && boxEquals(box.type, "stsz")) {
            uint32_t uniformSize = 0;
            uint32_t sampleCount = 0;
            if (avail < 12 || !m_file.seek(static_cast<qint64>(box.contentStart + 4))
                || !readUint32BE(uniformSize) || !readUint32BE(sampleCount)
                || sampleCount > kMaxTableEntries) {
                tableMalformed = true;
            } else if (uniformSize > 0) {
                if (uniformSize > kMaxPayloadBytes || sampleCount > m_fileSize / uniformSize) {
                    tableMalformed = true;
                } else {
                    sampleSizes.fill(uniformSize, static_cast<int>(sampleCount));
                }
            } else if (sampleCount > (avail - 12) / 4) {
                tableMalformed = true;
            } else {
                sampleSizes.reserve(static_cast<int>(sampleCount));
                for (uint32_t i = 0; i < sampleCount; ++i) {
                    uint32_t sz = 0;
                    if (!readUint32BE(sz)) {
                        tableMalformed = true;
                        break;
                    }
                    sampleSizes.append(sz);
                }
            }
        } else if (isMeta && boxEquals(box.type, "stsc")) {
            uint32_t count = 0;
            if (avail < 8 || !m_file.seek(static_cast<qint64>(box.contentStart + 4))
                || !readUint32BE(count) || count > (avail - 8) / 12 || count > kMaxTableEntries) {
                tableMalformed = true;
            } else {
                stscEntries.reserve(static_cast<int>(count));
                for (uint32_t i = 0; i < count; ++i) {
                    uint32_t firstChunk = 0;
                    uint32_t samplesPerChunk = 0;
                    uint32_t sampleDescIdx = 0;
                    if (!readUint32BE(firstChunk) || !readUint32BE(samplesPerChunk)
                        || !readUint32BE(sampleDescIdx)) {
                        tableMalformed = true;
                        break;
                    }
                    stscEntries.append({firstChunk, samplesPerChunk});
                }
            }
        } else if (isMeta && boxEquals(box.type, "stco")) {
            uint32_t count = 0;
            if (avail < 8 || !m_file.seek(static_cast<qint64>(box.contentStart + 4))
                || !readUint32BE(count) || count > (avail - 8) / 4 || count > kMaxTableEntries) {
                tableMalformed = true;
            } else {
                chunkOffsets.reserve(static_cast<int>(count));
                for (uint32_t i = 0; i < count; ++i) {
                    uint32_t off = 0;
                    if (!readUint32BE(off)) {
                        tableMalformed = true;
                        break;
                    }
                    chunkOffsets.append(off);
                }
            }
        } else if (isMeta && boxEquals(box.type, "co64")) {
            uint32_t count = 0;
            if (avail < 8 || !m_file.seek(static_cast<qint64>(box.contentStart + 4))
                || !readUint32BE(count) || count > (avail - 8) / 8 || count > kMaxTableEntries) {
                tableMalformed = true;
            } else {
                chunkOffsets.reserve(static_cast<int>(count));
                for (uint32_t i = 0; i < count; ++i) {
                    uint64_t off = 0;
                    if (!readUint64BE(off)) {
                        tableMalformed = true;
                        break;
                    }
                    chunkOffsets.append(off);
                }
            }
        }
        pos = box.end;
    }

    if (isVideo && m_videoFrames == 0 && sttsTotalSamples > 0 && sttsTotalSamples <= UINT32_MAX
        && timescale > 0 && sttsDominantDelta > 0) {
        m_videoFpsNum = timescale;
        m_videoFpsDen = sttsDominantDelta;
        m_videoFrames = static_cast<uint32_t>(sttsTotalSamples);
        return;
    }

    if (!isMeta || !isGpmd || !m_payloads.isEmpty() || m_gpmdMalformed)
        return;
    if (tableMalformed) {
        m_gpmdMalformed = true;
        return;
    }
    if (sampleSizes.isEmpty())
        return;

    QVector<PayloadEntry> payloads;
    if (chunkOffsets.isEmpty()
        || !expandGpmdPayloads(sampleSizes, stscEntries, chunkOffsets, payloads)) {
        m_gpmdMalformed = true;
        return;
    }
    m_payloads = std::move(payloads);
}

bool GpmfMp4Reader::expandGpmdPayloads(const QVector<uint32_t> &sampleSizes,
                                       const QVector<StscEntry> &stscEntries,
                                       const QVector<uint64_t> &chunkOffsets,
                                       QVector<PayloadEntry> &out) const
{
    // Expand ISO BMFF stsc + stco/co64 + stsz into per-sample file offsets.
    // Every declared sample must be valid and in-bounds so we never return a partial
    // payload list that would shift stabilization timestamps onto earlier frames.
    if (stscEntries.isEmpty() || chunkOffsets.isEmpty() || stscEntries[0].firstChunk != 1)
        return false;
    for (int i = 0; i < stscEntries.size(); ++i) {
        if (stscEntries[i].samplesPerChunk == 0)
            return false;
        if (i > 0 && stscEntries[i].firstChunk <= stscEntries[i - 1].firstChunk)
            return false;
    }

    out.clear();
    out.reserve(sampleSizes.size());
    int sampleIdx = 0;
    int stscIdx = 0;
    for (int chunkIdx = 0; chunkIdx < chunkOffsets.size() && sampleIdx < sampleSizes.size();
         ++chunkIdx) {
        const uint32_t chunkNum = static_cast<uint32_t>(chunkIdx + 1);
        while (stscIdx + 1 < stscEntries.size() && chunkNum >= stscEntries[stscIdx + 1].firstChunk) {
            ++stscIdx;
        }
        const uint32_t samplesInChunk = stscEntries[stscIdx].samplesPerChunk;
        uint64_t sampleOffset = chunkOffsets[chunkIdx];
        for (uint32_t s = 0; s < samplesInChunk && sampleIdx < sampleSizes.size(); ++s) {
            const uint32_t sampleSize = sampleSizes[sampleIdx++];
            if (sampleSize == 0 || sampleSize > kMaxPayloadBytes || sampleOffset > m_fileSize
                || sampleSize > m_fileSize - sampleOffset) {
                return false;
            }
            out.append({sampleOffset, sampleSize});
            sampleOffset += sampleSize;
        }
    }
    return sampleIdx == sampleSizes.size();
}

bool GpmfMp4Reader::readPayload(int index, QByteArray &out)
{
    if (!m_file.isOpen() || index < 0 || index >= m_payloads.size())
        return false;
    const PayloadEntry &entry = m_payloads[index];
    if (entry.size == 0 || entry.size > kMaxPayloadBytes)
        return false;
    if (!m_file.seek(static_cast<qint64>(entry.offset)))
        return false;
    out.resize(static_cast<qsizetype>(entry.size));
    return m_file.read(out.data(), static_cast<qint64>(entry.size))
           == static_cast<qint64>(entry.size);
}

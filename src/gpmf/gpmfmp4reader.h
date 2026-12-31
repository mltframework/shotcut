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

#ifndef GPMFMP4READER_H
#define GPMFMP4READER_H

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QVector>

#include <cstdint>

class GpmfMp4Reader
{
public:
    struct PayloadEntry
    {
        uint64_t offset = 0;
        uint32_t size = 0;
    };

    GpmfMp4Reader() = default;
    ~GpmfMp4Reader();

    bool open(const QString &filePath, QString *errorOut = nullptr);
    void close();

    uint32_t videoFpsNum() const { return m_videoFpsNum; }
    uint32_t videoFpsDen() const { return m_videoFpsDen; }
    uint32_t videoFrames() const { return m_videoFrames; }
    double videoFps() const
    {
        return (m_videoFpsDen > 0) ? static_cast<double>(m_videoFpsNum) / m_videoFpsDen : 0.0;
    }

    int payloadCount() const { return m_payloads.size(); }
    bool readPayload(int index, QByteArray &out);
    const QByteArray &udtaGpmf() const { return m_udtaGpmf; }

private:
    struct BoxHeader
    {
        char type[4] = {0, 0, 0, 0};
        uint64_t start = 0;
        uint64_t contentStart = 0;
        uint64_t end = 0;
    };

    struct StscEntry
    {
        uint32_t firstChunk = 0;
        uint32_t samplesPerChunk = 0;
    };

    bool readBoxHeader(uint64_t pos, uint64_t parentEnd, BoxHeader &box);
    bool readUint32BE(uint32_t &value);
    bool readUint64BE(uint64_t &value);
    void parseMoov(uint64_t start, uint64_t end);
    void parseUdta(uint64_t start, uint64_t end);
    void parseTrak(uint64_t start, uint64_t end);
    void parseMdia(uint64_t start, uint64_t end);
    bool expandGpmdPayloads(const QVector<uint32_t> &sampleSizes,
                            const QVector<StscEntry> &stscEntries,
                            const QVector<uint64_t> &chunkOffsets,
                            QVector<PayloadEntry> &out) const;

    QFile m_file;
    uint64_t m_fileSize = 0;
    uint32_t m_videoFpsNum = 0;
    uint32_t m_videoFpsDen = 0;
    uint32_t m_videoFrames = 0;
    QVector<PayloadEntry> m_payloads;
    QByteArray m_udtaGpmf;
    bool m_gpmdMalformed = false;
};

#endif // GPMFMP4READER_H

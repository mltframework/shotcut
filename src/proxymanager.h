/*
 * Copyright (c) 2020-2026 Meltytech, LLC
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

#ifndef PROXYMANAGER_H
#define PROXYMANAGER_H

#include <QDir>
#include <QFile>
#include <QPoint>
#include <QString>
#include <QStringList>

namespace Mlt {
class Producer;
class Service;
} // namespace Mlt

class ProxyManager
{
private:
    ProxyManager(){};

public:
    static constexpr const char *kProxySubfolder = "proxies";

    enum ScanMode { Automatic, Progressive, InterlacedTopFieldFirst, InterlacedBottomFieldFirst };

    static QDir dir();
    static QString resource(Mlt::Service &producer);
    static void generateVideoProxy(Mlt::Producer &producer,
                                   bool fullRange,
                                   ScanMode scanMode = Automatic,
                                   const QPoint &aspectRatio = QPoint(),
                                   bool replace = true);
    static void generateImageProxy(Mlt::Producer &producer, bool replace = true);
    static bool filterXML(QString &xml, QString root);
    static bool filePending(Mlt::Producer &producer);
    static bool isValidImage(Mlt::Producer &producer);
    static bool isValidVideo(Mlt::Producer producer);
    static bool generateIfNotExists(Mlt::Producer &producer, bool replace = true);
    static const char *videoFilenameExtension();
    static const char *pendingVideoExtension();
    static const char *imageFilenameExtension();
    static const char *pendingImageExtension();
    static int resolution();
    static void generateIfNotExistsAll(Mlt::Producer &producer);
    static bool removePending();
    static bool removePending(const QString &projectFolder,
                              const QString &proxyFolder,
                              QStringList *removedFiles = nullptr)
    {
        bool foundAny = false;
        QDir dir(projectFolder);
        if (!projectFolder.isEmpty() && dir.exists()) {
            // If there is no proxies subfolder, do not fall back to the project folder itself
            if (!dir.cd(QLatin1String(kProxySubfolder)))
                return false;
        } else if (!proxyFolder.isEmpty()) {
            dir = QDir(proxyFolder);
        } else {
            return false;
        }
        if (dir.exists()) {
            dir.setNameFilters(QStringList() << QStringLiteral("*.pending.*"));
            dir.setFilter(QDir::Files | QDir::NoDotAndDotDot | QDir::Writable);
            for (const auto &s : dir.entryList()) {
                const auto path = dir.filePath(s);
                if (QFile::remove(path)) {
                    if (removedFiles)
                        removedFiles->append(path);
                    foundAny = true;
                }
            }
        }
        // TODO if any pending remove, let user know and offer to regenerate?
        return foundAny;
    }
    static QString GoProProxyFilePath(const QString &resource);
    static QString DJIProxyFilePath(const QString &resource);
    using ExternalProxyResolver = QString (*)(const QString &resource);
    static void registerExternalProxyResolver(ExternalProxyResolver resolver);
    static bool supportsExternalProxyService(const QString &service);
    // <project>/proxies/<fileName> if it exists, else the configured proxy folder. Empty if neither.
    static QString hashProxyFilePath(const QString &fileName, const QDir &projectFolder);
    // First existing GoPro, DJI, registered-resolver, or Proxy/Proxies-folder proxy. Empty if none.
    static QString existingExternalProxy(const QString &resource);
};

#endif // PROXYMANAGER_H

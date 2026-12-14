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

#include "proxymanager.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest/QtTest>

namespace {

bool touch(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly);
}

} // namespace

class TestProxyManager : public QObject
{
    Q_OBJECT

private slots:
    void removePendingKeepsProjectFilesWithoutProxiesFolder()
    {
        QTemporaryDir project;
        QTemporaryDir globalProxies;
        QVERIFY(project.isValid());
        QVERIFY(globalProxies.isValid());
        const QDir projectDir(project.path());
        const QString pending = projectDir.filePath("foo.pending.mp4");
        const QString image = projectDir.filePath("bar.pending.jpg");
        const QString globalPending = QDir(globalProxies.path()).filePath("global.pending.mp4");
        QVERIFY(touch(pending));
        QVERIFY(touch(image));
        QVERIFY(touch(globalPending));
        QVERIFY(!projectDir.exists("proxies"));

        QVERIFY(!ProxyManager::removePending(project.path(), globalProxies.path()));

        QVERIFY(QFile::exists(pending));
        QVERIFY(QFile::exists(image));
        QVERIFY(QFile::exists(globalPending));
    }

    void removePendingKeepsProjectFilesWhenProxiesIsAFile()
    {
        QTemporaryDir project;
        QTemporaryDir globalProxies;
        QVERIFY(project.isValid());
        QVERIFY(globalProxies.isValid());
        const QDir projectDir(project.path());
        const QString pending = projectDir.filePath("foo.pending.mp4");
        const QString globalPending = QDir(globalProxies.path()).filePath("global.pending.mp4");
        QVERIFY(touch(pending));
        QVERIFY(touch(projectDir.filePath("proxies")));
        QVERIFY(touch(globalPending));

        QVERIFY(!ProxyManager::removePending(project.path(), globalProxies.path()));

        QVERIFY(QFile::exists(pending));
        QVERIFY(QFile::exists(globalPending));
    }

    void removePendingRemovesFilesInProxiesFolder()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        QDir projectDir(project.path());
        QVERIFY(projectDir.mkdir("proxies"));
        const QDir proxiesDir(projectDir.filePath("proxies"));
        const QString pending = proxiesDir.filePath("abc123.pending.mp4");
        const QString finished = proxiesDir.filePath("abc123.mp4");
        const QString projectPending = projectDir.filePath("foo.pending.mp4");
        QVERIFY(touch(pending));
        QVERIFY(touch(finished));
        QVERIFY(touch(projectPending));

        QStringList removed;
        QVERIFY(ProxyManager::removePending(project.path(), QString(), &removed));

        QCOMPARE(removed, QStringList{pending});
        QVERIFY(!QFile::exists(pending));
        QVERIFY(QFile::exists(finished));
        // Files next to the project are not proxies and must be kept
        QVERIFY(QFile::exists(projectPending));
    }

    void removePendingReturnsFalseWhenProxiesFolderIsEmpty()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        QDir projectDir(project.path());
        QVERIFY(projectDir.mkdir("proxies"));

        QVERIFY(!ProxyManager::removePending(project.path(), QString()));
    }

    void removePendingUsesProxyFolderWithoutProjectFolder()
    {
        QTemporaryDir proxies;
        QVERIFY(proxies.isValid());
        const QDir proxiesDir(proxies.path());
        const QString pending = proxiesDir.filePath("abc123.pending.mp4");
        QVERIFY(touch(pending));

        QVERIFY(ProxyManager::removePending(QString(), proxies.path()));

        QVERIFY(!QFile::exists(pending));
    }

    void removePendingUsesProxyFolderWhenProjectFolderDoesNotExist()
    {
        QTemporaryDir base;
        QTemporaryDir proxies;
        QVERIFY(base.isValid());
        QVERIFY(proxies.isValid());
        const QString missingProject = QDir(base.path()).filePath("does-not-exist");
        const QString pending = QDir(proxies.path()).filePath("abc123.pending.mp4");
        QVERIFY(touch(pending));

        QVERIFY(ProxyManager::removePending(missingProject, proxies.path()));

        QVERIFY(!QFile::exists(pending));
    }

    void removePendingReturnsFalseWhenProxyFolderDoesNotExist()
    {
        QTemporaryDir base;
        QVERIFY(base.isValid());
        const QString missingProxies = QDir(base.path()).filePath("does-not-exist");

        QVERIFY(!ProxyManager::removePending(QString(), missingProxies));
    }

    void removePendingDoesNothingWhenBothFoldersEmpty()
    {
        QTemporaryDir cwd;
        QVERIFY(cwd.isValid());
        const QString oldCwd = QDir::currentPath();
        QVERIFY(QDir::setCurrent(cwd.path()));
        const auto restoreCwd = qScopeGuard([&oldCwd]() { QDir::setCurrent(oldCwd); });
        const QString pending = QDir(cwd.path()).filePath("stray.pending.txt");
        QVERIFY(touch(pending));

        QVERIFY(!ProxyManager::removePending(QString(), QString()));

        QVERIFY(QFile::exists(pending));
    }
};

QTEST_APPLESS_MAIN(TestProxyManager)

#include "test_proxymanager.moc"

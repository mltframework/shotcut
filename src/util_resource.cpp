/*
 * Copyright (c) 2014-2026 Meltytech, LLC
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

#include "util.h"

#include <QFileInfo>

namespace {

// Index of an MLT query delimiter, or -1.
// Plain paths use "\?" or "%5C?". A leading "\\?\" is a Windows extended
// path, not a query. "\?" wins over "%5C?" so a query value can contain the
// encoded form. The query is appended, so the later "\?" is the delimiter.
int mltQueryIndex(const QString &resource)
{
    const int prefix = resource.startsWith(QLatin1String("\\\\?\\")) ? 4 : 0;
    const int escaped = resource.lastIndexOf(QLatin1String("\\?"));
    if (escaped >= prefix)
        return escaped;
    const int encoded = resource.lastIndexOf(QLatin1String("%5C?"));
    return encoded >= prefix ? encoded : -1;
}

bool resourceHasFormatPrefix(const QString &resource)
{
    // A file is not prefixed with an input format. Device resources are
    // "format:target". A drive letter and "scheme://" are not a format prefix.
    const int colon = resource.indexOf(QLatin1Char(':'));
    if (colon <= 1 || resource.startsWith(QLatin1Char('/'))
        || resource.startsWith(QLatin1Char('\\')) || resource.mid(colon, 3) == QLatin1String("://")
        || Util::hasDriveLetter(resource))
        return false;
    const QString prefix = resource.left(colon);
    for (const QChar c : prefix) {
        if (!c.isLetterOrNumber())
            return false;
    }
    return true;
}

int unescapedQuestion(const QString &resource)
{
    for (int i = resource.indexOf(QLatin1Char('?')); i >= 0;
         i = resource.indexOf(QLatin1Char('?'), i + 1)) {
        if (i == 0 || resource.at(i - 1) != QLatin1Char('\\'))
            return i;
    }
    return -1;
}

} // namespace

QString Util::baseName(const QString &filePath, bool trimQuery)
{
    // Drop an MLT query before QFileInfo. On Windows '\' is a separator, so
    // "clip.mp4\?hwaccel=none" would otherwise become the name "?hwaccel=none".
    QString s = trimQuery ? removeQueryString(filePath) : filePath;
    // Only if absolute path and not a URI.
    if (s.startsWith(QLatin1Char('/')) || hasDriveLetter(s))
        s = QFileInfo(s).fileName();
    return s;
}

QString Util::removeQueryString(const QString &s)
{
    const int i = mltQueryIndex(s);
    // A delimiter at index 0 is the whole string, not a path plus a query.
    return i > 0 ? s.left(i) : s;
}

QString Util::softwareDecodeResource(const QString &resource)
{
    if (resource.isEmpty() || resource.contains(QLatin1String("hwaccel=")))
        return resource;

    // "format:target" takes an unescaped '?'. A plain file keeps '?' in the name
    // and starts its query at "\?" (a leading "\\?\" path prefix is not a query).
    if (resourceHasFormatPrefix(resource)) {
        return resource
               + (unescapedQuestion(resource) >= 0 ? QLatin1String("&hwaccel=none")
                                                   : QLatin1String("?hwaccel=none"));
    }
    const bool hasQuery = mltQueryIndex(resource) >= 0;
    return resource
           + (hasQuery ? QLatin1String("&hwaccel=none") : QLatin1String("\\?hwaccel=none"));
}

bool Util::hasDriveLetter(const QString &path)
{
    const auto driveSeparators = path.mid(1, 2);
    return driveSeparators == QLatin1String(":/") || driveSeparators == QLatin1String(":\\");
}

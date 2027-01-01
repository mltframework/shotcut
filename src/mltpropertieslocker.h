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

#ifndef MLTPROPERTIESLOCKER_H
#define MLTPROPERTIESLOCKER_H

#include <MltProperties.h>

class MltPropertiesLocker
{
public:
    explicit MltPropertiesLocker(Mlt::Properties &properties)
        : m_properties(properties)
    {
        // Earlier MLT versions cannot lock properties recursively.
#if LIBMLT_VERSION_INT >= ((7 << 16) + (43 << 8))
        m_properties.lock();
#endif
    }

    ~MltPropertiesLocker()
    {
#if LIBMLT_VERSION_INT >= ((7 << 16) + (43 << 8))
        m_properties.unlock();
#endif
    }

    MltPropertiesLocker(const MltPropertiesLocker &) = delete;
    MltPropertiesLocker &operator=(const MltPropertiesLocker &) = delete;

private:
    Mlt::Properties &m_properties;
};

#endif // MLTPROPERTIESLOCKER_H

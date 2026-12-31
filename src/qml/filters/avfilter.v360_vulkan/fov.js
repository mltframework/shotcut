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

.pragma library

const MIN_FOV = 1.0;
const FLAT_MAX_FOV = 179.0;
const MAX_FOV = 360.0;

function clamp(x, min, max) {
    return Math.max(min, Math.min(max, x));
}

function round(value) {
    return Math.round(value * 100.0) / 100.0;
}

function normalizeProjection(value, fallback) {
    if (!value)
        return fallback;
    return value === 'e' ? 'equirect' : value;
}

function profileAspectRatio(profile) {
    if (profile) {
        if (profile.aspectRatio > 0)
            return profile.aspectRatio;
        if (profile.width > 0 && profile.height > 0)
            return profile.width / profile.height;
    }
    return 16.0 / 9.0;
}

function max(output) {
    return output === 'flat' ? FLAT_MAX_FOV : MAX_FOV;
}

function scaleFlat(fov, factor) {
    const clamped = clamp(fov, MIN_FOV, FLAT_MAX_FOV);
    const rad = Math.atan(Math.tan(clamped * Math.PI / 360.0) * factor);
    return round(clamp((360.0 / Math.PI) * rad, MIN_FOV, FLAT_MAX_FOV));
}

function defaults(output, profile) {
    switch (output) {
    case 'flat': {
        const aspect = profileAspectRatio(profile);
        return aspect >= 1.0
            ? { h: 90.0, v: scaleFlat(90.0, 1.0 / aspect) }
            : { h: scaleFlat(90.0, aspect), v: 90.0 };
    }
    case 'sg':
    case 'dfisheye':
    case 'fisheye':
        return { h: 180.0, v: 180.0 };
    default:
        return { h: 360.0, v: 180.0 };
    }
}

function linkedPeer(fromHorizontal, value, output, profile) {
    if (output === 'flat') {
        const aspect = profileAspectRatio(profile);
        return scaleFlat(value, fromHorizontal ? 1.0 / aspect : aspect);
    }
    return round(clamp(value, MIN_FOV, max(output)));
}

function isLinked(value) {
    if (value === undefined || value === null || value === '')
        return true;
    return value !== '0' && value !== 'false';
}

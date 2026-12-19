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

// One wheel step of a profile-pixel rectangle, scaled about its center.
// `current` is the rectangle the handles were given. A non-positive size is
// not turned into a frame here. Returns null when the step should not be written.
function rectAfterWheel(current, frameWidth, angleDeltaY) {
    if (!(current.width > 0) || !(current.height > 0))
        return null;
    var frame = Math.max(frameWidth, 1);
    var scale = current.width / frame + angleDeltaY / 120 / 10;
    if (!(scale > 0.0001))
        return null;
    scale = Math.min(scale, 10);
    if (Math.abs(scale - current.width / frame) <= 0.01)
        return null;
    var aspect = current.width / Math.max(current.height, 1);
    var centerX = current.x + current.width / 2;
    var centerY = current.y + current.height / 2;
    var width = frame * scale;
    var height = width / Math.max(aspect, 1e-06);
    return Qt.rect(centerX - width / 2, centerY - height / 2, width, height);
}

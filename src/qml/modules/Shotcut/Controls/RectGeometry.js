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

// Returns the largest rectangle of display aspect ratio `aspectRatio` fitted
// and centered inside `rect` (in profile pixel coordinates with sample aspect
// ratio `sar`). Returns `rect` unchanged when it already matches or inputs are
// non-positive.
function fitAspectRatio(rect, aspectRatio, sar) {
    if (!(aspectRatio > 0) || !(sar > 0) || !(rect.width > 0) || !(rect.height > 0))
        return rect;
    var rectAspect = (rect.width / rect.height) * sar;
    if (Math.abs(rectAspect - aspectRatio) < 0.001)
        return rect;
    var w = rect.width;
    var h = rect.height;
    if (aspectRatio > rectAspect)
        h = w * sar / aspectRatio;
    else
        w = h / sar * aspectRatio;
    return Qt.rect(rect.x + (rect.width - w) / 2, rect.y + (rect.height - h) / 2, w, h);
}

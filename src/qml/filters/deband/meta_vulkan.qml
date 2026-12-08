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
import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Deband / Dither')
    keywords: qsTr('mean average median contour noise dots', 'search keywords for the Deband / Dither video filter') + ' deband dither #gpu #10bit'
    objectName: 'vulkanDeband'
    mlt_service: 'placebo.render'
    needsGPU: true
    isVulkan: true
    qml: 'ui_vulkan.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/deband-video-filter/29277/1'
}

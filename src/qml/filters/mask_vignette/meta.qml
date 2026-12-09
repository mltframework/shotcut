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
    name: qsTr('Mask: Vignette')
    keywords: qsTr('matte stencil alpha circle radial edges fade', 'search keywords for the Mask: Vignette video filter') + ' mask: vignette #gpu #10bit'
    mlt_service: 'mask_start'
    objectName: 'maskVignette'
    needsGPU: true
    isVulkan: true
    minimumVersion: '6'
    qml: 'ui.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/vignette/12892/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['filter.param.radius', 'filter.param.inner_radius']
        parameters: [
            Parameter {
                name: qsTr('Outer radius')
                property: 'filter.param.radius'
                isCurve: true
                minimum: 0
                maximum: 1
            },
            Parameter {
                name: qsTr('Inner radius')
                property: 'filter.param.inner_radius'
                isCurve: true
                minimum: 0
                maximum: 1
            }
        ]
    }
}

import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Mask: Gradient')
    keywords: qsTr('matte stencil alpha linear radial gradient fade vignette', 'search keywords for the Mask: Gradient video filter') + ' mask: gradient #rgba #10bit'
    mlt_service: 'mask_start'
    objectName: 'maskGradient'
    needsGPU: true
    isVulkan: true
    minimumVersion: '6'
    qml: 'ui.qml'
    vui: 'vui.qml'
    icon: 'icon.webp'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['filter.rect', 'filter.rotation', 'filter.softness']
        parameters: [
            Parameter {
                name: qsTr('Size & Position')
                property: 'filter.rect'
                isRectangle: true
            },
            Parameter {
                name: qsTr('Rotation')
                property: 'filter.rotation'
                isCurve: true
                minimum: -180
                maximum: 180
            },
            Parameter {
                name: qsTr('Softness')
                property: 'filter.softness'
                isCurve: true
                minimum: 0
                maximum: 1
            }
        ]
    }
}

import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Mask: Simple Shape')
    keywords: qsTr('matte stencil alpha rectangle ellipse circle triangle diamond', 'search keywords for the Mask: Simple Shape video filter') + ' mask: simple shape #rgba #10bit'
    mlt_service: 'mask_start'
    objectName: 'vulkanMaskSimpleShape'
    needsGPU: true
    isVulkan: true
    minimumVersion: '6'
    qml: 'ui_vulkan.qml'
    vui: 'vui_vulkan.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/mask-simple-shape/12861/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['filter.rect', 'filter.rotation', 'filter.softness', 'filter.radius']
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
            },
            Parameter {
                name: qsTr('Corner radius')
                property: 'filter.radius'
                isCurve: true
                minimum: 0
                maximum: 1
            }
        ]
    }
}

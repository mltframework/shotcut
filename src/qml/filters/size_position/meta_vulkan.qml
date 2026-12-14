import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'vulkanSizePosition'
    name: qsTr('Size, Position & Rotate')
    keywords: qsTr('transform zoom rotation distort fill move motion blur shutter', 'search keywords for the Size, Position & Rotate video filter') + ' size position rotate motion blur #gpu #10bit'
    mlt_service: 'placebo.rect'
    needsGPU: true
    isVulkan: true
    qml: 'ui_vulkan.qml'
    vui: 'vui_vulkan.qml'
    icon: 'icon.webp'
    allowMultiple: false
    isFavorite: true
    help: 'https://forum.shotcut.org/t/size-position-rotate/12881/1'

    keyframes {
        allowTrim: false
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['rect', 'rotate']
        parameters: [
            Parameter {
                name: qsTr('Size & Position')
                property: 'rect'
                isRectangle: true
            },
            Parameter {
                name: qsTr('Rotation')
                property: 'rotate'
                isCurve: true
                minimum: -360
                maximum: 360
            },
            Parameter {
                name: qsTr('Motion blur')
                property: 'shutter_angle'
                isCurve: true
                minimum: 0
                maximum: 360
            }
        ]
    }
}

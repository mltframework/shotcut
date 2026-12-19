import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'vulkanCropRectangle'
    name: qsTr('Crop: Rectangle')
    keywords: qsTr('trim remove draw box square', 'search keywords for the Crop: Rectangle video filter') + ' crop: rectangle #rgba #10bit'
    mlt_service: 'placebo.matte'
    needsGPU: true
    isVulkan: true
    qml: 'ui_vulkan.qml'
    vui: 'vui.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/crop-rectangle/12839/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['rect', 'radius', 'color']
        parameters: [
            Parameter {
                name: qsTr('Position / Size')
                property: 'rect'
                isRectangle: true
            },
            Parameter {
                name: qsTr('Corner radius')
                property: 'radius'
                isCurve: true
                minimum: 0
                maximum: 1
            },
            Parameter {
                name: qsTr('Padding color')
                property: 'color'
                isCurve: false
                isColor: true
            }
        ]
    }
}

import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'vulkanCropCircle'
    name: qsTr('Crop: Circle')
    keywords: qsTr('trim remove draw oval ellipse', 'search keywords for the Crop: Circle video filter') + ' crop: circle #rgba #10bit'
    mlt_service: 'placebo.matte'
    needsGPU: true
    isVulkan: true
    qml: 'ui.qml'
    vui: 'vui.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/crop-circle/12838/1'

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
                name: qsTr('Radius')
                property: 'radius'
                isCurve: true
                minimum: 0
                maximum: 1
            },
            Parameter {
                name: qsTr('Color')
                property: 'color'
                isCurve: false
                isColor: true
            }
        ]
    }
}

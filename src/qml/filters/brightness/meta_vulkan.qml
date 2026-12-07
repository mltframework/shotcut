import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr("Brightness")
    keywords: qsTr('lightness value', 'search keywords for the Brightness video filter') + ' brightness #gpu #10bit #color'
    objectName: "vulkanBrightness"
    mlt_service: "placebo.movit.opacity"
    needsGPU: true
    isVulkan: true
    qml: "ui_movit.qml"
    icon: 'icon.webp'
    isFavorite: true
    help: 'https://forum.shotcut.org/t/brightness/12832/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['param.opacity']
        parameters: [
            Parameter {
                name: qsTr('Level')
                property: 'param.opacity'
                isCurve: true
                minimum: 0
                maximum: 2
            }
        ]
    }
}

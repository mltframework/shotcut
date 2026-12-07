import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr("Saturation")
    keywords: qsTr('color desaturate grayscale chroma', 'search keywords for the Saturation video filter') + ' saturation #gpu #10bit #color'
    mlt_service: "placebo.movit.saturation"
    needsGPU: true
    isVulkan: true
    qml: "ui_movit.qml"
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/saturation/12878/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['param.saturation']
        parameters: [
            Parameter {
                name: qsTr('Level')
                property: 'param.saturation'
                isCurve: true
                minimum: 0
                maximum: 3
            }
        ]
    }
}

import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr("Contrast")
    keywords: qsTr('variation value', 'search keywords for the Contrast video filter') + ' contrast #gpu #10bit #color'
    objectName: "vulkanContrast"
    mlt_service: "placebo.movit.lift_gamma_gain"
    needsGPU: true
    isVulkan: true
    qml: "ui.qml"
    icon: 'icon.webp'
    isFavorite: true
    help: 'https://forum.shotcut.org/t/contrast/12837/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['param.gain_r']
        parameters: [
            Parameter {
                name: qsTr('Level')
                property: 'param.gain_r'
                gangedProperties: ['param.gain_g', 'param.gain_b', 'param.gamma_r', 'param.gamma_g', 'param.gamma_b']
            }
        ]
    }
}

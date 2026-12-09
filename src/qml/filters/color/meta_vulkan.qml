import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr("Color Grading")
    keywords: qsTr('correct shadows lift midtones gamma highlights gain hue lightness brightness value', 'search keywords for the Color Grading video filter') + ' color grading #gpu #10bit #color'
    mlt_service: "placebo.movit.lift_gamma_gain"
    needsGPU: true
    isVulkan: true
    qml: "ui.qml"
    icon: 'icon.webp'
    isFavorite: true
    help: 'https://forum.shotcut.org/t/color-grading/12836/1'

    keyframes {
        parameters: [
            Parameter {
                name: qsTr('Shadows (Lift)')
                property: 'param.lift_r'
                gangedProperties: ['param.lift_g', 'param.lift_b']
            },
            Parameter {
                name: qsTr('Midtones (Gamma)')
                property: 'param.gamma_r'
                gangedProperties: ['param.gamma_g', 'param.gamma_b']
            },
            Parameter {
                name: qsTr('Highlights (Gain)')
                property: 'param.gain_r'
                gangedProperties: ['param.gain_g', 'param.gain_b']
            }
        ]
    }
}

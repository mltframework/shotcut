import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Diffusion')
    keywords: qsTr('blur smooth clean beauty', 'search keywords for the Diffusion video filter') + ' diffusion #gpu #10bit'
    mlt_service: 'placebo.movit.diffusion'
    needsGPU: true
    isVulkan: true
    qml: 'ui.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/diffusion/12895/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['param.radius', 'param.mix_amount']
        parameters: [
            Parameter {
                name: qsTr('Radius')
                property: 'param.radius'
                isCurve: true
                minimum: 0
                maximum: 20
            },
            Parameter {
                name: qsTr('Blurriness')
                property: 'param.mix_amount'
                isCurve: true
                minimum: 0
                maximum: 1
            }
        ]
    }
}

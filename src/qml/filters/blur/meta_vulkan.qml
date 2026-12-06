import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr("Blur: Separable")
    keywords: qsTr('soften obscure hide', 'search keywords for the Blur: Separable video filter') + ' blur separable #gpu #10bit'
    mlt_service: "placebo.movit.blur"
    needsGPU: true
    isVulkan: true
    qml: "ui_vulkan.qml"
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/blur-gaussian/12830/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['param.radius']
        parameters: [
            Parameter {
                name: qsTr('Radius')
                property: 'param.radius'
                isCurve: true
                minimum: 0
                maximum: 99.99
            }
        ]
    }
}

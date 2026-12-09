import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Vignette')
    keywords: qsTr('dark edges fade', 'search keywords for the Vignette video filter') + ' vignette #gpu #10bit'
    mlt_service: 'placebo.movit.vignette'
    needsGPU: true
    isVulkan: true
    qml: 'ui_vulkan.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/vignette/12892/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['param.radius', 'param.inner_radius']
        parameters: [
            Parameter {
                name: qsTr('Outer radius')
                property: 'param.radius'
                isCurve: true
                minimum: 0
                maximum: 1
            },
            Parameter {
                name: qsTr('Inner radius')
                property: 'param.inner_radius'
                isCurve: true
                minimum: 0
                maximum: 1
            }
        ]
    }
}

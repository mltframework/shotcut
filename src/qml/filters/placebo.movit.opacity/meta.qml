import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'placeboOpacity'
    name: qsTr('Opacity')
    keywords: qsTr('alpha transparent translucent', 'search keywords for the Opacity video filter') + ' opacity #gpu #10bit'
    mlt_service: 'placebo.movit.opacity'
    needsGPU: true
    isVulkan: true
    qml: 'ui.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/opacity/12871/1'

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

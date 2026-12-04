import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'avgblur_vulkan'
    name: qsTr('Blur: Average')
    keywords: qsTr('average box soften obscure hide', 'search keywords for the Blur: Average video filter') + ' blur: average #gpu #10bit'
    mlt_service: 'avfilter.avgblur_vulkan'
    needsGPU: true
    isVulkan: true
    qml: 'ui.qml'
    icon: 'icon.webp'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['av.sizeX', 'av.sizeY']
        parameters: [
            Parameter {
                name: qsTr('Horizontal')
                property: 'av.sizeX'
                isCurve: true
                minimum: 1
                maximum: 32
            },
            Parameter {
                name: qsTr('Vertical')
                property: 'av.sizeY'
                isCurve: true
                minimum: 1
                maximum: 32
            }
        ]
    }
}

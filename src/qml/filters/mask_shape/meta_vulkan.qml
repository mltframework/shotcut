import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Mask: From File')
    keywords: qsTr('matte stencil alpha luma wipe custom', 'search keywords for the Mask: From File video filter') + ' mask: from file #rgba #10bit'
    mlt_service: 'mask_start'
    objectName: 'vulkanMaskFromFile'
    needsGPU: true
    isVulkan: true
    minimumVersion: '6'
    qml: 'ui_vulkan.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/mask-from-file/12860/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['filter.mix']
        parameters: [
            Parameter {
                name: qsTr('Threshold')
                property: 'filter.mix'
                isCurve: true
                minimum: 0
                maximum: 100
            }
        ]
    }
}

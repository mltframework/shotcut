import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('LUT (3D)')
    keywords: qsTr('lookup table color', 'search keywords for the LUT (3D) video filter') + ' cube lut (3d) #gpu #10bit #color'
    mlt_service: 'placebo.lut3d'
    needsGPU: true
    isVulkan: true
    qml: 'ui_vulkan.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/lut-3d/12858/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['intensity']
        parameters: [
            Parameter {
                name: qsTr('Intensity')
                property: 'intensity'
                isCurve: true
                minimum: 0
                maximum: 1
            }
        ]
    }
}

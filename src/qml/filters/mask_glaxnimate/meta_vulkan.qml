import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Mask: Draw') + ' (Glaxnimate)'
    keywords: qsTr('rotoscope matte stencil alpha', 'search keywords for the Mask: Draw video filter') + ' mask: draw #rgba #10bit'
    mlt_service: 'mask_start'
    objectName: 'vulkanMaskGlaxnimate'
    needsGPU: true
    isVulkan: true
    minimumVersion: '6'
    qml: 'ui_vulkan.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/mask-draw-glaxnimate-video-filter/34408/1'
}

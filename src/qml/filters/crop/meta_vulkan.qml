import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr("Crop: Source")
    keywords: qsTr('trim remove edges', 'search keywords for the Crop: Source video filter') + ' crop: source #gpu #10bit'
    objectName: "placebo.crop"
    mlt_service: 'crop'
    needsGPU: true
    isVulkan: true
    qml: "ui.qml"
    icon: 'icon.webp'
    allowMultiple: false
    help: 'https://forum.shotcut.org/t/crop-source-video-filter/12840/1'
}

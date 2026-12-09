import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'fadeOutVulkan'
    name: qsTr("Fade Out Video")
    keywords: qsTr('brightness lightness opacity alpha', 'search keywords for the Fade Out video filter') + ' fade out video #gpu #10bit'
    mlt_service: "placebo.movit.opacity"
    needsGPU: true
    isVulkan: true
    qml: "ui.qml"
    icon: 'icon.webp'
    isFavorite: true
    allowMultiple: false
    help: 'https://forum.shotcut.org/t/fade-out-video/12846/1'

    keyframes {
        allowTrim: false
        allowAnimateOut: true
    }
}

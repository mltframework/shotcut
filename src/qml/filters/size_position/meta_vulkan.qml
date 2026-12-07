import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'vulkanSizePosition'
    name: qsTr('Size & Position')
    keywords: qsTr('transform zoom distort fill move', 'search keywords for the Size and Position filter') + ' size position #gpu #10bit'
    mlt_service: 'placebo.rect'
    needsGPU: true
    isVulkan: true
    qml: 'ui_movit.qml'
    vui: 'vui_movit.qml'
    icon: 'icon.webp'
    allowMultiple: false
    isFavorite: true
    help: 'https://forum.shotcut.org/t/size-position-rotate/12881/1'

    keyframes {
        allowTrim: false
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['rect']
        parameters: [
            Parameter {
                name: qsTr('Size & Position')
                property: 'rect'
                isRectangle: true
            }
        ]
    }
}

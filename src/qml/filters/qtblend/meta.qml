import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Transform with Motion Blur')
    keywords: qsTr('zoom rotation distort fill move motion blur shutter', 'search keywords for the Size, Position & Rotate video filter') + ' transform with motion blur #rgba #10bit'
    mlt_service: 'qtblend'
    qml: 'ui.qml'
    vui: 'vui.qml'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['rect', 'rotation', 'rotate_anchor', 'background_color', 'shutter_angle']
        parameters: [
            Parameter {
                name: qsTr('Rectangle')
                property: 'rect'
                isRectangle: true
            },
            Parameter {
                name: qsTr('Rotation angle')
                property: 'rotation'
                isCurve: true
                minimum: 0
                maximum: 360
                units: qsTr(' °', 'degrees')
            },
            Parameter {
                name: qsTr('Anchor point')
                property: 'rotate_anchor'
                isRectangle: true
            },
            Parameter {
                name: qsTr('Background color')
                property: 'background_color'
                isCurve: false
                isColor: true
            },
            Parameter {
                name: qsTr('Shutter angle')
                property: 'shutter_angle'
                isCurve: true
                minimum: 0
                maximum: 360
                units: qsTr(' °', 'degrees')
            }
        ]
    }
}

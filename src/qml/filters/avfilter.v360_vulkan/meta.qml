import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'v360_vulkan'
    name: qsTr('360: Transform')
    keywords: qsTr('spherical projection equirectangular rectilinear flat fisheye stereographic cubemap yaw pitch roll fov', 'search keywords for the 360: Transform video filter') + ' 360: transform v360 #gpu #10bit'
    mlt_service: 'avfilter.v360_vulkan'
    needsGPU: true
    isVulkan: true
    qml: 'ui.qml'
    vui: 'vui.qml'
    icon: 'icon.webp'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['av.yaw', 'av.pitch', 'av.roll', 'av.h_fov', 'av.v_fov']
        parameters: [
            Parameter {
                name: qsTr('Yaw')
                property: 'av.yaw'
                isCurve: true
                minimum: -180
                maximum: 180
            },
            Parameter {
                name: qsTr('Pitch', 'rotation around the side-to-side axis (roll, pitch, yaw)')
                property: 'av.pitch'
                isCurve: true
                minimum: -180
                maximum: 180
            },
            Parameter {
                name: qsTr('Roll')
                property: 'av.roll'
                isCurve: true
                minimum: -180
                maximum: 180
            },
            Parameter {
                name: qsTr('Horizontal FOV', 'field of view')
                property: 'av.h_fov'
                isCurve: true
                minimum: 0
                maximum: 360
            },
            Parameter {
                name: qsTr('Vertical FOV', 'field of view')
                property: 'av.v_fov'
                isCurve: true
                minimum: 0
                maximum: 360
            }
        ]
    }
}

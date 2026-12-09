import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    name: qsTr('Sharpen: Deconvolution')
    keywords: qsTr('sharpness focus clear crisp deconvolution', 'search keywords for the Sharpen: Deconvolution video filter') + ' sharpen #gpu #10bit'
    mlt_service: 'placebo.movit.sharpen'
    needsGPU: true
    isVulkan: true
    qml: 'ui.qml'
    icon: 'icon.webp'
    help: 'https://forum.shotcut.org/t/sharpen-video-filter/12880/1'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['param.matrix_size', 'param.circle_radius', 'param.gaussian_radius', 'param.correlation', 'param.noise']
        parameters: [
            Parameter {
                name: qsTr('Matrix size')
                property: 'param.matrix_size'
                isCurve: true
                minimum: 0
                maximum: 25
            },
            Parameter {
                name: qsTr('Circle radius')
                property: 'param.circle_radius'
                isCurve: true
                minimum: 0
                maximum: 10
            },
            Parameter {
                name: qsTr('Gaussian radius')
                property: 'param.gaussian_radius'
                isCurve: true
                minimum: 0
                maximum: 10
            },
            Parameter {
                name: qsTr('Correlation')
                property: 'param.correlation'
                isCurve: true
                minimum: 0
                maximum: 0.99
            },
            Parameter {
                name: qsTr('Noise')
                property: 'param.noise'
                isCurve: true
                minimum: 0.01
                maximum: 1
            }
        ]
    }
}

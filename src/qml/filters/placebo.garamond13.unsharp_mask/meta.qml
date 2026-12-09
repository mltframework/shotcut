import QtQuick
import org.shotcut.qml

Metadata {
    type: Metadata.Filter
    objectName: 'unsharpMaskPlacebo'
    name: qsTr('Sharpen: Unsharp Mask')
    keywords: qsTr('sharpen unsharp crisp clarity focus mask', 'search keywords for the Unsharp Mask video filter') + ' unsharp mask #gpu #10bit'
    mlt_service: 'placebo.garamond13.unsharp_mask'
    needsGPU: true
    isVulkan: true
    qml: 'ui.qml'
    icon: 'icon.webp'

    keyframes {
        allowAnimateIn: true
        allowAnimateOut: true
        simpleProperties: ['param.sigma', 'param.radius', 'param.amount', 'param.threshold']
        parameters: [
            Parameter {
                name: qsTr('Sigma')
                property: 'param.sigma'
                isCurve: true
                minimum: 0.2
                maximum: 3
            },
            Parameter {
                name: qsTr('Radius')
                property: 'param.radius'
                isCurve: true
                minimum: 0
                maximum: 10
            },
            Parameter {
                name: qsTr('Amount')
                property: 'param.amount'
                isCurve: true
                minimum: 0
                maximum: 2
            },
            Parameter {
                name: qsTr('Threshold')
                property: 'param.threshold'
                isCurve: true
                minimum: 0
                maximum: 1
            }
        ]
    }
}

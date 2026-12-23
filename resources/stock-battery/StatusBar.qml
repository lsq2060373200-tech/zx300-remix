import QtQuick 2.0
import "qrc:/parts"
Rectangle {
    id:stateBar
    width: 480
    height: 12
    color : viewstyle.bgcolor.D1
    property bool isEnableStatusBarMouseArea
    property var stateIconList
    signal statusBarClicked()
    Row{
        readonly property string iconQmlPath: "icon/"
        readonly property var iconQml:["","StatusIcon.qml","VolumeIcon.qml","VolumeChangeIcon.qml","BatteryRemainingNumIcon.qml","BatteryRemainingImageIcon.qml"]
        id:row
        Repeater {
            id:repeater
            model:stateIconList
            Loader{
                id:loader
                property int qmlNum:QmlIntRole+0
                readonly property bool nativeBattery: qmlNum === 1 && /^stat_sys_battery_(level_[1-4]|full|empty)\.png$/.test(String(ParamAnimationImageRole))
                height:stateBar.height
                width:ParamIntFrameSize
                source:( 1 <= qmlNum && 5 >= qmlNum ) ? row.iconQmlPath + (nativeBattery ? "BatteryRemainingImageIcon.qml" : row.iconQml[qmlNum]):""
                Binding{
                    target:loader.item
                    when:loader.status == Loader.Ready
                    property:'animationImage'
                    value:ParamAnimationImageRole
                }
                Binding{
                    target:loader.item
                    when:loader.status == Loader.Ready && loader.qmlNum !== 5 && !loader.nativeBattery
                    property:'param'
                    value:ParamQvariantRole
                }
            }
        }
    }
    ClickArea {
        readonly property real feedBackRectOpacity: 0.2
        readonly property color feedBackRectBgColor: "#ffffff"
        anchors.fill:parent
        enabled: isEnableStatusBarMouseArea
        onClicked: statusBarClicked()
        Rectangle {
            id: feedBackRect
            anchors.fill: parent
            visible: parent.pressedButton
            opacity: parent.feedBackRectOpacity
            color: parent.feedBackRectBgColor
        }
    }
}

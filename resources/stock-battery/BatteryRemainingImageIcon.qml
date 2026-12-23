//
// Copyright 2018 Sony Corporation
//
import QtQuick 2.3

Item {
  id: root
  readonly property string imagePath: "qrc:/assets/images/"
  property int capacity: -1
  property var animationImage

  function refresh() {
    var x = new XMLHttpRequest()
    x.onreadystatechange = function() {
      if (x.readyState === XMLHttpRequest.DONE) {
        var value = parseInt(x.responseText)
        if (value >= 0 && value <= 100) capacity = value
      }
    }
    x.open("GET", "file:///sys/class/power_supply/battery/capacity")
    x.send()
  }
  Timer { interval: 10000; repeat: true; running: true; onTriggered: refresh() }
  Component.onCompleted: refresh()

  Image {
    id: batteryImage
    anchors.left: parent.left
    anchors.verticalCenter: parent.verticalCenter
    anchors.verticalCenterOffset: -2
    source: (root.animationImage && root.animationImage.length > 0) ? root.imagePath + root.animationImage : ""
  }
  Text {
    id: percentLabel
    anchors.right: batteryImage.left
    anchors.rightMargin: 3
    anchors.verticalCenter: batteryImage.verticalCenter
    text: root.capacity >= 0 ? root.capacity + "%" : ""
    color: "white"
    font.pixelSize: 12
    font.bold: true
    renderType: Text.NativeRendering
    z: 2
  }
}

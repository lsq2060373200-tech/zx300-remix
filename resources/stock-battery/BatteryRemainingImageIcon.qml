//
// Copyright 2018 Sony Corporation
//
import QtQuick 2.3
import "qrc:/parts"

Item {
  id: root
  readonly property string imagePath: "qrc:/assets/images/"
  property int capacity: -1
  property var param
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
    anchors.left: parent.left
    source: (root.animationImage && root.animationImage.length > 0) ? root.imagePath + root.animationImage : ""
  }
  Rectangle {
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    anchors.rightMargin: 1
    anchors.bottomMargin: 1
    width: percentLabel.width + 8
    height: percentLabel.height + 3
    radius: 2
    color: "black"
    border.color: "white"
    border.width: 1
    visible: root.capacity >= 0
    Text {
      id: percentLabel
      anchors.centerIn: parent
      text: root.capacity + "%"
      color: "white"
      font.pixelSize: 10
      font.bold: true
      renderType: Text.NativeRendering
    }
  }
}

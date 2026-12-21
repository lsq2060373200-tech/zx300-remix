// SPDX-License-Identifier: MIT. Parent to the real Library page, not the screen.
import QtQuick 2.3
Rectangle {
 id: entry; objectName:"ZX300SonyCloudEntry"
 property var rootItem
 property var swipe
 property var externalApp:null
 property var nativeApp
 property var homeItem: null
 property string launchUrl:""
 // Transparent outside the function icon so nothing below the icon is covered.
 x:250;y:4;width:115;height:72;z:90;color:"transparent"
 visible: homeItem!==null && homeItem.visible && nativeApp && !nativeApp.visible
 function refresh(){
  try{var c=swipe.children[0].children[0].children;for(var i=0;i<c.length;i++){
   var p=c[i].item;if(p && typeof p.daIconClicked==="function" && p.icon_list!==undefined){homeItem=p;parent=p;return;}
  }}catch(e){}homeItem=null;
 }
 Timer {interval:1500;running:homeItem===null;repeat:true;onTriggered:refresh()}
 // Reuse Sony's actual function-icon ring so its raster, colour and width
 // match exactly. Mask only the DAC lettering inside the circle.
 Item {x:16;y:8;width:64;height:64
  Image {id:ring;x:-26;y:-12;width:115;height:88;source:entry.homeItem?entry.homeItem.function_icon_info["dac_icon_normal"]:"";smooth:false}
  Rectangle {anchors.fill:parent;radius:32;color:"transparent";border.color:"#aaaaaa";border.width:1;visible:ring.status!==Image.Ready;antialiasing:true}
  Rectangle {x:4;y:4;width:56;height:56;radius:28;color:"#000000";antialiasing:true}
  Canvas {anchors.centerIn:parent;width:36;height:36;onVisibleChanged:if(visible)requestPaint();onPaint:{
   if(!visible||!available||!entry.homeItem||entry.parent!==entry.homeItem)return;
   var c=getContext("2d");if(!c)return;c.reset();c.strokeStyle="#cccccc";c.fillStyle="#cccccc";c.lineWidth=2;c.lineCap="round";c.lineJoin="round";
   c.beginPath();c.moveTo(13,27);c.lineTo(13,8);c.lineTo(29,4);c.lineTo(29,23);c.stroke();
   c.beginPath();c.moveTo(13,12);c.lineTo(29,8);c.stroke();
   c.save();c.translate(9,28);c.scale(1.3,.85);c.beginPath();c.arc(0,0,4,0,Math.PI*2);c.fill();c.restore();
   c.save();c.translate(25,24);c.scale(1.3,.85);c.beginPath();c.arc(0,0,4,0,Math.PI*2);c.fill();c.restore();
  }}
 }
 MouseArea {id:hit;anchors.fill:parent;enabled:nativeApp&&!nativeApp.opening&&(!externalApp||!externalApp.busy);onClicked:nativeApp.openApp()}
 Rectangle {visible:nativeApp&&nativeApp.notice!==""&&!nativeApp.visible;x:-240;y:88;width:460;height:64;color:"#282c33";z:200
  Text {anchors.fill:parent;anchors.margins:10;text:nativeApp?nativeApp.notice:"";wrapMode:Text.Wrap;color:"white";font.pixelSize:20}
  MouseArea {anchors.fill:parent;onClicked:nativeApp.notice=""}
 }
}

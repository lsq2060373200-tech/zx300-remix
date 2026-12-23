// SPDX-License-Identifier: MIT. NetEase and Audiobooks shortcuts in the Sony top row.
import QtQuick 2.3
import QtGraphicalEffects 1.0
Rectangle {
 id: entry; objectName:"ZX300SonyCloudEntry"
 property var rootItem
 property var swipe
 property var externalApp:null
 property var nativeApp
 property var homeItem:null
 property var nativeLanguageIcon:null
 property string launchUrl:""
 property bool iconColorLoaded:false
 property color iconColor:"#dddddd"
 property int languageTintCount:0
 // Keep NetEase rightmost and Audiobooks immediately to its left. The native
 // Language Study button is hidden so the row reflows [DAC, BT, Audiobooks],
 // then the two overlays occupy the third and fourth slots.
 x:240;y:4;width:230;height:72;z:90;color:"transparent"
 visible: homeItem!==null && homeItem.visible && nativeApp && !nativeApp.visible
 function refresh(){
  try{var c=swipe.children[0].children[0].children;for(var i=0;i<c.length;i++){
   var p=c[i].item;if(p && typeof p.daIconClicked==="function" && p.icon_list!==undefined){homeItem=p;parent=p;hideNativeLanguage(p);return;}
  }}catch(e){}homeItem=null;
 }
 function hideNativeLanguage(home){
  if(!home)return;
  try{if(nativeLanguageIcon && nativeLanguageIcon.visible===false)return;}catch(e){nativeLanguageIcon=null;}
  try{
   var q=[home],n=0;
   while(q.length && n<6000){
    var p=q.shift();n++;
    if(p===entry)continue;
    var src=p.source!==undefined?String(p.source):"";
    if(src.indexOf("btn_launcher_language_normal")>=0 && p.parent){
     nativeLanguageIcon=p.parent;nativeLanguageIcon.visible=false;return;
    }
    var c=p.children||[];for(var i=0;i<c.length;i++)q.push(c[i]);
   }
  }catch(e){}
 }
 function openAudiobooks(){
  if(!homeItem||!homeItem.isAvailableLangStudy)return;
  homeItem.learningIconClicked();
 }
 // Match the icons inside Audiobooks/Language Study pages to Walkman One's COL setting.
 function readIconColor(){
  var colors=["#dddddd","#ffd2b0","#ff6757","#b1cfe5","#aed1b3"];
  var xhr=new XMLHttpRequest();
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==XMLHttpRequest.DONE)return;
   var m=/^\s*COL\s*=\s*([0-4])\s*$/m.exec(xhr.responseText||"");
   if(!m)return;
   entry.iconColor=colors[parseInt(m[1],10)];
   entry.iconColorLoaded=true;
   entry.syncLanguageIconTints();
  };
  xhr.open("GET","file:///contents/CFW/settings.txt");
  xhr.send();
 }
 function findLanguageIconTint(parent,target){
  var c=parent.children||[];
  for(var i=0;i<c.length;i++){var x=c[i];if(x && x.objectName==="ZX300LanguageIconTint" && x.target===target)return x;}
  return null;
 }
 function syncLanguageIconTints(){
  if(!swipe)return;
  var q=[swipe],n=0,count=0;
  while(q.length && n<14000){
   var p=q.shift();n++;
   var ip=p.iconPath!==undefined?String(p.iconPath):"";
   if(ip.indexOf("/assets/images/language_study/btn_language_library_filter_")>=0 && p.parent){
    var o=findLanguageIconTint(p.parent,p);
    if(!o){try{o=languageIconTintComponent.createObject(p.parent,{target:p,tintColor:entry.iconColor});}catch(e){}}
    if(o){o.tintColor=entry.iconColor;count++;}
   }
   if(count>=5)break;
   var c=p.children||[];
   for(var i=0;i<c.length;i++)q.push(c[i]);
  }
  entry.languageTintCount=count;
 }
 Component { id: languageIconTintComponent
  Item { id: languageIconTintRoot; objectName:"ZX300LanguageIconTint"
   property Item target:null
   property color tintColor:"#dddddd"
   x: target ? target.x : 0
   y: target ? target.y : 0
   width: target ? target.width : 0
   height: target ? target.height : 0
   z: target ? target.z + 1 : 1
   visible: target ? target.visible : false
   ColorOverlay { anchors.fill: parent; source: languageIconTintRoot.target; color: languageIconTintRoot.tintColor }
  }
 }
 onVisibleChanged:if(visible)entry.syncLanguageIconTints()
 Component.onCompleted: readIconColor()
 Timer {interval:3000;repeat:true;running:!entry.iconColorLoaded;onTriggered:entry.readIconColor()}
 // Stop the long-tree scan once all five filter icons are tinted; returning to
 // Home also reconciles them if a page was rebuilt.
 Timer {interval:2000;repeat:true;running:entry.languageTintCount<5;onTriggered:entry.syncLanguageIconTints()}
 Timer {interval:1500;running:homeItem===null;repeat:true;onTriggered:refresh()}
 Timer {interval:1000;repeat:true;running:entry.homeItem!==null && entry.visible;onTriggered:entry.hideNativeLanguage(entry.homeItem)}
 // Sony's own Language Study button image and click target, now in slot three.
 Image {id:audiobookIcon;x:0;y:-4;width:115;height:88
  source:entry.homeItem?entry.homeItem.function_icon_info[audiobookHit.pressed?"language_icon_pressed":"language_icon_normal"]:""
  smooth:false;visible:entry.homeItem&&entry.homeItem.isAvailableLangStudy
 }
 MouseArea {id:audiobookHit;x:0;y:0;width:115;height:parent.height
  enabled:entry.homeItem&&entry.homeItem.isAvailableLangStudy&&nativeApp&&!nativeApp.opening&&(!externalApp||!externalApp.busy)
  onClicked:entry.openAudiobooks()
 }
 // Reuse Sony's actual function-icon ring so its raster, colour and width
 // match exactly. Mask only the DAC lettering inside the circle.
 Item {x:125;y:0;width:105;height:72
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
 }
 MouseArea {id:hit;x:115;y:0;width:115;height:parent.height;enabled:nativeApp&&!nativeApp.opening&&(!externalApp||!externalApp.busy);onClicked:nativeApp.openApp()}
 Rectangle {visible:nativeApp&&nativeApp.notice!==""&&!nativeApp.visible;x:-240;y:88;width:460;height:64;color:"#282c33";z:200
  Text {anchors.fill:parent;anchors.margins:10;text:nativeApp?nativeApp.notice:"";wrapMode:Text.Wrap;color:"white";font.pixelSize:20}
  MouseArea {anchors.fill:parent;onClicked:nativeApp.notice=""}
 }
}

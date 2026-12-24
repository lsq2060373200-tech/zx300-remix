// SPDX-License-Identifier: MIT. File sharing shortcut in the Sony home library grid.
import QtQuick 2.3
Rectangle {
 id: entry; objectName:"ZX300SonyWebDavEntry"
 property var rootItem
 property var swipe
 property var nativeApp
 property var homeItem:null
 property var libraryPager:null
 property var scrollingPager:null
 property int librarySlot:-1
 property bool pageOpen:false
 property bool starting:false
 property bool startedSession:false
 property bool waitingSession:false
 property bool sessionVisible:false
 property bool pending:false
 property bool sharing:false
 property string key:""
 property string stateText:"正在读取 WebDAV 服务…"
 property string address:""
 property string message:""
 property int requestEpoch:0
 property var page:null
 x:libraryPager&&librarySlot>=0?Math.floor(librarySlot/libraryPager.iconCountPerPage)*libraryPager.width+librarySlot%libraryPager.columnCount*width:0
 y:libraryPager&&librarySlot>=0?Math.floor((librarySlot%libraryPager.iconCountPerPage)/libraryPager.columnCount)*height:0
 width:libraryPager?libraryPager.cellWidth:240;height:libraryPager?libraryPager.cellHeight:100;z:91
 color:hit.pressed?"#202020":"transparent"
 visible:!pageOpen&&homeItem!==null&&librarySlot>=0&&homeItem.visible&&libraryPager&&!libraryPager.iconAnimation&&nativeApp&&!nativeApp.visible
 function placeInLibrary(home){
  var queue=[home],grid=null,pager=null;
  for(var n=0;n<queue.length&&n<250;n++){
   var item=queue[n];if(item===entry)continue;
   if(typeof item.gridViewBinding==="function"&&item.contentItem)grid=item;
   if(item.objectName==="ZX300SonyHomeMotion")pager=item;
   var children=item.children||[];for(var j=0;j<children.length;j++)queue.push(children[j]);
  }
  librarySlot=-1;
  if(!grid||!home.icon_list||typeof home.icon_list.get!=="function")return false;
  var model=home.icon_list,count=typeof model.count==="function"?model.count():model.count;
  for(var i=0;i<count;i++){
   var row=model.get(i);
   var label=String(row.icon_name_oneline||row.icon_name||"");
   var file=String(row.file_name||"");
   if(label!=="文件夹"&&file.indexOf("filter_folders")<0)continue;
   var slot=i+grid.columnCount;
   // Only use the empty cell directly below the folder icon on the same page.
   // Never cover a stock icon after the user reorders the library.
   if(Math.floor(i/grid.iconCountPerPage)!==Math.floor(slot/grid.iconCountPerPage)||slot<count)return false;
   homeItem=home;libraryPager=grid;scrollingPager=pager||grid;
   parent=scrollingPager.contentItem;librarySlot=slot;return true;
  }
  return false;
 }
 function refresh(){
  try{
   var c=swipe.children[0].children[0].children;
   for(var i=0;i<c.length;i++){
    var p=c[i].item;
    if(p&&typeof p.daIconClicked==="function"&&p.icon_list!==undefined){homeItem=p;placeInLibrary(p);return;}
   }
  }catch(e){}
  homeItem=null;librarySlot=-1;
 }
 function readKey(){
  var xhr=new XMLHttpRequest(),epoch=requestEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==requestEpoch||!entry.pageOpen)return;
   var k=String(xhr.responseText||"").replace(/[\r\n]/g,"");
   if(!/^\/[0-9a-f]{32}\/$/.test(k)){entry.stateText="WebDAV 服务未安装";entry.message="请检查播放器上的文件共享配置";return;}
   entry.key=k;entry.refreshState();
  };
  xhr.open("GET","file:///data/zx-dav2/key");xhr.send();
 }
 function applyState(raw){
  var s=String(raw||"").replace(/^\s+|\s+$/g,"");
  if(s==="OFF"){entry.stateText="共享已关闭";entry.address="";entry.sharing=false;entry.message="";}
  else if(s==="NO_WIFI"){entry.stateText="未连接 WiFi";entry.address="";entry.sharing=false;entry.message="打开网易云会自动连接已保存的 WiFi；请保持本页开启。";}
  else if(s==="BIND_FAILED"){entry.stateText="无法绑定共享端口";entry.address="";entry.sharing=false;entry.message="请关闭后重试。";}
  else if(s.indexOf("http://")===0){entry.stateText="共享已开启";entry.address=s;entry.sharing=true;entry.message="";}
  else{entry.stateText="WebDAV 服务未运行";entry.address="";entry.sharing=false;entry.message=s;}
 }
 function control(op,method){
  if(!entry.pageOpen||!entry.key||entry.pending)return;
  entry.pending=true;
  var xhr=new XMLHttpRequest(),epoch=requestEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==requestEpoch||!entry.pageOpen)return;
   entry.pending=false;
   if(xhr.status!==200){entry.stateText="WebDAV 服务未运行";entry.address="";entry.sharing=false;entry.message="无法连接到文件共享服务";return;}
   entry.applyState(xhr.responseText);
  };
  xhr.open(method||"POST","http://127.0.0.1:18084"+entry.key+op);xhr.send();
 }
 function refreshState(){control("state","GET");}
 function toggle(){
  if(entry.pending||!entry.key)return;
  entry.control(entry.sharing?"off":"on","POST");
 }
 function openPage(){
  if(entry.pageOpen||!entry.rootItem)return;
  entry.pageOpen=true;entry.starting=true;entry.startedSession=false;entry.waitingSession=false;
  entry.sessionVisible=false;entry.pending=false;entry.sharing=false;entry.key="";
  entry.address="";entry.message="";entry.stateText="正在读取 WebDAV 服务…";entry.requestEpoch++;
  entry.page=pageComponent.createObject(entry.rootItem,{});
  if(!entry.page){entry.pageOpen=false;entry.starting=false;return;}
  entry.readKey();
  if(entry.nativeApp&&!entry.nativeApp.visible){
   entry.startedSession=true;entry.waitingSession=true;
   if(!entry.nativeApp.opening)entry.nativeApp.openApp();
  }else if(entry.nativeApp){
   entry.sessionVisible=true;
  }
  entry.starting=false;
 }
 function closePage(){
  if(!entry.pageOpen)return;
  if(entry.sharing&&entry.key){
   try{var xhr=new XMLHttpRequest();xhr.open("POST","http://127.0.0.1:18084"+entry.key+"off");xhr.send();}catch(e){}
  }
  entry.pageOpen=false;entry.starting=false;entry.waitingSession=false;
  entry.requestEpoch++;entry.pending=false;
  if(entry.page){entry.page.destroy();entry.page=null;}
  if(entry.startedSession&&entry.nativeApp)entry.nativeApp.closeApp();
  entry.startedSession=false;entry.sessionVisible=false;
 }
 function uninstall(){
  entry.pageOpen=false;entry.requestEpoch++;
  if(entry.page){entry.page.destroy();entry.page=null;}
 }
 Component.onDestruction:uninstall()
 Timer {interval:1500;repeat:true;running:!entry.homeItem||(entry.homeItem.visible&&entry.nativeApp&&!entry.nativeApp.visible);onTriggered:entry.refresh()}
 Timer {interval:2000;repeat:true;running:entry.pageOpen;onTriggered:if(entry.key)entry.refreshState()}
 Timer {interval:300;repeat:true;running:entry.pageOpen&&entry.startedSession;onTriggered:{
  var a=entry.nativeApp;if(!a)return;
  if(a.visible){entry.waitingSession=false;entry.sessionVisible=true;}
  else if(entry.sessionVisible){entry.closePage();}
  else if(entry.waitingSession&&!a.opening){entry.waitingSession=false;entry.startedSession=false;entry.message=a.notice||"无法打开文件共享，请先暂停 Sony 播放";}
 }}
 Item {x:12;y:(entry.height-height)/2;width:64;height:64;scale:Math.min(1,Math.max(0,(entry.height-4)/64))
  Image {id:ring;x:-26;y:-12;width:115;height:88;source:entry.homeItem?entry.homeItem.function_icon_info["dac_icon_normal"]:"";smooth:false}
  Rectangle {anchors.fill:parent;radius:32;color:"transparent";border.color:"#aaaaaa";border.width:1;visible:ring.status!==Image.Ready;antialiasing:true}
  Rectangle {x:4;y:4;width:56;height:56;radius:28;color:"#000000";antialiasing:true}
  Rectangle {x:15;y:19;width:15;height:9;radius:3;color:"#c8c8c8";antialiasing:true}
  Rectangle {x:15;y:23;width:34;height:22;radius:3;color:"#cccccc";antialiasing:true}
  Rectangle {x:16;y:26;width:32;height:1;color:"#6c6c6c"}
 }
 Text {x:84;width:Math.max(0,entry.width-96);anchors.verticalCenter:parent.verticalCenter;text:"文件";color:"#eeeeee";font.pixelSize:24;elide:Text.ElideRight}
 MouseArea {id:hit;objectName:"SonyWebDavHit";anchors.fill:parent;enabled:!entry.pageOpen;onClicked:entry.openPage()}
 Component {id:pageComponent
  Rectangle {
   id:webdavPage;objectName:"SonyWebDavPage";anchors.fill:parent;z:100000;color:"#101418"
   MouseArea {anchors.fill:parent}
   Rectangle {x:0;y:0;width:parent.width;height:100;color:"#14191e"
    Text {x:24;y:27;text:"文件共享";color:"#83dfc6";font.pixelSize:30;font.bold:true}
    Text {x:24;y:66;text:"WALKMAN · ZX300 · WebDAV";color:"#a3acb8";font.pixelSize:15;font.letterSpacing:1}
    Rectangle {objectName:"WebDavClose";x:parent.width-106;y:22;width:82;height:56;radius:28;color:closeHit.pressed?"#34424f":"#222b34"
     Text {anchors.centerIn:parent;text:"返回";color:"#eaeef3";font.pixelSize:21}
     MouseArea {id:closeHit;anchors.fill:parent;onClicked:entry.closePage()}
    }
   }
   Text {objectName:"WebDavState";x:24;y:132;width:parent.width-48;text:entry.stateText;color:"#eaeef3";font.pixelSize:28;font.bold:true;elide:Text.ElideRight}
   Text {objectName:"WebDavAddress";x:24;y:176;width:parent.width-48;text:entry.address;color:"#83dfc6";font.pixelSize:22;elide:Text.ElideMiddle;visible:entry.address!==""}
   Text {objectName:"WebDavMessage";x:24;y:entry.address!==""?218:176;width:parent.width-48;text:entry.message;color:"#a3acb8";font.pixelSize:18;wrapMode:Text.Wrap;visible:entry.message!==""}
   Rectangle {objectName:"WebDavToggle";x:24;y:280;width:parent.width-48;height:74;radius:18
    color:entry.sharing?(toggleHit.pressed?"#5a3535":"#3a2a2a"):(toggleHit.pressed?"#6bc9b2":"#8ce5cc")
    opacity:entry.pending||entry.key===""?0.42:1
    Text {anchors.centerIn:parent;text:entry.pending?"请稍候…":(entry.sharing?"关闭共享":"开启共享");color:entry.sharing?"#f0d6d6":"#10251d";font.pixelSize:24;font.bold:true}
    MouseArea {id:toggleHit;anchors.fill:parent;enabled:!entry.pending&&entry.key!==""&&entry.pageOpen;onClicked:entry.toggle()}
   }
   Text {x:24;y:390;width:parent.width-48;color:"#c8c4d0";font.pixelSize:20;lineHeight:1.35;wrapMode:Text.Wrap
    text:"1. 手机或电脑连接与播放器相同的 WiFi。\n2. 电脑访达：前往 → 连接服务器；也可使用 WebDAV 客户端。\n3. 使用上面的地址，选择“访客”或匿名访问。"
   }
   Text {x:24;y:540;width:parent.width-48;color:"#a3acb8";font.pixelSize:18;lineHeight:1.4;wrapMode:Text.Wrap
    text:"共享根目录为 /contents；系统组件、程序和隐藏目录不会显示。同一网段可免密读写，请仅在可信 WiFi 下使用。\n\n离开此页会退出共享并返回 Sony 主页。"
   }
   Text {x:24;y:parent.height-54;width:parent.width-48;text:"WebDAV · 文件管理";color:"#83dfc6";font.pixelSize:15;font.letterSpacing:2;horizontalAlignment:Text.AlignRight}
  }
 }
}

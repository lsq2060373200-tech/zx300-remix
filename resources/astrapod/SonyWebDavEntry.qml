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
 property bool pending:false
 property bool statePolling:false
 property bool wifiPending:false
 property bool sharing:false
 property bool wifiUp:false
 property bool wifiWanted:false
 property string key:""
 property string stateText:"正在读取 WebDAV 服务…"
 property string address:""
 property string message:""
 property string wifiText:"正在读取 WiFi 配置…"
 property bool wifiPageOpen:false
 property bool wifiScanning:false
 property bool wifiScanBusy:false
 property int wifiScanTicks:0
 property var wifiNetworks:[]
 property string wifiScanError:""
 property bool wifiPasswordMode:false
 property string wifiTarget:""
 property string wifiPassword:""
 property bool wifiCaps:false
 property int wifiLayout:0
 property var wifiRows: entry.wifiLayout===0?["qwertyuiop","asdfghjkl","zxcvbnm"]:entry.wifiLayout===1?["1234567890","-/:;()$&@\"",".,?!'_"]:["#%*+<=>[]","{}|^~"+String.fromCharCode(92)+String.fromCharCode(96)]
 property bool wifiConnectBusy:false
 property bool wifiConnectWaiting:false
 property bool wifiConnectPolling:false
 property string wifiConnectError:""
 property string wifiConnectTarget:""
 property int wifiEpoch:0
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
   entry.key=k;entry.wifiOn();entry.refreshState();
  };
  xhr.open("GET","file:///data/zx-dav2/key");xhr.send();
 }
 function applyState(raw){
  var s=String(raw||"").replace(/^\s+|\s+$/g,"");
  if(s==="OFF"){entry.stateText="共享已关闭";entry.address="";entry.sharing=false;entry.message="";}
  else if(s==="NO_WIFI"){entry.stateText="未连接 WiFi";entry.address="";entry.sharing=false;entry.message="正在等待 WiFi 连接；连接后请再开启共享。";}
  else if(s==="BIND_FAILED"){entry.stateText="无法绑定共享端口";entry.address="";entry.sharing=false;entry.message="请关闭后重试。";}
  else if(s.indexOf("http://")===0){entry.stateText="共享已开启";entry.address=s;entry.sharing=true;entry.message="";}
  else{entry.stateText="WebDAV 服务未运行";entry.address="";entry.sharing=false;entry.message=s;}
 }
 function control(op,method,busy){
  if(!entry.pageOpen||!entry.key)return;
  if(busy){if(entry.pending)return;entry.pending=true;}
  else{if(entry.pending||entry.statePolling)return;entry.statePolling=true;}
  var xhr=new XMLHttpRequest(),epoch=requestEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==requestEpoch||!entry.pageOpen)return;
   if(busy)entry.pending=false;else entry.statePolling=false;
   if(!busy&&entry.pending)return;
   if(xhr.status!==200){entry.stateText="WebDAV 服务未运行";entry.address="";entry.sharing=false;entry.message="无法连接到文件共享服务";return;}
   entry.applyState(xhr.responseText);
  };
  xhr.open(method||"POST","http://127.0.0.1:18084"+entry.key+op);xhr.send();
 }
 function refreshState(){control("state","GET",false);}
 function toggle(){
  if(entry.pending||!entry.key||!entry.wifiUp)return;
  entry.control(entry.sharing?"off":"on","POST",true);
 }
 function wifiOn(){
  if(!entry.pageOpen||!entry.key||entry.wifiPending)return;
  entry.wifiWanted=true;entry.wifiText="正在连接 WiFi…";entry.wifiPending=true;
  var xhr=new XMLHttpRequest(),epoch=requestEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==requestEpoch||!entry.pageOpen)return;
   entry.wifiPending=false;
   if(xhr.status!==200){entry.wifiText="WiFi 服务不可用";entry.message="无法请求连接 WiFi";return;}
   entry.wifiText="正在连接 WiFi…";entry.refreshWifi();
  };
  xhr.open("POST","http://127.0.0.1:18084"+entry.key+"wifi/on");xhr.send();
 }
 function wifiOff(){
  if(!entry.key)return;
  entry.wifiWanted=false;entry.wifiUp=false;entry.wifiText="WiFi 已关闭";
  var xhr=new XMLHttpRequest();xhr.open("POST","http://127.0.0.1:18084"+entry.key+"wifi/off");xhr.send();
 }
 function refreshWifi(){
  if(!entry.pageOpen||!entry.key||entry.wifiPending)return;
  entry.wifiPending=true;
  var xhr=new XMLHttpRequest(),epoch=requestEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==requestEpoch||!entry.pageOpen)return;
   entry.wifiPending=false;
   if(xhr.status!==200){entry.wifiUp=false;entry.wifiText="WiFi 状态不可用";return;}
   var s=String(xhr.responseText||"").replace(/\s/g,"");
   entry.wifiUp=(s==="CONNECTED");
   if(entry.wifiUp)entry.wifiText="WiFi 已连接";
   else entry.wifiText=entry.wifiWanted?"正在连接 WiFi…":"WiFi 已关闭";
  };
  xhr.open("GET","http://127.0.0.1:18084"+entry.key+"wifi");xhr.send();
 }
 function toggleWifi(){
  if(entry.wifiPending||!entry.key)return;
  if(entry.wifiUp||entry.wifiWanted)entry.wifiOff();else entry.wifiOn();
 }
 function decodeWifiSsid(s){
  try{return decodeURIComponent(String(s).replace(/\\x([0-9a-fA-F]{2})/g,"%$1"));}catch(e){return String(s);}
 }
 function wifiSecurity(flags){
  var f=String(flags||"");
  if(/WPA3|SAE/.test(f))return "WPA3";
  if(/WPA2/.test(f))return "WPA2";
  if(/WPA/.test(f))return "WPA";
  if(/WEP/.test(f))return "WEP";
  return "开放";
 }
 function parseWifiText(text){
  var found=[],by={},lines=String(text||"").split("\n");
  for(var i=0;i<lines.length;i++){
   var line=lines[i].replace(/\r$/,"");
   if(!line||line.indexOf("bssid /")===0||line.indexOf("NVRAM WARNING")>=0)continue;
   var f=line.split("\t");if(f.length<5)continue;
   var ssid=entry.decodeWifiSsid(String(f[4]).replace(/\r$/,""));if(!ssid)continue;
   var sig=parseInt(f[2],10);if(isNaN(sig))sig=-999;
   var sec=entry.wifiSecurity(f[3]);
   if(by[ssid]!==undefined){var old=found[by[ssid]];if(sig>old.signal){old.signal=sig;old.security=sec;}continue;}
   by[ssid]=found.length;found.push({name:ssid,security:sec,signal:sig});
  }
  found.sort(function(a,b){return b.signal-a.signal;});
  return found;
 }
 function resetWifiPanel(){
  entry.wifiEpoch++;
  entry.wifiPageOpen=false;entry.wifiPasswordMode=false;entry.wifiTarget="";entry.wifiPassword="";entry.wifiCaps=false;entry.wifiLayout=0;
  entry.wifiScanning=false;entry.wifiScanBusy=false;entry.wifiScanTicks=0;entry.wifiScanError="";entry.wifiNetworks=[];
  entry.wifiConnectBusy=false;entry.wifiConnectWaiting=false;entry.wifiConnectPolling=false;entry.wifiConnectError="";entry.wifiConnectTarget="";
 }
 function closeWifiPage(){entry.resetWifiPanel();}
 function openWifiPage(){
  if(!entry.pageOpen||!entry.key)return;
  entry.resetWifiPanel();entry.wifiPageOpen=true;entry.scanWifi();
 }
 function scanWifi(){
  if(!entry.pageOpen||!entry.key||entry.wifiScanBusy)return;
  entry.wifiScanBusy=true;entry.wifiScanning=true;entry.wifiScanTicks=0;entry.wifiScanError="";entry.wifiConnectError="";entry.wifiNetworks=[];
  var xhr=new XMLHttpRequest(),epoch=wifiEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==entry.wifiEpoch||!entry.pageOpen||!entry.wifiPageOpen)return;
   entry.wifiScanBusy=false;
   if(xhr.status!==202&&xhr.status!==200){entry.wifiScanning=false;entry.wifiScanError="WiFi 扫描不可用";}
  };
  xhr.open("POST","http://127.0.0.1:18084"+entry.key+"wifi/scan");xhr.send();
 }
 function pollWifiScan(){
  if(!entry.pageOpen||!entry.key||!entry.wifiPageOpen||!entry.wifiScanning||entry.wifiScanBusy)return;
  entry.wifiScanBusy=true;
  var xhr=new XMLHttpRequest(),epoch=wifiEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==entry.wifiEpoch||!entry.pageOpen||!entry.wifiPageOpen)return;
   entry.wifiScanBusy=false;
   if(xhr.status!==200){entry.wifiScanning=false;entry.wifiScanError="WiFi 扫描不可用";return;}
   var s=String(xhr.responseText||"").replace(/^\s+|\s+$/g,"");
   if(s===""||s==="PENDING"){entry.wifiScanTicks++;if(entry.wifiScanTicks>20){entry.wifiScanning=false;entry.wifiScanError="扫描超时，请重试";}return;}
   if(s.indexOf("ERROR")===0){entry.wifiScanning=false;entry.wifiScanError="扫描失败，请重试";return;}
   entry.wifiNetworks=entry.parseWifiText(s);entry.wifiScanError=entry.wifiNetworks.length?"":"未发现 WiFi";entry.wifiScanning=false;
  };
  xhr.open("GET","http://127.0.0.1:18084"+entry.key+"wifi/scan");xhr.send();
 }
 function wifiPick(index){
  if(entry.wifiConnectBusy||!entry.wifiNetworks[index])return;
  var n=entry.wifiNetworks[index];entry.wifiConnectTarget=n.name;entry.wifiConnectError="";
  if(n.security==="开放"){entry.connectWifi(n.name,"",false);return;}
  entry.wifiTarget=n.name;entry.wifiPassword="";entry.wifiCaps=false;entry.wifiLayout=0;entry.wifiPasswordMode=true;
 }
 function wifiBackToList(){entry.wifiPasswordMode=false;entry.wifiTarget="";entry.wifiPassword="";entry.wifiConnectError="";}
 function wifiAppend(ch){
  if(!entry.wifiPasswordMode||entry.wifiConnectBusy||entry.wifiPassword.length>=63)return;
  entry.wifiPassword+=ch;entry.wifiConnectError="";
 }
 function wifiBackspace(){
  if(!entry.wifiPasswordMode||entry.wifiConnectBusy)return;
  entry.wifiPassword=entry.wifiPassword.slice(0,-1);
 }
 function wifiCycles(){entry.wifiLayout=(entry.wifiLayout+1)%3;}
 function wifiSubmit(){
  if(!entry.wifiPasswordMode||entry.wifiConnectBusy||!entry.wifiTarget)return;
  if(entry.wifiPassword.length<8){entry.wifiConnectError="密码需为 8–63 位";return;}
  entry.connectWifi(entry.wifiTarget,entry.wifiPassword,true);
 }
 function connectWifi(ssid,password,secure){
  if(!entry.pageOpen||!entry.key||entry.wifiConnectBusy)return;
  entry.wifiConnectBusy=true;entry.wifiConnectWaiting=false;entry.wifiConnectPolling=false;entry.wifiConnectError="";entry.wifiConnectTarget=ssid;
  var body=encodeURIComponent(ssid)+"\n"+encodeURIComponent(password)+"\n"+(secure?"1":"0");
  var xhr=new XMLHttpRequest(),epoch=wifiEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==entry.wifiEpoch||!entry.pageOpen||!entry.wifiPageOpen)return;
   if(xhr.status!==202&&xhr.status!==200){entry.wifiConnectBusy=false;entry.wifiConnectError="连接服务不可用";return;}
   entry.wifiPasswordMode=false;entry.wifiConnectWaiting=true;
  };
  xhr.open("POST","http://127.0.0.1:18084"+entry.key+"wifi/connect");xhr.send(body);
 }
 function pollWifiConnect(){
  if(!entry.pageOpen||!entry.key||!entry.wifiPageOpen||!entry.wifiConnectBusy||!entry.wifiConnectWaiting||entry.wifiConnectPolling)return;
  entry.wifiConnectPolling=true;
  var xhr=new XMLHttpRequest(),epoch=wifiEpoch;
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4||epoch!==entry.wifiEpoch||!entry.pageOpen||!entry.wifiPageOpen)return;
   entry.wifiConnectPolling=false;
   if(xhr.status!==200){entry.wifiConnectBusy=false;entry.wifiConnectWaiting=false;entry.wifiConnectError="连接状态不可用";return;}
   var s=String(xhr.responseText||"").replace(/^\s+|\s+$/g,"");
   if(s===""||s==="PENDING")return;
   entry.wifiConnectBusy=false;entry.wifiConnectWaiting=false;
   if(s==="OK"){entry.wifiConnectError="";entry.closeWifiPage();return;}
   entry.wifiConnectError=s==="FAIL"?"连接失败，请检查密码或信号":s;
  };
  xhr.open("GET","http://127.0.0.1:18084"+entry.key+"wifi/connect");xhr.send();
 }
 function openPage(){
  if(entry.pageOpen||!entry.rootItem)return;
  entry.resetWifiPanel();
  entry.pageOpen=true;entry.pending=false;entry.statePolling=false;entry.wifiPending=false;
  entry.sharing=false;entry.wifiUp=false;entry.wifiWanted=false;entry.key="";
  entry.address="";entry.message="";entry.stateText="正在读取 WebDAV 服务…";entry.wifiText="正在读取 WiFi 配置…";entry.requestEpoch++;
  entry.page=pageComponent.createObject(entry.rootItem,{});
  if(!entry.page){entry.pageOpen=false;return;}
  entry.readKey();
 }
 function closePage(){
  if(!entry.pageOpen)return;
  if(entry.key){
   try{
    var off=new XMLHttpRequest();off.open("POST","http://127.0.0.1:18084"+entry.key+"off");off.send();
    var wifi=new XMLHttpRequest();wifi.open("POST","http://127.0.0.1:18084"+entry.key+"wifi/off");wifi.send();
   }catch(e){}
  }
  entry.wifiWanted=false;entry.wifiUp=false;entry.sharing=false;
  entry.closeWifiPage();
  entry.pageOpen=false;entry.requestEpoch++;entry.pending=false;entry.statePolling=false;entry.wifiPending=false;
  if(entry.page){entry.page.destroy();entry.page=null;}
 }
 function uninstall(){
  if(entry.pageOpen){
   if(entry.key){
    try{
     var off=new XMLHttpRequest();off.open("POST","http://127.0.0.1:18084"+entry.key+"off");off.send();
     var wifi=new XMLHttpRequest();wifi.open("POST","http://127.0.0.1:18084"+entry.key+"wifi/off");wifi.send();
    }catch(e){}
   }
  }
  entry.closeWifiPage();
  entry.pageOpen=false;entry.requestEpoch++;entry.pending=false;entry.statePolling=false;entry.wifiPending=false;
  if(entry.page){entry.page.destroy();entry.page=null;}
 }
 Component.onDestruction:uninstall()
 Timer {interval:1500;repeat:true;running:!entry.homeItem||(entry.homeItem.visible&&entry.nativeApp&&!entry.nativeApp.visible);onTriggered:entry.refresh()}
 Timer {interval:2000;repeat:true;running:entry.pageOpen;onTriggered:{if(entry.key){entry.refreshState();entry.refreshWifi();}}}
 Timer {interval:700;repeat:true;running:entry.wifiPageOpen&&entry.wifiScanning;onTriggered:entry.pollWifiScan()}
 Timer {interval:700;repeat:true;running:entry.wifiPageOpen&&entry.wifiConnectBusy&&entry.wifiConnectWaiting;onTriggered:entry.pollWifiConnect()}
 Item {x:12;y:(entry.height-height)/2;width:64;height:64;scale:Math.min(1,Math.max(0,(entry.height-4)/64))
  Image {id:ring;x:-26;y:-12;width:115;height:88;source:entry.homeItem?entry.homeItem.function_icon_info["dac_icon_normal"]:"";smooth:false}
  Rectangle {anchors.fill:parent;radius:32;color:"transparent";border.color:"#aaaaaa";border.width:1;visible:ring.status!==Image.Ready;antialiasing:true}
  Rectangle {x:4;y:4;width:56;height:56;radius:28;color:"#000000";antialiasing:true}
  Rectangle {x:15;y:19;width:15;height:9;radius:3;color:"#c8c8c8";antialiasing:true}
  Rectangle {x:15;y:23;width:34;height:22;radius:3;color:"#cccccc";antialiasing:true}
  Rectangle {x:16;y:26;width:32;height:1;color:"#6c6c6c"}
 }
 Text {x:84;width:Math.max(0,entry.width-96);anchors.verticalCenter:parent.verticalCenter;text:"文件共享";color:"#eeeeee";font.pixelSize:24;elide:Text.ElideRight}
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
   Rectangle {objectName:"WebDavWifiBar";x:24;y:274;width:parent.width-48;height:46;radius:14;color:"#171b20"
    Text {objectName:"WebDavWifiText";x:14;anchors.verticalCenter:parent.verticalCenter;width:parent.width-204;text:entry.wifiText;color:entry.wifiUp?"#83dfc6":"#c8c4d0";font.pixelSize:18;elide:Text.ElideRight}
    Rectangle {objectName:"WebDavWifiChoose";x:parent.width-188;y:6;width:78;height:34;radius:17;color:wifiChooseHit.pressed?"#34424f":"#222b34"
     Text {anchors.centerIn:parent;text:"选择";color:"#eaeef3";font.pixelSize:16}
     MouseArea {id:wifiChooseHit;anchors.fill:parent;enabled:entry.key!==""&&entry.pageOpen;onClicked:entry.openWifiPage()}
    }
    Rectangle {x:parent.width-98;y:6;width:86;height:34;radius:17;color:wifiHit.pressed?"#34424f":"#222b34"
     Text {anchors.centerIn:parent;text:entry.wifiUp?"断开":(entry.wifiWanted?"取消":"连接");color:"#eaeef3";font.pixelSize:16}
     MouseArea {id:wifiHit;anchors.fill:parent;enabled:!entry.wifiPending&&entry.key!==""&&entry.pageOpen;onClicked:entry.toggleWifi()}
    }
   }
   Rectangle {objectName:"WebDavToggle";x:24;y:338;width:parent.width-48;height:70;radius:18
    color:entry.sharing?(toggleHit.pressed?"#5a3535":"#3a2a2a"):(toggleHit.pressed?"#6bc9b2":"#8ce5cc")
    opacity:entry.pending||entry.key===""||(!entry.sharing&&!entry.wifiUp)?0.42:1
    Text {anchors.centerIn:parent;text:entry.pending?"请稍候…":(entry.sharing?"关闭共享":(entry.wifiUp?"开启共享":"请先连接 WiFi"));color:entry.sharing?"#f0d6d6":"#10251d";font.pixelSize:24;font.bold:true}
    MouseArea {id:toggleHit;anchors.fill:parent;enabled:!entry.pending&&entry.key!==""&&(entry.sharing||entry.wifiUp)&&entry.pageOpen;onClicked:entry.toggle()}
   }
   Text {x:24;y:430;width:parent.width-48;color:"#c8c4d0";font.pixelSize:20;lineHeight:1.35;wrapMode:Text.Wrap
    text:"本页自行连接 WiFi，不打开网易云。\n1. 点“选择”扫描并连接 WiFi。\n2. 手机/电脑连接同一 WiFi。\n3. 用上方地址，访客/匿名访问。"
   }
   Text {x:24;y:610;width:parent.width-48;color:"#a3acb8";font.pixelSize:18;lineHeight:1.4;wrapMode:Text.Wrap
    text:"共享 /contents；系统、程序和隐藏目录不显示。\n同一网段可免密读写，请仅在可信 WiFi 下使用。\n离开此页会退出共享并断开 WiFi。"
   }
   Text {x:24;y:parent.height-54;width:parent.width-48;text:"WebDAV · 文件管理";color:"#83dfc6";font.pixelSize:15;font.letterSpacing:2;horizontalAlignment:Text.AlignRight}
   Rectangle {id:wifiPage;objectName:"WebDavWifiPage";anchors.fill:parent;z:50;visible:entry.wifiPageOpen;color:"#101418"
    MouseArea {anchors.fill:parent}
    Rectangle {x:0;y:0;width:parent.width;height:100;color:"#14191e"
     Text {x:24;y:27;text:"选择 WiFi";color:"#83dfc6";font.pixelSize:30;font.bold:true}
     Text {x:24;y:66;text:"WALKMAN · ZX300 · WebDAV";color:"#a3acb8";font.pixelSize:15;font.letterSpacing:1}
     Rectangle {objectName:"WebDavWifiBack";x:parent.width-106;y:22;width:82;height:56;radius:28;color:wifiBackHit.pressed?"#34424f":"#222b34"
      Text {anchors.centerIn:parent;text:"返回";color:"#eaeef3";font.pixelSize:21}
      MouseArea {id:wifiBackHit;anchors.fill:parent;onClicked:entry.closeWifiPage()}
     }
    }
    Text {objectName:"WebDavWifiScanState";x:24;y:132;width:parent.width-200;text:entry.wifiConnectError!==""?entry.wifiConnectError:(entry.wifiConnectBusy?"正在连接…":(entry.wifiScanning?"正在扫描…":(entry.wifiScanError?entry.wifiScanError:(entry.wifiNetworks.length?"附近的 WiFi":"未发现 WiFi"))));color:entry.wifiConnectError!==""?"#f0a0a0":"#eaeef3";font.pixelSize:24;font.bold:true;elide:Text.ElideRight}
    Text {x:24;y:168;width:parent.width-48;text:"选择附近的网络；加密网络需要输入密码。";color:"#a3acb8";font.pixelSize:17;elide:Text.ElideRight}
    Rectangle {objectName:"WebDavWifiRescan";x:parent.width-156;y:128;width:132;height:44;radius:22;color:wifiScanHit.pressed?"#34424f":"#222b34";opacity:entry.wifiScanning||entry.wifiConnectBusy?0.45:1
     Text {anchors.centerIn:parent;text:entry.wifiScanning?"扫描中…":"重新扫描";color:"#eaeef3";font.pixelSize:18}
     MouseArea {id:wifiScanHit;anchors.fill:parent;enabled:!entry.wifiScanning&&!entry.wifiConnectBusy;onClicked:entry.scanWifi()}
    }
    ListView {id:wifiList;objectName:"WebDavWifiList";x:24;y:210;width:parent.width-48;height:parent.height-240;clip:true;spacing:10;model:entry.wifiNetworks;visible:!entry.wifiPasswordMode
     delegate: Rectangle {width:wifiList.width;height:86;radius:16;color:wifiPickHit.pressed?"#2b3742":"#171b20";border.width:1;border.color:"#28313a"
      property var net:entry.wifiNetworks[index]
      Text {x:16;y:14;width:parent.width-32;text:net?net.name:"";color:"#eaeef3";font.pixelSize:23;elide:Text.ElideRight}
      Text {x:16;y:48;width:parent.width-32;text:net?net.security+" · "+net.signal+" dBm":" ";color:"#a3acb8";font.pixelSize:16;elide:Text.ElideRight}
      MouseArea {id:wifiPickHit;anchors.fill:parent;enabled:!entry.wifiConnectBusy;onClicked:entry.wifiPick(index)}
     }
    }
    Text {x:24;y:320;width:parent.width-48;horizontalAlignment:Text.AlignHCenter;visible:entry.wifiNetworks.length===0&&!entry.wifiScanning&&!entry.wifiPasswordMode;text:"点“重新扫描”查找 WiFi";color:"#a3acb8";font.pixelSize:20}
    Rectangle {id:wifiPasswordPage;objectName:"WebDavWifiPwPage";anchors.fill:parent;visible:entry.wifiPasswordMode;color:"#101418";z:5
     MouseArea {anchors.fill:parent}
     Rectangle {x:0;y:0;width:parent.width;height:100;color:"#14191e"
      Text {x:24;y:27;text:"连接 WiFi";color:"#83dfc6";font.pixelSize:30;font.bold:true}
      Text {x:24;y:66;text:"输入密码以连接此网络";color:"#a3acb8";font.pixelSize:15}
      Rectangle {objectName:"WebDavWifiPwBack";x:parent.width-140;y:22;width:116;height:56;radius:28;color:pwBackHit.pressed?"#34424f":"#222b34"
       Text {anchors.centerIn:parent;text:"返回列表";color:"#eaeef3";font.pixelSize:18}
       MouseArea {id:pwBackHit;anchors.fill:parent;enabled:!entry.wifiConnectBusy;onClicked:entry.wifiBackToList()}
      }
     }
     Text {objectName:"WebDavWifiTarget";x:24;y:120;width:parent.width-48;text:entry.wifiTarget;color:"#eaeef3";font.pixelSize:24;font.bold:true;elide:Text.ElideRight}
     Rectangle {x:24;y:174;width:parent.width-48;height:56;radius:12;color:"#171b20";border.width:1;border.color:"#33414d"
      Text {x:14;anchors.verticalCenter:parent.verticalCenter;text:entry.wifiPassword.length>0?entry.wifiPassword.replace(/./g,"•"):"输入密码";color:entry.wifiPassword.length>0?"#eaeef3":"#68737f";font.pixelSize:24;elide:Text.ElideRight;width:parent.width-28}
     }
     Text {x:24;y:242;width:parent.width-48;text:entry.wifiConnectError!==""?entry.wifiConnectError:"密码 8–63 位；支持大小写、数字和符号。";color:entry.wifiConnectError!==""?"#f0a0a0":"#a3acb8";font.pixelSize:17;wrapMode:Text.Wrap}
     Rectangle {x:0;y:300;width:parent.width;height:500;color:"#171b20"
      Column {x:5;y:16;spacing:8
       Repeater {model:entry.wifiRows
        Row {x:(470-modelData.length*47)/2;height:58;spacing:3
         Repeater {model:modelData.split("")
          Rectangle {width:44;height:58;radius:6;color:keyHit.pressed?"#34424f":"#222b34"
           Text {anchors.centerIn:parent;text:entry.wifiCaps&&entry.wifiLayout===0?modelData.toUpperCase():modelData;color:"#eaeef3";font.pixelSize:25}
           MouseArea {id:keyHit;anchors.fill:parent;onClicked:entry.wifiAppend(entry.wifiCaps&&entry.wifiLayout===0?modelData.toUpperCase():modelData)}
          }
         }
        }
       }
      }
      Row {x:5;y:224;height:58;spacing:5
       Rectangle {width:80;height:58;radius:8;color:ctlHit.pressed?"#34424f":"#222b34"
        Text {anchors.centerIn:parent;text:entry.wifiLayout===0?"123":(entry.wifiLayout===1?"符号":"abc");color:"#eaeef3";font.pixelSize:20}
        MouseArea {id:ctlHit;anchors.fill:parent;onClicked:entry.wifiCycles()}
       }
       Rectangle {width:80;height:58;radius:8;color:shiftHit.pressed?"#34424f":"#222b34"
        Text {anchors.centerIn:parent;text:entry.wifiCaps?"小写":"大写";color:"#eaeef3";font.pixelSize:20}
        MouseArea {id:shiftHit;anchors.fill:parent;onClicked:entry.wifiCaps=!entry.wifiCaps}
       }
       Rectangle {width:128;height:58;radius:8;color:spaceHit.pressed?"#34424f":"#222b34"
        Text {anchors.centerIn:parent;text:"空格";color:"#eaeef3";font.pixelSize:20}
        MouseArea {id:spaceHit;anchors.fill:parent;onClicked:entry.wifiAppend(" ")}
       }
       Rectangle {width:80;height:58;radius:8;color:backHit.pressed?"#34424f":"#222b34"
        Text {anchors.centerIn:parent;text:"退格";color:"#eaeef3";font.pixelSize:20}
        MouseArea {id:backHit;anchors.fill:parent;onClicked:entry.wifiBackspace()}
       }
       Rectangle {width:80;height:58;radius:8;color:connectHit.pressed?"#6bc9b2":"#8ce5cc";opacity:entry.wifiConnectBusy?0.45:1
        Text {anchors.centerIn:parent;text:"连接";color:"#10251d";font.pixelSize:21;font.bold:true}
        MouseArea {id:connectHit;anchors.fill:parent;enabled:!entry.wifiConnectBusy;onClicked:entry.wifiSubmit()}
       }
      }
     }
    }
   }
  }
 }
}

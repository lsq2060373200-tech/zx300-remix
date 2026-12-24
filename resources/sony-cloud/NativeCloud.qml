// SPDX-License-Identifier: MIT
import QtQuick 2.3
Rectangle {
 id: app; objectName: "ZX300NativeCloud"; width: 480; height: 800; z: 150; color: mediaPage?playerBase:app.baseInk; visible: false
 // A late Qt 5.3 paint can outlive the Loader or a list delegate.
 // getContext() itself uses the window, so guard it before making the call.
 function canvasAttached(canvas){
  if(!canvas||!canvas.available||!canvas.visible||!app.visible||!app.parent)return false;
  for(var item=canvas;item;item=item.parent)if(item===app)return true;
  return false;
 }
 function paintContext(canvas){return canvasAttached(canvas)?canvas.getContext("2d"):null;}
 property string api: ""
 property bool shellReady:false
 property bool closing:false
 property bool sonyAudioReserved:false
 property string r257Badge: ""
 property color r257BadgeInk: "#b8f8de"
 property bool r257Busy: false
 property int r257Kbps: 0
 property bool r257Enabled: false
 property bool r257Direct: false
 property bool r257Dn: false
 property bool r257Eq: false
 property bool r257Dc: false
 property bool r257Vinyl: false
 property int r257DcFilter: 2
 property int r257VinylType: 2
 property int r257DseeMode: 1
 property var r257EqBands: [0,0,0,0,0,0,0,0,0,0]
 property bool r257Reachable: false
 readonly property string bitrateBadge: {
  var q=sessionData.sourceQuality||{};
  var br=q.br||sessionData.sourceKbps||r257Kbps||0;
  return br?Math.round(br/1000)+"k":"";
 }
 property var sessionData: ({player:{volume:31},queue:[]})
 property int lyricFontSize: 42
 readonly property int lyricTranslationFontSize: Math.max(22, Math.round(lyricFontSize * 0.78))
 onSessionDataChanged: {if(sessionData&&typeof sessionData.lyricSize==="number"){var n=Math.max(28,Math.min(60,Math.round(sessionData.lyricSize)));if(n!==lyricFontSize)lyricFontSize=n;}}
 property string page: "home"
 property string pageTitle: "网易云音乐"
 property int navEpoch: 0
 property string pageLoadKind: ""
 property bool pageLoadAbandoned: false
 
 property int tab: 0
 property var history: []
 property var rows: []
 property var folderRows: []
 property string folderBrowse: "."
 property string folderTarget: "download"
 property bool folderLoading: false
 property bool localLoading: false
 property var lyrics: []
 readonly property string lyricTranslationPrefix: "〔译〕"
 property int activeLine: -1
 property bool lyricReady: false
 property bool lyricEntering: false
 property bool lyricFollowing: true
 property real lyricReveal:1
 property bool lyricTransitionPending:false
 property bool lyricAnimating:lyricTransitionPending||lyricPageMotion.running
 property int lyricPreparedLine:-2
 property var lyricRows:[]
 property bool lyricRefreshPending:false
 ParallelAnimation {id:lyricPageMotion
  // Animator types run in the scene graph, avoiding per-frame QML bindings.
  NumberAnimation {target:app;property:"lyricReveal";from:0;to:1;duration:300;easing.type:Easing.OutCubic}
  OpacityAnimator {target:lyricList;from:0;to:1;duration:300;easing.type:Easing.OutCubic}
  YAnimator {target:lyricList;from:480;to:448;duration:300;easing.type:Easing.OutCubic}
  OpacityAnimator {target:playerControls;from:1;to:0;duration:180;easing.type:Easing.OutCubic}
  YAnimator {target:playerMetadata;from:0;to:-64;duration:300;easing.type:Easing.OutCubic}
  YAnimator {target:coverPosition;from:0;to:-24;duration:300;easing.type:Easing.OutCubic}
  OpacityAnimator {target:emptyLyrics;from:0;to:1;duration:300;easing.type:Easing.OutCubic}
  onStopped:if(page==="lyrics"&&!lyricTransitionPending){if(lyricRefreshPending){lyricRefreshPending=false;lyricRows=lyrics;enterLyrics(false);}else updateActiveLyric();}
 }
 Component.onCompleted: {lyricReady=true;if(page==="lyrics")enterLyrics();}
 onPageChanged: {retirePageLoadForNavigation();cancelCatalog();if(page!=="connection")forgetTarget=null;if(page!=="headphones"){audioScanPending=false;scanState="idle";}if(page!=="player"){capsuleMotion.stop();playerReveal=1;}if(page==="player"||page==="lyrics")ensureArt(true);if(!lyricReady)return;if(page==="lyrics")enterLyrics(true);else{lyricEntry.stop();lyricReturn.stop();lyricPageMotion.stop();lyricTransitionPending=false;lyricReveal=1;lyricEntering=false;resetLyricVisuals();if(lyricRefreshPending){lyricRefreshPending=false;lyricRows=lyrics;}updateActiveLyric();}}
 onListingChanged: retirePageLoadForNavigation()
 onLyricsChanged: {lyricPreparedLine=-2;if(lyricAnimating){lyricRefreshPending=true;return;}lyricRefreshPending=false;lyricRows=lyrics;if(lyricReady){updateActiveLyric();if(page==="lyrics")enterLyrics();}}
 function resetLyricVisuals(){playerMetadata.y=0;coverPosition.y=0;playerControls.opacity=1;lyricList.y=480;lyricList.opacity=0;emptyLyrics.opacity=0;}
 function updateActiveLyric(){
  if(lyricAnimating&&!lyricEntering)return;
  var lines=lyrics,elapsed=player.elapsed||0,at=activeLine;
  // Most polls are inside the same lyric. After a seek or lyric replacement,
  // find the last timestamp <= elapsed, including duplicate timestamps.
  if(at<0||at>=lines.length||lines[at].at>elapsed||
     (at+1<lines.length&&lines[at+1].at<=elapsed)){
   var lo=0,hi=lines.length;
   while(lo<hi){
    var mid=Math.floor((lo+hi)/2);
    if(lines[mid].at<=elapsed)lo=mid+1;else hi=mid;
   }
   at=lo-1;
  }
  activeLine=at;
  if(page==="lyrics"&&lyricFollowing&&!lyricEntering)lyricList.currentIndex=at;
  else if(page==="player"&&visible&&!compactLyrics&&lyricPreparedLine!==at)lyricWarmup.restart();
 }
 function enterLyrics(animate){
  if(animate){lyricTransitionPending=true;lyricPageMotion.stop();resetLyricVisuals();lyricReveal=0;}
  lyricReturn.stop();lyricFollowing=true;lyricEntering=true;updateActiveLyric();
  lyricList.cancelFlick();lyricEntry.restart();
 }
 function alignLyrics(){
  lyricList.forceLayout();lyricList.currentIndex=activeLine;
  if(lyrics.length)lyricList.positionViewAtIndex(Math.max(0,activeLine),ListView.Center);
  lyricPreparedLine=activeLine;
 }
 function openLyrics(){if(page!=="lyrics")go("lyrics","歌词");}
 // Align once before revealing the text. The transition only changes scene
 // opacity/transforms; it never re-rasterizes the cover or resizes lyric text.
 Timer {id:lyricEntry;interval:0;onTriggered:{if(page==="lyrics"){alignLyrics();lyricEntering=false;if(lyricTransitionPending){lyricPageMotion.start();lyricTransitionPending=false;}else{lyricList.y=448;lyricList.opacity=1;}}}}
 Timer {id:lyricWarmup;interval:180;onTriggered:if(app.visible&&page==="player"&&!compactLyrics&&!capsuleAnimating)alignLyrics()}
 Timer {id:lyricReturn;interval:3200;onTriggered:{if(page==="lyrics"&&!lyricList.moving){lyricList.currentIndex=-1;lyricFollowing=true;alignLyrics();}}}
 Timer {id:localScanPoll;interval:650;repeat:false;onTriggered:if(app.visible&&page==="list"&&listing==="local"&&app.localLoading)app.fetchLocal(true)}
 property int seen: -1
 property int lyricSeen: -1
 property int offset: 0
 property int total: 0
 property string listing: ""
 readonly property int listPageSize:page==="list"&&(listing==="daily"||listing==="playlists"||listing==="albums"||listing==="playlist")?10:20
 property string playlistId: ""
 property string account: ""
 property bool accountSaved:sessionData.savedAccount===true&&!sessionData.accountExpired&&loginState!==8821
 property string accountLabel:account||(accountSaved?"登录信息已保存":loginState===8821?"请继续完成安全验证":sessionData.accountExpired?"登录已失效，请重新登录":"登录网易云音乐")
 property string accountHint:account?"账号已保存在播放器":accountSaved?(networkConnected&&!clockNeedsSync?"等待账号验证":"联网后自动验证"):"同步收藏和歌单"
 property bool firstStatus:false
 property bool restorePending:false
 property int restoreAttempts:0
 property double restoreAfter:0
 property int accountRetries:0
 property double accountRetryAfter:0
 property string notice: ""
 property string backendNotice: ""
 property bool polling: false
 property bool opening: false
 property bool pending: false
 property var actionQueue: []
 property var inflight: []
 // Old Qt can omit DONE on abort; release request state before aborting.
 Timer {interval:500;running:inflight.length>0;repeat:true;onTriggered:expireRequests(Date.now())}
 function expireRequests(now){var rs=inflight.slice();for(var i=0;i<rs.length;i++)if(now>=rs[i].until&&rs[i].fail)rs[i].fail();}
 property bool cacheFetchPending:false
 property bool outputMenu:false
 function outputName(mode){return mode==="balanced"?"4.4 mm 平衡耳机":mode==="sony-bluetooth"?"Sony 蓝牙耳机":mode==="pan-bluetooth"?"热点 + 蓝牙耳机":"3.5 mm 有线耳机";}
 property string requestedOutput:""
 property string outputToast:""
 property var outputOptions:[{mode:"wired",name:"3.5 mm 有线",hint:"连接耳机即可播放"},{mode:"balanced",name:"4.4 mm 平衡",hint:"独立音量 · 支持在线播放"},{mode:"bluetooth",name:"Sony 蓝牙耳机",hint:"原厂配对 · 仅下载与缓存"}].concat(sessionData.panAudioAvailable?[{mode:"pan-bluetooth",name:"热点 + 蓝牙耳机",hint:"实验 · 支持在线播放"}]:[])
 function outputMode(mode){return mode==="bluetooth"?"sony-bluetooth":mode;}
 property string requestedQuality: ""
 function showToast(text){outputToast=text;outputToastTimer.restart();}
 property var qualityOptions: [
  {id:"default",name:"默认音质",detail:"保持原设置 · 128 kbps MP3"},
  {id:"standard",name:"标准音质",detail:"128 kbps"},
  {id:"exhigh",name:"极高音质",detail:"320 kbps"},
  {id:"lossless",name:"无损音质",detail:"FLAC"},
  {id:"hires",name:"Hi-Res 音质",detail:"最高规格以歌曲返回为准 · 24 bit / 96 kHz"},
  {id:"jyeffect",name:"高清环绕声",detail:"jyeffect"},
  {id:"sky",name:"沉浸环绕声",detail:"sky"},
  {id:"jymaster",name:"超清母带",detail:"jymaster"},
  {id:"vivid",name:"臻音全景声",detail:"vivid"}
 ]
 function qualityName(id){for(var i=0;i<qualityOptions.length;i++)if(qualityOptions[i].id===id)return qualityOptions[i].name;return id==="unknown"?"未提供音质等级":"默认音质";}
 function chooseQuality(id){
  if(requestedQuality)return;
  var valid=false;for(var i=0;i<qualityOptions.length;i++)if(qualityOptions[i].id===id)valid=true;if(!valid)return;
  if((sessionData.quality||"default")===id){showToast("已选择"+qualityName(id));return;}
  requestedQuality=id;action("quality",id);
 }
 function sourceQualityText(){
  var q=sessionData.sourceQuality;if(!q)return "开始播放后显示实际音源";
  var text="当前音源 · "+qualityName(q.level);
  if(q.format)text+=" · "+q.format.toUpperCase();if(q.br)text+=" · "+Math.round(q.br/1000)+" kbps";
  var rate=sessionData.sourceRate||q.sr,bits=sessionData.sourceBits||q.bitDepth;
  if(rate)text+=" · "+(rate/1000)+" kHz";if(bits)text+=" / "+bits+" bit";
  if(q.requested!=="default"&&q.level&&q.level!=="unknown"&&q.requested!==q.level)text+="\n服务返回的音质与所选不同";
  return text;
 }
 function pollR257(){
   if(r257Busy||!visible)return;
   r257Busy=true;r257Timeout.restart();
   var xhr=new XMLHttpRequest();
   xhr.open("GET","http://127.0.0.1:18756/r256-status");
   xhr.onreadystatechange=function(){
    if(xhr.readyState!==4)return;
    r257Busy=false;r257Timeout.stop();
    if(xhr.status!==200){r257Badge="";r257Reachable=false;return;}
    r257Reachable=true;
    try{
     var d=JSON.parse(xhr.responseText);
     r257Enabled=!!(d&&d.enabled);r257Direct=!!(d&&d.sourceDirect);r257Dn=!!(d&&d.dn);r257Eq=!!(d&&d.eq);r257Dc=!!(d&&d.dc);r257Vinyl=!!(d&&d.vinyl);
     r257DseeMode=(d&&typeof d.dseeMode==="number")?d.dseeMode:0;
     r257DcFilter=(d&&typeof d.dcFilter==="number")?d.dcFilter:2;
     r257VinylType=(d&&typeof d.vinylType==="number")?d.vinylType:2;
     if(d&&d.eqBands&&d.eqBands.length===10)r257EqBands=d.eqBands;
     r257Badge=r257Enabled?("DSEE HX "+dseeTypeName(r257DseeMode)):"";
     r257BadgeInk="#b8f8de";
    }catch(e){r257Badge="";}
   };
   xhr.send();
  }
 function setDsee(on){
   var xhr=new XMLHttpRequest();
   xhr.open("GET","http://127.0.0.1:18756/r256-dsee?on="+(on?1:0));
   xhr.onreadystatechange=function(){
    if(xhr.readyState!==4)return;
    if(xhr.status===200){r257Enabled=on;r257Direct=false;showToast(on?"DSEE HX 已开启（主系统）":"DSEE HX 已关闭（主系统）");}
    else showToast("主系统音效不可用");
   };
   xhr.send();
  }
 function setDirect(on){
   var xhr=new XMLHttpRequest();
   xhr.open("GET","http://127.0.0.1:18756/r256-direct?on="+(on?1:0));
   xhr.onreadystatechange=function(){
    if(xhr.readyState!==4)return;
    if(xhr.status===200){r257Direct=on;showToast(on?"直接源已开启":"直接源已关闭");}
    else showToast("直接源不可用");
   };
   xhr.send();
  }
 function setFx(dn,eq,dc,vinyl){
   if(dc===undefined)dc=r257Dc;if(vinyl===undefined)vinyl=r257Vinyl;
   var xhr=new XMLHttpRequest();
   xhr.open("GET","http://127.0.0.1:18756/r256-fx?dn="+(dn?1:0)+"&eq="+(eq?1:0)+
    "&dc="+(dc?1:0)+"&vinyl="+(vinyl?1:0));
   xhr.onreadystatechange=function(){
    if(xhr.readyState!==4)return;
    if(xhr.status===200){r257Direct=false;r257Dn=dn;r257Eq=eq;r257Dc=dc;r257Vinyl=vinyl;showToast("网易云音效已应用");}
    else showToast("主系统音效不可用");
   };
   xhr.send();
  }
 function dcTypeName(v){return ({0:"A Low",1:"A Standard",2:"A High",3:"B Low",4:"B Standard",5:"B High"})[v]||"?";}
 function vinylTypeName(v){return ({0:"标准",1:"转盘共振",2:"唱臂共振",3:"音纹杂音"})[v]||"?";}
 function dseeTypeName(v){return ({0:"标准",1:"女声",2:"男声",3:"打击乐",4:"弦乐"})[v]||"?";}
 function setType(kind,value){
   var xhr=new XMLHttpRequest();
   xhr.open("GET","http://127.0.0.1:18756/r256-type?kind="+kind+"&value="+value);
   xhr.onreadystatechange=function(){
    if(xhr.readyState!==4)return;
    if(xhr.status===200){
     try{var d=JSON.parse(xhr.responseText);r257DcFilter=(d&&typeof d.dcFilter==="number")?d.dcFilter:2;r257VinylType=(d&&typeof d.vinylType==="number")?d.vinylType:2;r257DseeMode=(d&&typeof d.dseeMode==="number")?d.dseeMode:0;}catch(e){}
     showToast("主系统音效类型已切换");
    } else showToast("主系统音效不可用");
   };
   xhr.send();
  }
 function cycleDcType(){setType("dc",r257DcFilter>=5?0:r257DcFilter+1);}
 function cycleVinylType(){setType("vinyl",r257VinylType>=3?0:r257VinylType+1);}
 function cycleDseeType(){setType("dsee",r257DseeMode>=4?0:r257DseeMode+1);}
 function eqFreqName(i){return ["31","62","125","250","500","1k","2k","4k","8k","16k"][i]||"";}
 function eqBandValue(i){return (r257EqBands&&r257EqBands[i])||0;}
 function setEqBand(i,v){
  v=Math.max(-10,Math.min(10,v));
  var xhr=new XMLHttpRequest();
  xhr.open("GET","http://127.0.0.1:18756/r256-eq?band="+i+"&value="+v);
  xhr.onreadystatechange=function(){
   if(xhr.readyState!==4)return;
   if(xhr.status===200){
    try{var d=JSON.parse(xhr.responseText);if(d&&d.eqBands&&d.eqBands.length===10)r257EqBands=d.eqBands;}catch(e){}
    showToast("均衡器增益已应用");
   } else showToast("主系统音效不可用");
  };
  xhr.send();
 }
 // Badge follows returned source quality, never the saved request preference.
 readonly property var badgePalette:({
   standard:{label:"标准音质",ink:"#c9ccd1",tier:0},
   exhigh:{label:"极高音质",ink:"#a9c9ef",tier:1},
   lossless:{label:"无损音质",ink:"#a8d9c5",tier:2},
   hires:{label:"Hi-Res",ink:"#f0d49d",tier:3},
   jyeffect:{label:"高清环绕声",ink:"#edbca5",tier:4},
   sky:{label:"沉浸环绕声",ink:"#c9b8ed",tier:5},
   jymaster:{label:"超清母带",ink:"#efb96f",tier:6},
   vivid:{label:"臻音全景声",ink:"#efc0d5",tier:7}
  })
 function sourceBadgeStyle(quality){
  var q=quality===undefined?(sessionData.sourceQuality||{}):(quality||{}),level=q.level;
  if(badgePalette[level])return badgePalette[level];
  return {label:q.format?q.format.toUpperCase()+" 音源":"音源待确认",ink:"#bdbdc7",tier:0};
 }
 property var sourceBadge:sourceBadgeStyle()
 // Shared text-only badge with a tonal rim in the source quality's color.
 Component {id:qualityBadge
  Item {id:badgeShell;property var design:parent.badgeStyle;property int badgeWidth:parent&&parent.badgeWidth?parent.badgeWidth:88;property int badgeFontSize:parent&&parent.badgeFontSize?parent.badgeFontSize:14;property string accessiblePrefix:parent&&parent.accessiblePrefix?parent.accessiblePrefix:"实际音源：";width:badgeWidth;height:24
   property color ink:design.ink
   property bool premium:design.tier>=3
   property bool master:design.tier>=6
   onDesignChanged:badgeSurface.requestPaint()
   // Paint only the rim and translucent fill; no opaque rectangle underneath.
   Canvas {id:badgeSurface;anchors.fill:parent;onVisibleChanged:if(visible)requestPaint()
    onPaint:{
     var c=app.paintContext(badgeSurface),w=width,h=height;if(!c)return;
     c.clearRect(0,0,w,h);c.beginPath();c.moveTo(5,0.5);c.lineTo(w-5,0.5);
     c.quadraticCurveTo(w-0.5,0.5,w-0.5,5);c.lineTo(w-0.5,h-5);
     c.quadraticCurveTo(w-0.5,h-0.5,w-5,h-0.5);c.lineTo(5,h-0.5);
     c.quadraticCurveTo(0.5,h-0.5,0.5,h-5);c.lineTo(0.5,5);c.quadraticCurveTo(0.5,0.5,5,0.5);c.closePath();
     c.fillStyle=Qt.rgba(41/255,42/255,47/255,0.76);c.fill();
     var g=c.createLinearGradient(0,0,0,h);
     g.addColorStop(0,Qt.lighter(badgeShell.ink,badgeShell.master?1.24:badgeShell.premium?1.12:1.0));
     g.addColorStop(0.24,badgeShell.ink);
     g.addColorStop(0.62,Qt.darker(badgeShell.ink,badgeShell.master?2.5:badgeShell.premium?2.0:1.6));
     g.addColorStop(1,Qt.darker(badgeShell.ink,badgeShell.master?1.08:badgeShell.premium?1.22:1.4));
     c.strokeStyle=g;c.lineWidth=1;c.stroke();
    }
   }
   Accessible.role:Accessible.StaticText;Accessible.name:accessiblePrefix+design.label
   // Static, low-opacity halo keeps Qt 5 compatibility without a blur shader.
   Repeater {model:[[-1.5,0],[1.5,0],[0,-1.5],[0,1.5],[-1,-1],[1,-1],[-1,1],[1,1]]
    Text {x:6+modelData[0];y:modelData[1];width:badgeShell.width-12;height:24;verticalAlignment:Text.AlignVCenter;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:badgeShell.badgeFontSize;font.bold:true;color:badgeShell.ink;opacity:badgeShell.master?0.085:badgeShell.premium?0.07:0.05;text:badgeShell.design.label}
   }
   Text {objectName:parent.parent.objectName+"Text";x:6;y:0;width:badgeShell.width-12;height:24;verticalAlignment:Text.AlignVCenter;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:badgeShell.badgeFontSize;font.bold:true;color:design.ink;text:design.label}
  }
 }
 function headphoneStatus(){
  var s=sessionData.panAudioStatus;
  return s==="streaming"?"正在播放":s==="ready"?"已连接":s==="pairing"?"正在配对…":s==="connecting"||s==="configuring"||s==="reconnecting"?"正在连接…":s==="waiting-network"?"等待手机热点":"尚未连接";
 }
 function outputFeedback(mode){outputToast="已选择 "+outputName(mode);outputToastTimer.restart();}
 Timer {id:outputToastTimer;interval:2600;onTriggered:outputToast=""}
 function chooseOutput(mode){
  if(pending||(sessionData.busy&&!sessionData.audioReconnecting))return;
  outputMenu=false;outputToast="";requestedOutput="";
  if(sessionData.audioOutput===outputMode(mode)){outputFeedback(outputMode(mode));return;}
  requestedOutput=outputMode(mode);action("audio-output",mode);
 }
 // A saved peer name is not evidence of a live PAN connection.
 property bool networkConnected:sessionData.network==="connected"
 readonly property bool wifiConnecting:sessionData.network==="preparing"||sessionData.network==="connecting"||sessionData.network==="reconnecting"||sessionData.network==="dhcp"
 property bool clockNeedsSync:sessionData.clockNeedsSync===true
 readonly property string clockHint:"请在 Sony 设置中校准日期和时间，再打开网易云音乐。无需重新连接网络。"
 // POST acceptance precedes the first busy poll. Reserve the phone controls
 // until the daemon publishes the corresponding completion revision.
 property string phoneJob:""
 property string phoneTarget:""
 property string phoneScanError:""
 property string wifiTarget:""
 property bool wifiPasswordMode:false
 property string wifiPasswordText:""
 property string scopedReceipt:""
 readonly property bool pickingPhone:page==="network"
 readonly property bool phonePanel:pickingPhone||page==="connection"
 readonly property bool joiningPhone:sessionData.network==="connecting"||sessionData.network==="reconnecting"||
                                     sessionData.network==="dhcp"||(sessionData.network==="preparing"&&phoneJob!=="scan")
 readonly property bool phoneControlsBusy:networkWorking||joiningPhone||networkConnected
 property bool networkWorking:sessionData.busy===true||pending||phoneJob!==""
 onPickingPhoneChanged:if(!pickingPhone){
  phoneScanError="";phoneTarget="";phoneJob="";networkReturnPending=false;
 }
 onPhonePanelChanged:if(!phonePanel){
  phoneJob="";
  if(scopedReceipt&&notice===scopedReceipt)notice="";
 }
 property string hotspotName:(sessionData.phone||networkConnected)?(sessionData.phoneName||""):""
 property string hotspotTitle:hotspotName||(networkConnected?"WiFi 名称未获取":sessionData.phone?"已保存的网络":"尚未连接 WiFi")
 property string hotspotState:networkConnected?(clockNeedsSync?"WiFi 已连接 · 请校准时间":"已连接"):phoneJob==="connect"||sessionData.network==="preparing"||sessionData.network==="connecting"||sessionData.network==="reconnecting"?"正在连接…":sessionData.network==="dhcp"?"正在获取网络…":sessionData.network==="scanning"?"正在搜索…":sessionData.network==="failed"?"连接失败，请检查密码或信号":"未连接"
 // A common scale for the 480 x 800 screen. A single album sample colours
 // the backdrop. The controls need no blur textures or extra animation layers.
 readonly property color baseInk:"#201e2a"
 readonly property color panelInk:"#33303f"
 readonly property color sheetInk:"#fa343140"
 readonly property color menuSurface:"#19ffffff"
 readonly property color menuPressed:"#33ffffff"
 readonly property color menuEdge:"#21ffffff"
 readonly property color dangerInk:"#ffb2ad"
 readonly property color dangerWash:"#27ff827c"
 readonly property color curtain:"#990c0a12"
 readonly property int groupRadius:18
 readonly property int rowType:23
 readonly property int detailType:17
 readonly property int sectionType:18
 readonly property int titleType:27
 property var forgetTarget:null
 readonly property bool phoneSaved:!!sessionData.phone
 readonly property bool forgetBlocked:networkWorking||batchRunning||
                                      !!player.waiting||(!!player.running&&!player.paused)||!!sessionData.outputSwitching
 function offerForget(){
  if(page!=="connection"||!phoneSaved||forgetTarget)return;
  if(forgetBlocked){showToast(batchRunning?"请先停止批量缓存":player.running&&!player.paused?"请先暂停播放":"请等当前任务结束后再试");return;}
  forgetTarget={peer:sessionData.phone,name:hotspotTitle};
 }
 function confirmForget(){
  var target=forgetTarget;
  forgetTarget=null;
  if(!target||page!=="connection")return;
  if(target.peer!==sessionData.phone){showToast("网络已更换，请重新确认");return;}
  if(forgetBlocked){showToast("当前有任务进行中，请稍后再试");return;}
  action("wifi-forget",target.peer,{confirm:true});
 }
 property var aboutProjects:[
  {name:"Netease_url",repo:"Suxiaoqinx/Netease_url",role:"音源与音质请求参考"},
  {name:"NeteaseCloudMusicAPI",repo:"HyPlayer/NeteaseCloudMusicAPI",role:"每日推荐歌曲接口参考"},
  {name:"mygo-music-netease",repo:"sogud/mygo-music-netease",role:"每日推荐列表与登录状态参考"},
  {name:"minimp3",repo:"lieff/minimp3",role:"MP3 解码"},
  {name:"dr_flac",repo:"mackron/dr_libs",role:"FLAC 解码"},
  {name:"ALSA",repo:"alsa-project/alsa-lib",role:"有线音频输出"},
  {name:"curl",repo:"curl/curl",role:"音频传输与分片下载"},
  {name:"Mbed TLS",repo:"Mbed-TLS/mbedtls",role:"加密与校验"},
  {name:"cJSON",repo:"DaveGamble/cJSON",role:"数据解析"},
  {name:"QR Code generator",repo:"nayuki/QR-Code-generator",role:"二维码生成"},
  {name:"Qt Quick",repo:"qt/qtdeclarative",role:"界面与交互"},
  {name:"Noto CJK",repo:"notofonts/noto-cjk",role:"中文字体"},
  {name:"Wampy",repo:"unknown321/wampy",role:"系统接入"},
  {name:"AstraPod",repo:"gfhdhytghd/AstraPod",role:"Remix 音乐播放器"},
  {name:"BTstack",repo:"bluekitchen/btstack",role:"蓝牙网络与耳机 · 限非商业使用"}
 ]
 property string projectBits:""
 property string projectRepo:""
 function showProject(name,repo){
  projectBits="";projectRepo=repo;go("project-code",name);
  request("GET","project-qr/"+repo,null,function(code,bits){
   if(page!=="project-code"||projectRepo!==repo)return;
   var n=Math.sqrt((bits||"").length);
   if(code===200&&n>=21&&n<=57&&n%4===1&&/^[01]+$/.test(bits)){
    projectBits=bits;projectQR.requestPaint();
   }else notice="二维码暂不可用，请查看下方地址";
  });
 }
 function openSetting(key){
  if(key==="connection")go("connection","WiFi");
  else if(key==="account"){if(account||accountSaved)go("account","账号管理");else login();}
  else if(key==="cache"){go("cache-settings","下载与缓存");offset=0;fetchCache();}
  else if(key==="output")go("audio-output","音频输出");
  else if(key==="quality")go("source-quality","音源与音质");
  else if(key==="effects")go("effects","音效");
  else if(key==="about")go("about","关于作者");
  else if(key==="sony")closeApp();
 }
 function networkAction(kind){
  if(kind==="forget"){offerForget();return;}
  if(networkWorking)return;
  if(kind==="scan"){
   if(networkConnected||joiningPhone){showToast("请先断开当前 WiFi，再扫描网络");return;}
   if(!pickingPhone)go("network","选择 WiFi");
   rows=[];listing="";total=0;offset=0;notice="";phoneScanError="";phoneTarget="";wifiTarget="";
   networkReturnPending=false;accountAfterConnect=false;action("wifi-scan");
  }else if(kind==="connect"){if(phoneSaved&&!phoneControlsBusy)action("wifi-connect",sessionData.phone);}
  else if(kind==="disconnect"&&(networkConnected||joiningPhone))action("wifi-disconnect");
 }
 function selectPhone(peer){
  if(!pickingPhone||phoneControlsBusy)return;
  notice="";phoneTarget=peer;action("select-phone",peer);
 }
 function selectWifi(ssid){
  if(!pickingPhone||phoneControlsBusy)return;
  notice="";phoneTarget=ssid;wifiTarget=ssid;
  if(phoneSaved&&sessionData.phone===ssid){action("wifi-connect",ssid);return;}
  wifiPasswordText="";wifiPasswordMode=true;chinese=false;caps=false;composing="";candidatePage=0;keyboard=true;editor.text="";
 }
 function submitWifiPassword(){
  if(!wifiTarget||networkWorking)return;
  var target=wifiTarget,pw=wifiPasswordText;
  wifiPasswordMode=false;wifiTarget="";wifiPasswordText="";keyboard=false;chinese=true;caps=false;composing="";candidatePage=0;editor.text=searchText.text;
  phoneTarget=target;
  action("wifi-connect",target,{password:pw});
 }
 function closeKeyboard(){
  keyboard=false;
  if(pageJumpMode)closePageJump();
  if(wifiPasswordMode){wifiPasswordMode=false;wifiTarget="";wifiPasswordText="";phoneTarget="";chinese=true;caps=false;composing="";candidatePage=0;editor.text=searchText.text;}
 }
 function closePageJump(){
  if(!pageJumpMode)return;
  pageJumpMode=false;pageJumpText="";numbers=false;chinese=true;caps=false;composing="";candidatePage=0;editor.text=searchText.text;
 }
 function openPageJump(n){
  if((page!=="list"&&page!=="search")||total<=listPageSize||pending||sessionData.busy||dailyRequest>=0)return;
  finishComposition();
  pageJumpText=String(Math.max(1,Math.min(Math.ceil(total/listPageSize),Math.round(Number(n)||1))));
  wifiPasswordMode=false;wifiPasswordText="";wifiTarget="";
  pageJumpMode=true;chinese=false;caps=false;composing="";candidatePage=0;numbers=true;keyboard=true;editor.text=pageJumpText;editor.cursorPosition=editor.text.length;
 }
 function submitPageInput(){
  var n=parseInt(pageJumpText,10);
  closePageJump();keyboard=false;
  if(isFinite(n))jumpToPage(n);
 }
 function jumpToPage(n){
  if((page!=="list"&&page!=="search")||total<=listPageSize||pending||sessionData.busy||dailyRequest>=0)return;
  var pages=Math.max(1,Math.ceil(total/listPageSize));
  n=Math.max(1,Math.min(pages,Math.round(Number(n)||1)));
  if(n===Math.max(1,Math.floor(offset/listPageSize)+1))return;
  closePageJump();keyboard=false;
  if(dailyList)openDaily((n-1)*listPageSize);
  else{offset=(n-1)*listPageSize;fetchRows();}
 }
 function finishPhoneSelection(s){
  var target=phoneTarget;phoneTarget="";
  if(!pickingPhone||!target)return;
  if(target!==String(s.phone||"").toUpperCase()){
   notice="网络已更换，请重新选择";return;
  }
  if(!networkConnected&&!joiningPhone)action("connect");
  else if(networkConnected)back();
  else networkReturnPending=true;
 }
 property bool clearCacheConfirm:false
 property double cachedBytes:0
 property int cachedCount:0
 property bool modal: false
 property bool keyboard: false
 property bool caps: false
 property bool chinese: true
 property string composing: ""
 property int candidatePage: 0
 property var pinyin: ({})
 property var pinyinPhrases: ({})
 property var pinyinPrefixes: ({})
 onPinyinChanged: {var prefixes={};for(var key in pinyin)for(var n=1;n<key.length;n++)prefixes[key.slice(0,n)]=true;pinyinPrefixes=prefixes;}
 property var composingParts: splitPinyin(composing)
 property var candidates: makeCandidates(composing,composingParts)
 property string composingLabel: composingParts.length?composingParts.map(function(p){return p.key;}).join(" · "):composing
 onComposingChanged: candidatePage=0
 property bool numbers: false
 property bool pageJumpMode: false
 property string pageJumpText: ""
 property bool loginPolling: false
 property bool accountAfterConnect: false
 property bool networkReturnPending: false
 property alias searchQuery: searchText.text
 property string activeSearchQuery: ""
 property bool searchAlbum: false
 property int loginState: 0
 property real playerReveal:1
 property real capsuleOriginY:668
 property bool capsuleAnimating:capsuleMotion.running
 function openFromCapsule(){if(capsuleAnimating||page==="player")return;capsuleOriginY=miniPlayer.y+10;playerReveal=0;go("player","正在播放");capsuleMotion.restart();}
 NumberAnimation {id:capsuleMotion;target:app;property:"playerReveal";from:0;to:1;duration:320;easing.type:Easing.OutCubic}
 property int motion: 0
 readonly property color primary:"#f8f7fc"
 readonly property color secondary:"#cbc8d8"
 readonly property color line:"#21ffffff"
 readonly property color accent:"#9ce5d3"
 readonly property color muted:"#b2adbf"
 function deviceFont(){var families=Qt.fontFamilies();for(var i=0;i<families.length;i++)if(families[i]==="DFHeiW5-A-SONY")return families[i];return "sans-serif";}
 FontLoader {id:completeFont;source:deviceFont()==="DFHeiW5-A-SONY"?"file:///system/vendor/sony/fonts-zx300/NotoSansCJKsc-Regular.otf":""}
 property string uiFont:completeFont.status===FontLoader.Ready?completeFont.name:deviceFont()
 property var song: sessionData.player && sessionData.player.song ? sessionData.player.song : ({id:"",name:"尚未播放",artist:"选择一首歌曲",duration:0})
 property var player: sessionData.player || ({volume:31})
 property bool coverMode: false
 property int volumeSeen: -1
 property bool volumeVisible: false
 property int popupVolume: 31
 property int batteryLevel: -1
 function readBattery(){
  var x=new XMLHttpRequest();
  x.onreadystatechange=function(){
   if(x.readyState!==XMLHttpRequest.DONE)return;
   var v=parseInt(String(x.responseText||"").replace(/[^0-9]/g,""),10);
   if(isFinite(v)&&v>=0&&v<=100)app.batteryLevel=v;
  };
  try{x.open("GET","file:///sys/class/power_supply/battery/capacity");x.send();}catch(e){}
 }
 Timer {interval:10000;running:true;triggeredOnStart:true;onTriggered:readBattery()}
 function playModeSymbol(){
  var m=String(app.sessionData.playMode||"sequence");
  return m==="shuffle"?"shuffle":m==="loop"?"repeat":"sequence";
 }
 function cyclePlayMode(){
  var m=String(app.sessionData.playMode||"sequence");
  var next=m==="sequence"?"loop":m==="loop"?"shuffle":"sequence";
  action("play-mode",next);
  showToast(next==="shuffle"?"随机播放":next==="loop"?"循环播放":"顺序播放");
 }
 property string artRequested: ""
 property double artRequestedAt:0
 property var imageRetries:({})
 property var imageRetryQueue:[]
 function queueArtRetry(id){id=String(id||"");if(!/^(?:[as])?\d{1,18}$/.test(id)||(imageRetries[id]||0)>=2||imageRetryQueue.indexOf(id)>=0||imageRetryQueue.length>=20)return;imageRetryQueue=imageRetryQueue.concat([id]);}
 function cancelArtRetry(id){
  var index=imageRetryQueue.indexOf(String(id));if(index<0)return;
  var queue=imageRetryQueue.slice();queue.splice(index,1);imageRetryQueue=queue;
 }
 function retryArtwork(){
  if(!imageRetryQueue.length)return;
  var pendingImages=imageRetryQueue.slice(),retries={},keys=Object.keys(imageRetries);
  imageRetryQueue=[];
  // Broken covers must not create a permanent entry for every scrolled row.
  for(var k=Math.max(0,keys.length-128+pendingImages.length);k<keys.length;k++)
   retries[keys[k]]=imageRetries[keys[k]];
  for(var i=0;i<pendingImages.length;i++)retries[pendingImages[i]]=(imageRetries[pendingImages[i]]||0)+1;
  imageRetries=retries;
 }
 Timer {interval:700;running:app.visible&&imageRetryQueue.length>0;repeat:true;onTriggered:retryArtwork()}
 function artDecodeError(){queueArtRetry(song.id);}
 function chromaticTint(pixels){var buckets={},best=null;for(var py=1;py<16;py+=2)for(var px=1;px<16;px+=2){var at=(py*16+px)*4,r=pixels[at],g=pixels[at+1],b=pixels[at+2],high=Math.max(r,g,b),low=Math.min(r,g,b);if(high-low<35||high<55)continue;var key=Math.floor(r/48)*36+Math.floor(g/48)*6+Math.floor(b/48),bucket=buckets[key]||{n:0,r:0,g:0,b:0};bucket.n++;bucket.r+=r;bucket.g+=g;bucket.b+=b;buckets[key]=bucket;if(!best||bucket.n>best.n)best=bucket;}return best?Qt.rgba(best.r/best.n/255*0.8,best.g/best.n/255*0.8,best.b/best.n/255*0.8,1):null;}
 function showVolume(v){popupVolume=v;volumeVisible=true;volumeHide.restart();}
 function openVolumeDock(){popupVolume=player.volume;volumeVisible=true;volumeHide.stop();}
 function closeVolumePanel(){volumeHide.stop();volumeVisible=false;}
 Timer {id:volumeHide;interval:4000;onTriggered:app.volumeVisible=false}
 function ensureArt(reenter){
  var id=String(song.id||""),t=Date.now();
  if(!api||!id||!networkConnected||sessionData.artState==="ready")return;
  // The service owns this attempt. A failure should not start a second
  // download on the next status poll. Reopening the page can still retry.
  if(sessionData.artState==="loading"){
   if(artRequested!==id){artRequested=id;artRequestedAt=t;}
   return;
  }
  if(artRequested===id&&!(reenter&&sessionData.artState==="failed"&&t-artRequestedAt>=10000))return;
  artRequested=id;artRequestedAt=t;
  request("POST","action",{command:"art",arg:id},function(){});
 }
 property var thumbnailVersions:({})
 property var thumbnailOrder:[]
 onThumbnailVersionsChanged:thumbnailOrder=Object.keys(thumbnailVersions)
 function thumbnailVersion(id){
  // Entries are updated in place. Publish one revision instead of copying
  // every prior image key and value on each completed thumbnail.
  var revision=thumbnailSeen;
  return thumbnailVersions[id]||0;
 }
 property var thumbnailTried:({})
 property var thumbnailTrialOrder:[]
 property int thumbnailSeen:-1
 property bool thumbnailPending:false
 onRowsChanged:{
  thumbnailTried=({});thumbnailTrialOrder=[];
  settledFlowIndex=Math.max(0,Math.min(flowIndex,rows.length-1));
 }
 function cachedArt(track){
  if(!track||!track.id)return "";
  var id=String(track.id),key=coverKey(track);
  if(track.artLocal===false&&!thumbnailVersion(key)&&
     !(id===String(song.id)&&sessionData.artState==="ready"))return "";
  return art(key);
 }
 function cacheTrack(id){
  var bank=catalogWindow;
  if(!bank)return null;
  for(var b=0;b<bank.pages.length;b++){
   var block=bank.pages[b];
   if(block)for(var j=0;j<block.items.length;j++)if(block.items[j].id===id)return block.items[j];
  }
  return null;
 }
 function fetchThumbnail(track,t){
  if(!track)return false;
  var id=coverKey(track);
  if(id===String(song.id)||thumbnailVersions[id]||!/^(?:[asp])?\d{1,18}$/.test(id)||
     (track.artLocal===true&&!(imageRetries[id]>=2))||t<(thumbnailTried[id]||0))return false;
  if(!thumbnailTried[id]){
   if(thumbnailTrialOrder.length>=128)delete thumbnailTried[thumbnailTrialOrder.shift()];
   thumbnailTrialOrder.push(id);
  }
  thumbnailTried[id]=t+60000;thumbnailPending=true;
  request("POST","action",{command:"thumbnail",arg:id},function(code){
   thumbnailPending=false;
   if(code!==202&&thumbnailTried[id])thumbnailTried[id]=Date.now()+5000;
  });
  return true;
 }
 function fetchVisibleArtwork(){
  if(results.listBank&&(!results.coversAllowed||results.healthStalled))return;
  if(!api||!visible||pending||catalogJob||batchRunning||thumbnailPending||!networkConnected||player.waiting||
     (song.id&&sessionData.artState==="loading"))return;
  var t=Date.now(),start=0,end=0;
  if(waveActive){
   var wave=waveView.item;
   if(!wave||wave.moving)return;
   // Delegates already hold the current rows. Don't rescan the library for
   // each visible ID or retain those rows past this synchronous poll.
   var sleeves=wave.visibleArtRows();
   if(!sleeves.length)return;
   for(var j=0;j<sleeves.length;j++)if(fetchThumbnail(sleeves[j],t))return;
   return;
  }else if(results.listBank){
   // Use only the settled slots. An artwork timer must never touch page
   // recency, issue catalog reads or walk the library behind the viewport.
   if(results.moving||catalogReading||catalogScroll.running)return;
   var first=results.firstVisible;
   for(var i=first;i<first+cachedSlots.count;i++){
    var slot=cachedSlots.itemAt(i%7);
    if(!slot||!slot.visible||slot.rowIndex!==i||!slot.item||!slot.item.inViewport)continue;
    if(fetchThumbnail(slot.item.currentRow,t))return;
   }
   return;
  }else if(page==="flow"){
   if(coverFlow.moving)return;
   start=Math.max(0,flowIndex-3);end=Math.min(rows.length,flowIndex+4);
  }else if(coverList||page==="search"){
   if(results.moving)return;
   start=Math.max(0,Math.floor((results.contentY-results.originY-(coverList?54:0))/(coverList?132:92)));
   end=Math.min(rows.length,start+6);
  }else return;
  for(var n=start;n<end;n++)if(fetchThumbnail(rows[n],t))return;
 }
 Timer {interval:800;repeat:true;running:app.visible&&!!app.api&&(coverList||page==="flow"||page==="search");onTriggered:fetchVisibleArtwork()}

 property var cacheInfo: sessionData.cache || ({percent:-1,phase:"idle",target:"current"})
 property int cachePercent: typeof cacheInfo.percent === "number" ? cacheInfo.percent : -1
 property bool cachePending: sessionData.outputSwitching||cacheInfo.phase==="connecting"||cacheInfo.phase==="retrying"
 // Use only the foreground playback status. The ring may already refer to
 // the next song. Never infer a buffer from the logical length of a file.
 readonly property bool fillingAudio:!!player.waiting&&!player.offline&&!player.paused&&
     !sessionData.outputSwitching&&!sessionData.downloadRecovering&&
     (player.phase==="starting"||player.phase==="buffering")
 // Measure the published prefix only when waiting for this song. One
 // snapshot per window, no extra polling and no samples from prefetch.
 property var bufferSample:null
 property int bufferKiB:-1
 function updateBufferRate(p,now){
  if(!p||!p.waiting||p.offline||p.paused||!p.total||!p.song||
     (p.phase!=="buffering"&&p.phase!=="starting")||p.received>=p.total){
   bufferSample=null;bufferKiB=-1;return;
  }
  var id=String(p.song.id||""),bytes=p.received||0,last=bufferSample;
  var ms=last?now-last.at:0;
  if(!last||id!==last.id||p.total!==last.total||bytes<last.bytes||ms<0||ms>8000){
   bufferKiB=-1;
  }else{
   if(ms<3000)return;
   var speed=Math.round((bytes-last.bytes)*1000/(ms*1024));
   // Filling a hole can publish a whole cached island in one update.
   bufferKiB=speed>1024?-1:speed;
  }
  bufferSample={id:id,bytes:bytes,at:now,total:p.total};
 }
 function bufferingText(){
  if(!fillingAudio)return "";
  if(!player.total)return "正在连接音源…";
  var received=Math.max(0,Math.min(player.total,player.received||0));
  if(received===player.total)return "正在校验音频…";
  if(bufferKiB>=0)return "缓冲中 · "+bufferKiB+" KiB/s · "+Math.floor(received*100/player.total)+"%";
  var amount=received>=1048576?(received/1048576).toFixed(1)+" MiB":Math.floor(received/1024)+" KiB";
  return "缓冲中 · "+amount+" / "+(player.total/1048576).toFixed(1)+" MiB";
 }
 property alias flowIndex:coverFlow.currentIndex
 property int settledFlowIndex:0
 property bool flowVertical:false
 property bool sceneMoving:lyricAnimating||(page==="flow"?(waveActive?!!waveView.item&&waveView.item.moving:coverFlow.moving):page==="lyrics"?(!lyricFollowing&&lyricList.moving):coverList?results.moving:false)
 property var deferredSession:null
 onSceneMovingChanged:if(!sceneMoving&&deferredSession){var latest=deferredSession;deferredSession=null;consume(latest);}
 function receive(s){if(sceneMoving&&s.active&&s.hold===sessionData.hold&&s.volumeRevision===volumeSeen){deferredSession=s;return;}deferredSession=null;consume(s);}
 Timer {id:flowMetadata;interval:180;onTriggered:if(!coverFlow.moving)settledFlowIndex=flowIndex}
 Connections {target:coverFlow;onCurrentIndexChanged:flowMetadata.restart();onMovementEnded:flowMetadata.restart()}
 property bool mediaPage:page==="player"||page==="lyrics"
 // A directory ticket can survive returning to the browser or switching to
 // its seven-track transport queue. Neither needs a hidden full-size canvas.
 readonly property bool catalogMedia:!!rows.catalog||!!player.catalog
 // Until the URL resolves, use the chosen quality. An actual format
 // takes precedence over the request, including any server-side fallback.
 readonly property bool streamingFlac:{
  if(!player.song||player.offline||player.offlineOnly)return false;
  var format=(sessionData.sourceQuality||{}).format;
  if(format)return String(format).toLowerCase()==="flac";
  return ["lossless","hires","jyeffect","sky","jymaster","vivid"].indexOf(sessionData.quality)>=0;
 }
 readonly property bool boundedArtwork:catalogMedia||streamingFlac
 readonly property bool localMedia:!!(player.song&&player.song.localPath)
 readonly property bool playerBoundedArt:boundedArtwork||localMedia
 readonly property int localListPixels:96
 readonly property int localAlbumPixels:64
 readonly property bool indexedLyrics:!!sessionData.lyricCues
 readonly property bool compactLyrics:boundedArtwork||indexedLyrics
 readonly property bool deferCatalogLyrics:compactLyrics&&(!visible||page!=="lyrics"||analysisOpen)
 onDeferCatalogLyricsChanged:if(lyricReady&&(visible||deferCatalogLyrics))syncLyrics()
 property bool coverList:page==="list"||page==="queue"
 property real contentInset:coverList?0:24
 property var flowSong:rows[settledFlowIndex]||({id:"",name:"暂无歌曲",artist:""})
 // The cached browser paints its own opaque background. Preserve the existing
 // ambient art behind it instead of loading another size of the first jacket.
 property string backgroundId:page==="flow"&&!waveActive?flowSong.id:song.id
 property int artThumbnailSize:96
 property int searchThumbnailSize:56
 readonly property color playerBase:"#202020"
 property color mediaTint:"#454545"
 property int waveStartIndex:0
 function openFlow(){
  if(catalogJob)return;
  if(page==="player"||page==="lyrics"||page==="queue"){
   if(player.offlineOnly&&player.catalog){
    // The playback queue is just the transport window. Reuse the exact
    // browser snapshot where possible, even after opening that queue.
    var view=rows;
    for(var i=history.length-1;i>=0&&view.catalog!==player.catalog;i--)view=history[i].rows;
    if(view.catalog===player.catalog&&view.length===player.catalogTotal)
     go("flow","封面浏览",view,"cached",player.catalogIndex);
    else readCatalog(player.catalog,player.catalogTotal,true);
    return;
   }
   var q=sessionData.queue||[];
   if(!q.length){notice="播放队列为空";return;}
   go("flow","封面浏览",q,player.offlineOnly?"cached":"queue",player.index);
  }else if(listing==="playlists")notice="请先打开一个歌单";
  else if(rows.length)go("flow","封面浏览",rows,listing,0);
  else notice="暂无可浏览的歌曲";
 }
 function playFlow(i){
  if(i<0||i>=rows.length||catalogJob)return;
  var fromQueue=page==="queue";
  var offline=fromQueue?!!player.offlineOnly:listing==="cached"||listing==="local";
  if(!offline&&wifiConnecting){showToast("正在连接 WiFi，请稍候…");return;}
  var ticket=fromQueue?player.catalog:rows.catalog;
  if(offline&&ticket){
   var absolute=fromQueue?player.catalogIndex-player.index+i:i;
   var track=catalogRow(i);
   if(!track||!track.id)return;
   // Freeze the identity, save the scroll position, then retire the list
   // before requesting the decoder. Do not read from a retired slot.
   var id=String(track.id);
   go("player","正在播放");
   action("play",id,{catalog:ticket,offline:true,index:absolute});
   return;
  }else{
   // Legacy and online lists use the bounded queue protocol.
   var first=rows.length>20?Math.min(Math.max(0,i-3),rows.length-20):0;
   action("play","",{queue:rows.length<=20?rows:rows.slice(first,first+20),index:i-first,offline:offline});
  }
  go("player","正在播放");
 }
 property bool fullscreen: page === "player" || page === "lyrics" || page === "login" || page === "flow" || coverList
 // Keep the uncommitted suffix: a candidate may consume one syllable or a phrase.
 // Dynamic programming avoids greedy splits such as xian -> xi + an.
 function splitPinyin(raw){
  var best=[],cost=[],n=raw.length;best[n]=[];cost[n]=0;
  for(var i=n-1;i>=0;i--){
   if(raw.charAt(i)==="'"){if(best[i+1]){best[i]=best[i+1];cost[i]=cost[i+1];}continue;}
   for(var len=Math.min(6,n-i);len>0;len--){
    var key=raw.substr(i,len);if(key.indexOf("'")>=0)continue;
    var complete=!!pinyin[key],partial=i+len===n&&!!pinyinPrefixes[key];
    if((complete||partial)&&best[i+len]){var score=cost[i+len]+(complete?1:1.25);if(cost[i]===undefined||score<cost[i]){cost[i]=score;best[i]=[{key:key,end:i+len,complete:complete}].concat(best[i+len]);}}
   }
  }
  return best[0]||[];
 }
 function makeCandidates(raw,parts){
  if(!raw)return [];
  var out=[],seen={},compact=raw.replace(/'/g,""),matches=[];
  function add(text,consume){if(!seen[text]&&out.length<160){seen[text]=true;out.push({text:text,consume:consume});}}
  for(var key in pinyinPhrases){
   if(compact.indexOf(key)===0)matches.push({key:key,partial:false});
   else if(compact.length>=2&&key.indexOf(compact)===0)matches.push({key:key,partial:true});
  }
  matches.sort(function(a,b){if(a.partial!==b.partial)return a.partial?1:-1;return a.partial?a.key.length-b.key.length:b.key.length-a.key.length;});
  for(var m=0;m<matches.length;m++){
   var match=matches[m],consume=raw.length;
   if(!match.partial){var letters=0;consume=0;while(consume<raw.length&&letters<match.key.length){if(raw.charAt(consume)!=="'")letters++;consume++;}}
   var words=pinyinPhrases[match.key];for(var w=0;w<words.length;w++)add(words[w],consume);
  }
  var first=parts.length?parts[0]:null;
  if(!first){for(var len=Math.min(6,raw.length);len>0;len--)if(pinyin[raw.slice(0,len)]){first={key:raw.slice(0,len),end:len,complete:true};break;}}
  if(first&&first.complete){var chars=pinyin[first.key];for(var c=0;c<chars.length;c++)add(chars.charAt(c),first.end);}
  else if(first){for(var syllable in pinyin)if(syllable.indexOf(first.key)===0){var values=pinyin[syllable];for(var v=0;v<Math.min(3,values.length);v++)add(values.charAt(v),first.end);}}
  return out;
 }
 function typeKey(k){
  if(chinese&&(/^[a-z]$/i.test(k)||(k==="'"&&composing.length))){if(composing.length<48)composing+=k.toLowerCase();}
  else{finishComposition();editor.insert(editor.cursorPosition,k);}
 }
 function commit(i){var at=candidatePage*4+i;if(at>=0&&at<candidates.length){var choice=candidates[at];editor.insert(editor.cursorPosition,choice.text);composing=composing.slice(choice.consume).replace(/^'+/,"");candidatePage=0;}}
 function finishComposition(){
  for(var i=0;composing&&i<48;i++){if(candidates.length){candidatePage=0;commit(0);}else{editor.insert(editor.cursorPosition,composing);composing="";}}
 }
 function keyboardBackspace(){if(composing)composing=composing.slice(0,-1);else if(editor.selectionStart!==editor.selectionEnd)editor.remove(editor.selectionStart,editor.selectionEnd);else editor.remove(Math.max(0,editor.cursorPosition-1),editor.cursorPosition);}
 function resetSearch(){
  finishComposition();keyboard=false;
  activeSearchQuery="";listing="";rows=[];total=0;offset=0;notice="";
  if(searchText.text)searchText.text="";
  page="search";pageTitle="搜索";
 }
 function submitSearch(){
  finishComposition();keyboard=false;
  var q=String(searchText.text||"");
  if(!q.replace(/\s+/g,"")){resetSearch();return;}
  if(wifiConnecting&&!networkConnected){showToast("正在连接 WiFi，请稍候…");return;}
  activeSearchQuery=q;listing=searchAlbum?"album-search":"search";rows=[];total=0;offset=0;action(listing,"0\t"+activeSearchQuery);
 }
 function toggleSearchMode(){finishComposition();searchAlbum=!searchAlbum;if(String(searchText.text||"").replace(/\s+/g,""))submitSearch();else resetSearch();}
 function createRequest(){return new XMLHttpRequest();}
 function request(method,route,body,callback) {
  var r=createRequest(),done=false,entry={until:Date.now()+(route.indexOf("analysis")===0?850:(route==="status"||route.indexOf("status/")===0||route.indexOf("pulse/")===0)?3000:(route==="local-tracks"?180000:(route==="local-folders"||route==="download-folders"?60000:12000)))};
  function finish(code,text){
   if(done)return;
   done=true;r.onreadystatechange=null;
   // Break the XHR -> completion -> old catalog / status reference chain
   // before handing off to a callback that can initiate the next request.
   var complete=callback;callback=null;entry.fail=null;
   var next=[];for(var n=0;n<inflight.length;n++)if(inflight[n]!==entry)next.push(inflight[n]);
   inflight=next;if(complete)complete(code,text);
  }
  entry.fail=function(){try{finish(0,"");}finally{r.abort();}};
  inflight=inflight.concat([entry]);
  r.onreadystatechange=function(){if(r.readyState===XMLHttpRequest.DONE)finish(r.status,r.responseText);};
  try{r.open(method,api+route);if(body!==null)r.setRequestHeader("Content-Type","application/json");r.send(body===null?"":JSON.stringify(body));}catch(e){if(entry.fail)entry.fail();}
 }
 property bool audioScanPending: false
 property string scanState:"idle"
 property string scanError:""
 property bool scanBusy:audioScanPending||scanState==="scanning"
 function scanHeadphones(){
  if(pending||sessionData.busy||scanBusy)return;
  if(page!=="headphones")go("headphones","选择实验耳机");
  rows=[];notice="";scanError="";total=0;listing="";accountAfterConnect=false;networkReturnPending=false;
  if(sessionData.audioOutput==="wired"||sessionData.audioOutput==="balanced"||sessionData.audioOutput==="pan-bluetooth")startHeadphoneScan();
  else{audioScanPending=true;scanState="preparing";action("audio-output","wired");}
 }
 function startHeadphoneScan(){audioScanPending=false;scanState="scanning";action("scan-headphones");}
 function parseDevices(text,phone){
  var found=[],byId={},lines=text.split("\n");
  for(var i=0;i<lines.length;i++){
   var m=lines[i].trim().match(/^(?:device=)?((?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2})(?:\s+name=(.*))?$/);
   if(!m)continue;var id=m[1].toUpperCase(),name=(m[2]||"").trim();
   if(phone&&id===phone.toUpperCase())continue;
   if(typeof byId[id]!=="undefined"){if(name)found[byId[id]].name=name;continue;}
   byId[id]=found.length;found.push({id:id,name:name||"未命名设备 · "+id.slice(-5),artist:"轻点选择 · "+id.slice(-8),duration:0});
  }
  return found;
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
 function parseWifi(text){
  var found=[],by={},lines=String(text||"").split("\n");
  for(var i=0;i<lines.length;i++){
   var line=lines[i].replace(/\r$/,"");
   if(!line||line.indexOf("bssid /")===0||line.indexOf("NVRAM WARNING")>=0)continue;
   var f=line.split("\t");if(f.length<5)continue;
   var ssid=decodeWifiSsid(String(f[4]).replace(/\r$/,""));if(!ssid)continue;
   var sig=parseInt(f[2],10);if(isNaN(sig))sig=-999;
   var flags=String(f[3]||"");
   if(typeof by[ssid]!=="undefined"){
    var old=found[by[ssid]];
    if(sig>old.signal){old.signal=sig;old.artist=wifiSecurity(flags)+" · "+sig+" dBm";}
    continue;
   }
   by[ssid]=found.length;
   found.push({id:ssid,name:ssid,artist:wifiSecurity(flags)+" · "+sig+" dBm",signal:sig});
  }
  found.sort(function(a,b){return b.signal-a.signal;});
  return found;
 }
 function openApp(){
  if(opening)return;
  actionQueue=[];outputMenu=false;volumeSeen=-1;volumeVisible=false;artRequested="";opening=true;
  request("POST","open",{},function(code){
   opening=false;
   if(code!==202){notice="请先暂停 Sony 播放，再打开网易云音乐";return;}
   page="home";pageTitle="网易云音乐";history=[];notice="";networkReturnPending=false;
   closePageLoad();
   resetPoll();firstStatus=true;seen=-1;lyricSeen=-1;loginPolling=false;loginState=0;
   restorePending=true;restoreAttempts=0;restoreAfter=0;
   wantAccount();visible=true;
   requestStatus();
  });
 }
 function wantAccount(){
  accountAfterConnect=true;accountRetries=0;accountRetryAfter=0;
 }
 function isListPageKind(k){return k==="daily"||k==="search"||k==="album-search"||k==="favorites"||k==="playlists"||k==="albums"||k==="album"||k==="playlist";}
 function listContextMatches(k){
  if(k==="daily")return page==="list"&&listing==="daily";
  return k===listing&&(page==="list"||page==="search");
 }
 function clearPageLoad(){pageLoadKind="";}
 function beginPageLoad(item){
  pageLoadKind=item.cmd;
  pageLoadAbandoned=false;
 }
 function retirePageLoadForNavigation(){
  navEpoch++;
  if(pageLoadKind){
   var waiting=!!sessionData.busy||pending;
   clearPageLoad();
   pageLoadAbandoned=true;
   if(waiting)action("cancel");
  }
  if(actionQueue&&actionQueue.length){
   var kept=[];
   for(var i=0;i<actionQueue.length;i++){
    var queued=actionQueue[i];
    if(isListPageKind(queued.cmd)&&(queued.epoch===undefined||queued.epoch!==navEpoch))continue;
    kept.push(queued);
   }
   if(kept.length!==actionQueue.length)actionQueue=kept;
  }
 }
 function closePageLoad(){
  navEpoch++;
  clearPageLoad();
  pageLoadAbandoned=false;
 }
 function cancelRestore(){
  restorePending=false;restoreAttempts=0;restoreAfter=0;
 }
 function restoreSession(s,fresh){
  if(!s.active){cancelRestore();accountAfterConnect=false;return;}
  if(s.accountExpired||s.savedAccount===false){
   account="";accountAfterConnect=false;
  }
  if(s.network==="connected"||s.panOwned||!s.autoConnect||!s.phone||
     s.audioOutput==="sony-bluetooth"||(s.network&&s.network!=="disconnected")||
     (s.audioOutput==="pan-bluetooth"&&!s.panAudioAvailable))cancelRestore();
  // Only retry a temporary controller conflict. The PAN daemon handles link
  // loss itself. Never retry a failed pairing, take RF from Sony or rescan.
  if(fresh&&s.kind==="restore-network"&&restoreAttempts>0){
   if(s.restoreBlocked&&restoreAttempts<3){
    restorePending=true;restoreAfter=Date.now()+(restoreAttempts===1?3000:10000);
   }else cancelRestore();
  }
  if(forgetTarget||s.busy||pending||s.outputSwitching||audioScanPending||page==="login"||batchRunning)return;
  if(restorePending&&Date.now()>=restoreAfter){
   restorePending=false;restoreAttempts++;action("restore-network");return;
  }
  if(accountAfterConnect&&s.network==="connected"&&!s.clockNeedsSync&&Date.now()>=accountRetryAfter){
   accountAfterConnect=false;action("account");
  }
 }
 function consumeAccount(s,r){
  var a=r.trim().split("\t");
  if(s.accountExpired){account="";accountAfterConnect=false;return;}
  if(a[0]==="login"&&a[1]==="8821"){
   loginState=8821;account="";accountAfterConnect=false;notice="请继续完成安全验证";return;
  }
  if(a[0]==="account"&&a.length>=3&&a[2]){
   loginState=0;account=a[2];accountAfterConnect=false;accountRetries=0;return;
  }
  if(s.message&&accountSaved&&accountRetries<2&&page!=="login"&&!pending){
   accountRetryAfter=Date.now()+(accountRetries===0?3000:10000);
   accountRetries++;accountAfterConnect=true;
  }
 }
 function audioReleased(s){
  return s&&s.active===false&&s.player&&s.player.running===false&&s.pcm4Open!==true;
 }
 function closeApp(){
  if(closing)return;
  closing=true;resetPoll();actionQueue=[];
  closePageLoad();
  forgetTarget=null;cancelRestore();firstStatus=false;accountAfterConnect=false;cachePrompt=null;exitCacheSelection();closeAnalyzer();clearCacheConfirm=false;coverMode=false;loginPolling=false;keyboard=false;
  // Keep the Sony controls covered until the service confirms audio release.
  function finish(ok){
   closing=false;
   if(ok)visible=false;
   else if(visible)notice="未确认播放已停止，请重试退出";
  }
  request("POST","action",{command:"close"},function(code){
   if(code!==202){finish(false);return;}
   request("GET","status",null,function(status,text){
    var ok=false;
    if(status===200){try{ok=audioReleased(JSON.parse(text));}catch(e){}}
    finish(ok);
   });
  });
 }
 function action(cmd,arg,extra){
  if(wifiConnecting&&!networkConnected&&["search","album-search","daily","account","favorites","playlists","albums","album","playlist","login","login-poll","verify","logout","like","unlike","quality","cache-batch","cache-current"].indexOf(cmd)>=0){
   showToast("正在连接 WiFi，请稍候…");return;
  }
  var body=extra||{};body.command=cmd;body.arg=arg||"";
  var item={cmd:cmd,body:body};
  if(isListPageKind(cmd)){item.page=page;item.listing=listing;item.epoch=navEpoch;}
  if(pending){
   if(cmd==="volume"||cmd==="seek"||cmd==="play"){
    var kept=[];for(var i=0;i<actionQueue.length;i++)if(actionQueue[i].cmd!==cmd)kept.push(actionQueue[i]);
    actionQueue=kept;
   }
   item.body=JSON.parse(JSON.stringify(body));
   actionQueue=actionQueue.concat([item]);
   return;
  }
  actionQueue=[];
  dispatchAction(item);
 }
 function dispatchAction(item){
  var cmd=item.cmd,body=item.body;
  if(isListPageKind(cmd)){
   if(item.epoch!==undefined&&(item.epoch!==navEpoch||item.page!==page||item.listing!==listing)){
    if(actionQueue.length){var queuedNext=actionQueue[0];actionQueue=actionQueue.slice(1);dispatchAction(queuedNext);}
    else pending=false;
    return;
   }
   beginPageLoad(item);
  }
  if(["wifi-scan","wifi-connect","wifi-disconnect","wifi-forget","connect","disconnect","forget-phone","scan","select-phone","scan-headphones","select-headphone","audio-output","cancel"].indexOf(cmd)>=0)cancelRestore();
  if(cmd==="logout"||cmd==="login"||cmd==="verify")accountAfterConnect=false;
  if(cmd==="audio-output"||cmd==="scan-headphones"||cmd==="select-headphone"){accountAfterConnect=false;networkReturnPending=false;}
  if(cmd==="wifi-connect"){wantAccount();networkReturnPending=(page==="network"||page==="headphones");}
  if(cmd==="wifi-disconnect"||cmd==="wifi-forget"){accountAfterConnect=false;networkReturnPending=false;}
  var phoneRequest=phonePanel&&(cmd==="wifi-scan"||cmd==="wifi-connect"||cmd==="wifi-disconnect"||cmd==="wifi-forget"||cmd==="scan"||cmd==="select-phone"||cmd==="connect"||cmd==="disconnect");
  if(phoneRequest){phoneJob=cmd;notice="";}
  pending=true;
  request("POST","action",body,function(code){
   try{
    if(code===202){if(cmd==="sony-db-update"){notice="已开始在线刷新原生播放器曲库…";poll();return;}if(cmd==="cache-current"){notice="已开始缓存当前歌曲";poll();return;}if(cmd==="local-folder"&&listing==="local"&&page==="list")fetchLocal();poll();return;}
    var stalePageAction=isListPageKind(cmd)&&(item.epoch===undefined||item.epoch!==navEpoch||item.page!==page||item.listing!==listing);
    if(cmd==="cancel"){poll();return;}
    if(isListPageKind(cmd)){
     if(pageLoadKind===cmd)clearPageLoad();
     if(stalePageAction){poll();return;}
    }
    if(cmd==="play-mode"){notice="";poll();return;}
    if(cmd==="daily"){
     if(dailyList&&dailyRequest>=0){dailyRequest=-1;notice="每日推荐暂时不可用，请稍后重试";}
     return;
    }
    if(cmd==="play"&&body.catalog&&code===409){notice="缓存目录已更新，请重新打开本地下载";return;}
    if(phoneRequest){
     if(phoneJob!==cmd)return;
     phoneJob="";phoneTarget="";networkReturnPending=false;accountAfterConnect=false;
     if(cmd==="wifi-scan"){phoneScanError=batchRunning?"请先停止批量缓存":"扫描未启动，请稍后重试";return;}
    }
    notice=cmd==="wifi-forget"?"未能忘记网络，请检查当前网络和播放状态":batchRunning?"请先停止批量缓存再执行此操作":cmd==="delete-cache"?"正在写入缓存，请稍后再删除":cmd==="cache-batch"?"无法开始缓存，请检查网络和当前任务":"操作未完成，请稍后重试";
    if(cmd==="wifi-connect")networkReturnPending=false;
    if(cmd==="audio-output")requestedOutput="";if(cmd==="quality")requestedQuality="";
    if(cmd==="scan-headphones"||(cmd==="audio-output"&&audioScanPending)){audioScanPending=false;scanState="error";scanError=notice;}
   }finally{
    if(actionQueue.length){var next=actionQueue[0];actionQueue=actionQueue.slice(1);dispatchAction(next);}
    else pending=false;
   }
  });
 }
 function syncSharedNetwork(s){
  if(s.active&&s.network==="connected"&&sessionData.network!=="connected"){
   if(notice==="正在连接 WiFi…"||notice==="请在设置中连接 WiFi"||notice==="WiFi 连接失败，请在设置中重试")notice="";
   if(page!=="login"&&page!=="headphones"&&!audioScanPending)wantAccount();
  }
  if(s.network==="connected"&&networkReturnPending){networkReturnPending=false;if((page==="network"||page==="headphones"))back();}
 }
 function go(p,title,items,kind,startIndex){
  coverMode=false;
  history=history.concat([{page:page,title:pageTitle,rows:rows,listing:listing,offset:offset,total:total,searchQuery:activeSearchQuery,playlistId:playlistId,
                           scroll:cachedList?results.contentY-results.originY:0,waveIndex:waveActive&&waveView.item?waveView.item.selected:0}]);
  if(p==="flow"){
   waveStartIndex=startIndex>=0&&startIndex<items.length?startIndex:0;
   listing=kind;rows=items;
  }
  page=p;pageTitle=title;keyboard=false;if(pageJumpMode)closePageJump();notice="";motion=1;
  if(mediaPage)transition.stop();else transition.restart();
 }
 function back(){if(forgetTarget){forgetTarget=null;return;}if(waveWide){waveView.item.wide=false;return;}if(cachePrompt){cachePrompt=null;return;}if(selectingCache){exitCacheSelection();return;}if(analysisOpen){analyzerLoader.item.closeView();return;}if(outputMenu){outputMenu=false;return;}if(playerMenu){playerMenu=false;return;}if(clearCacheConfirm){clearCacheConfirm=false;return;}if(page==="list"&&localAlbumOpen){closeLocalAlbum();return;}if(coverMode){coverMode=false;return;}keyboard=false;if(pageJumpMode)closePageJump();wifiPasswordMode=false;wifiPasswordText="";wifiTarget="";editor.text=searchText.text;modal=false;loginPolling=false;if(history.length){var h=history.slice(),last=h.pop();history=h;waveStartIndex=last.waveIndex||0;page=last.page;pageTitle=last.title;rows=last.rows;listing=last.listing;offset=last.offset;total=last.total;activeSearchQuery=last.searchQuery||"";playlistId=last.playlistId;if(cachedList&&last.scroll)results.contentY=results.originY+last.scroll;}else{page="home";pageTitle="网易云音乐";}motion=-1;transition.restart();}
 function chooseTab(t){playerMenu=false;clearCacheConfirm=false;coverMode=false;tab=t;history=[];keyboard=false;if(pageJumpMode)closePageJump();loginPolling=false;notice="";rows=[];total=0;offset=0;page=["home","search","library","settings"][t];pageTitle=["网易云音乐","搜索","我的音乐","设置"][t];motion=1;transition.restart();if(t===2&&networkConnected&&!clockNeedsSync&&!pending&&!sessionData.busy&&sessionData.savedAccount!==false&&!sessionData.accountExpired){wantAccount();restoreSession(sessionData,false);}}
 function time(ms){var s=Math.max(0,Math.floor((ms||0)/1000));return Math.floor(s/60)+":"+(s%60<10?"0":"")+(s%60);}
 function artVersion(id){return String(id)===String(song.id)?sessionData.artRevision||0:thumbnailVersion(id);}
 function art(id){return id && api ? api+"art/"+id+"?v="+artVersion(id)+"r"+(imageRetries[id]||0) : "";}
 function coverKey(track){
  if(!track||track.id===undefined||track.id===null||String(track.id)==="")return "";
  var id=String(track.id);
  if(page==="list"&&listing==="playlists")return "p"+id;
  if(page==="list"&&listing==="albums")return "a"+id;
  if((page==="list"||page==="search")&&listing==="album-search")return "a"+id;
  if(page==="list"||page==="search"){
   if(listing==="daily"||listing==="playlist"||listing==="album"||listing==="favorites"||listing==="search")return "s"+id;
  }
  return id;
 }
 function load(kind,title,id){cancelCatalog();catalogRefreshTried=false;go("list",title);listing=kind;playlistId=id||"";rows=[];offset=0;total=0;fetchRows();}
 readonly property bool dailyList:page==="list"&&listing==="daily"
 readonly property string dailyHint:!networkConnected?(wifiConnecting?"正在连接 WiFi…":"连接 WiFi 后查看"):clockNeedsSync?"请先校准播放器时间":
    sessionData.accountExpired?"登录已失效，轻点重新登录":!accountSaved?"登录后查看专属推荐":"按你的听歌喜好每天更新"
 property int dailyRequest:-1
 onDailyListChanged:if(!dailyList)dailyRequest=-1
 function openDaily(start){
  if(dailyRequest>=0||firstStatus||sessionData.busy){showToast("正在加载，请稍候");return;}
  if(!networkConnected){if(wifiConnecting)showToast("正在连接 WiFi，请稍候…");else openSetting("connection");return;}
  if(clockNeedsSync){showToast("请先校准播放器时间");return;}
  if(loginState===8821){go("login","登录网易云");return;}
  if(!accountSaved){login();return;}
  if(!dailyList){
   cancelCatalog();go("list","每日推荐");listing="daily";playlistId="";rows=[];offset=0;total=0;
  }
  // Keep the previous page playable if the new request fails. Only the
  // confirmed reply advances offset, including the wrap to the first page.
  notice="";dailyRequest=start;action("daily",String(start));
 }
 function acceptDaily(text,failed){
  if(!dailyList||dailyRequest<0)return;
  var expected=dailyRequest;dailyRequest=-1;
  if(failed)return;
  var header=/^page\t(\d+)\t(\d+)(?:\n|$)/.exec(text);
  if(!header||Number(header[1])!==expected){notice="每日推荐读取失败，请重试";return;}
  parseRows(text);results.positionViewAtBeginning();
 }
 function fetchRows(){if(listing==="cached"){fetchCache();return;}if(listing==="local"){fetchLocal();return;}if(listing==="search"||listing==="album-search"){action(listing,String(offset)+"\t"+activeSearchQuery);return;}action(listing,(listing==="playlist"||listing==="album")?playlistId+":"+offset:String(offset));}
 function playAt(i){if(listing==="local"&&!localAlbumOpen&&rows[i]&&rows[i].tracks){openLocalAlbum(i);return;}if(listing==="playlists"){load("playlist",rows[i].name,rows[i].id);return;}if(listing==="albums"){load("album",rows[i].name,rows[i].id);return;}if(listing==="album-search"){load("album",rows[i].name,rows[i].id);return;}playFlow(i);}
 // consume() treats the first status as a baseline. A scan that completes
 // before then would be mistaken for the preceding session's last result.
 function fetchCache(){cancelCatalog();if(firstStatus||pending||sessionData.busy){cacheFetchPending=true;notice="正在读取缓存…";return;}cacheFetchPending=false;action("cached","0");}
 function localFolderPart(p){var i=p.lastIndexOf("/");return i>0?p.substring(0,i):p;}
 function localDirLabel(p){var n=localFolderPart(p),j=n.lastIndexOf("/");return j>=0?n.substring(j+1):n;}
 function groupLocalAlbums(items){
  var map={},order=[];
  for(var i=0;i<items.length;i++){
   var t=items[i],p=String(t.localPath||""),dir=localFolderPart(p),name=localDirLabel(p);
   var g=map[dir];
   if(!g){g={id:"local-dir:"+dir,dir:dir,name:name||String(t.source||"本地"),artist:"",coverId:t.id,source:t.source||"",songCount:0,tracks:[],artistCount:{}};map[dir]=g;order.push(g);}
   g.tracks.push(t);g.songCount++;
   var a=String(t.artist||"");if(a)g.artistCount[a]=(g.artistCount[a]||0)+1;
  }
  for(var j=0;j<order.length;j++){
   var h=order[j],best="",bestN=0,kinds=0;
   for(var a2 in h.artistCount){kinds++;if(h.artistCount[a2]>bestN){bestN=h.artistCount[a2];best=a2;}}
   h.artist=best?(kinds>1?best+" 等":best):(h.source||"本地");
   delete h.artistCount;
  }
  order.sort(function(a,b){return a.name<b.name?-1:a.name>b.name?1:0;});
  return order;
 }
 function openLocalAlbum(i){
  var g=rows[i];if(!g||!g.tracks)return;
  localAlbums=rows.slice();localAlbumOpen=true;localAlbumName=g.name;rows=g.tracks;total=rows.length;offset=0;
  if(typeof results!=="undefined")results.positionViewAtBeginning();
 }
 function closeLocalAlbum(){
  if(!localAlbumOpen)return;
  localAlbumOpen=false;localAlbumName="";rows=localAlbums;total=rows.length;offset=0;
  if(typeof results!=="undefined")results.positionViewAtBeginning();
 }
 function fetchLocal(retry){
  cancelCatalog();localLoading=true;
  request("GET","local-tracks",null,function(code,text){
   if(code===202){if(page==="list"&&listing==="local"){localLoading=true;localScanPoll.restart();}return;}
   if(code===409&&!retry){localLoading=false;request("POST","open",{},function(c){if(c===202)fetchLocal(true);else notice="本地音乐读取失败";});return;}
   localLoading=false;if(page!=="list"||listing!=="local")return;
   if(code!==200){notice="本地音乐读取失败";return;}
   try{var d=JSON.parse(text);localAlbums=groupLocalAlbums(d.items||[]);localAlbumOpen=false;localAlbumName="";rows=localAlbums;total=rows.length;offset=0;}catch(e){notice="本地音乐读取失败";}
  });
 }
 function folderLabel(f){
  if(!f)return "本机 MUSIC";
  var root="本机 MUSIC",p=f;
  if(p.indexOf("sd:")===0){root="SD 卡 MUSIC";p=p.substring(3);}
  else if(p.indexOf("i:")===0){p=p.substring(2);}
  else if(p==="."){p="";}
  return p?root+"/"+p:root;
 }
 function folderParent(f){
  if(!f||f==="i:"||f==="sd:")return "";
  var prefix="i:",rel=f;
  if(f.indexOf("sd:")===0){prefix="sd:";rel=f.substring(3);}
  else if(f.indexOf("i:")===0){rel=f.substring(2);}
  else if(f===".")return "";
  if(!rel)return "";
  var i=rel.lastIndexOf("/");
  return prefix+(i>=0?rel.substring(0,i):"");
 }
 function folderName(f){
  if(!f)return "本机 MUSIC";
  if(f==="i:"||f==="sd:")return f==="sd:"?"SD 卡 MUSIC":"本机 MUSIC";
  var p=f;
  if(p.indexOf("sd:")===0)p=p.substring(3);
  else if(p.indexOf("i:")===0)p=p.substring(2);
  else if(p===".")return "本机 MUSIC";
  var i=p.lastIndexOf("/");return i>=0?p.substring(i+1):p;
 }
 function folderChildren(path,all){
  var out=[];if(!all||!path)return out;
  for(var i=0;i<all.length;i++){
   var f=all[i];if(f===path||f.indexOf(path)!==0)continue;
   var rest=f.substring(path.length);
   if(rest.charAt(0)==="/")rest=rest.substring(1);
   if(!rest||rest.indexOf("/")>=0)continue;
   out.push(f);
  }
  out.sort(function(a,b){var x=folderName(a),y=folderName(b);return x<y?-1:x>y?1:0;});
  return out;
 }
 function folderCanGoUp(){return folderBrowse!=="i:"&&folderBrowse!=="sd:"&&folderBrowse!=="";}
 function folderRoots(){return [["i:","本机 MUSIC"],["sd:","SD 卡 MUSIC"]];}
 function folderMappedCurrent(){
  var f=folderCurrent();
  if(folderTarget==="local"){
   if(!f||f===".")return "sd:";
   if(f.indexOf("i:")===0||f.indexOf("sd:")===0)return f;
   return "i:"+f;
  }
  if(!f||f===".")return "i:";
  if(f.indexOf("i:")===0||f.indexOf("sd:")===0)return f;
  return "i:"+f;
 }
 function folderCurrent(){return folderTarget==="local"?(sessionData.localFolder||"sd:"):(sessionData.downloadFolder||"NetEase");}
 function openFolder(title,route){go("download-folder",title);folderBrowse=app.folderMappedCurrent();folderRows=[];folderLoading=true;request("GET",route,null,function(code,text){folderLoading=false;if(page!=="download-folder")return;if(code!==200){notice="无法读取文件夹";return;}try{var d=JSON.parse(text);folderRows=d.folders||[];}catch(e){notice="无法读取文件夹";}});}
 function openDownloadFolder(){folderTarget="download";openFolder("下载文件夹","download-folders");}
 function openLocalFolder(){folderTarget="local";openFolder("本地音乐文件夹","local-folders");}
 function chooseFolder(f){if(folderTarget==="local")action("local-folder",String(f||"."));else action("download-folder",String(f||"."));back();}
 function cacheSize(n){return (n/1048576).toFixed(1)+" MB";}
 function clearPlaybackCache(){clearCacheConfirm=false;action("clear-cache","",{confirm:true});}
 function parseRows(text){var a=[],lines=text.split("\n");total=0;for(var i=0;i<lines.length;i++){var s=lines[i].split("\t");if(s[0]==="page"){offset=Number(s[1]);total=Number(s[2]);}else if(s.length>=4 && /^\d+$/.test(s[0]))a.push({id:s[0],duration:Number(s[1]),name:s[2],artist:s[3],artLocal:false});}rows=a;if(typeof results!=="undefined")results.positionViewAtBeginning();}
 // The current status already owns the raw LRC. Don't keep a second JS
 // object graph for a hidden lyrics page while the catalog or player is up.
 function syncLyrics(){
  if(deferCatalogLyrics){
   lyricSeen=-1;
   if(lyrics.length)lyrics=[];
   return;
  }
  if(typeof sessionData.lyricRevision!=="number"||sessionData.lyricRevision===lyricSeen)return;
  lyricSeen=sessionData.lyricRevision;
  var raw=sessionData.lyrics||"",cues=sessionData.lyricCues;
  if(!cues){lyrics=parseLyricRows(raw);return;}
  var rows=[],stride=raw.length+1;
  for(var i=0;i<cues.length;i++){
   var cue=cues[i];
   rows.push({at:Math.floor(cue/stride),text:lyricAt(raw,cue%stride)});
  }
  lyrics=groupLyricTranslations(rows);
 }
 // Validate only a newly published index. A malformed optional index must
 // not suppress the raw LRC, or be carried across a lyric revision.
 function validLyricCues(raw,cues){
  if(typeof raw!=="string"||raw.length>65535||!Array.isArray(cues)||!cues.length||cues.length>768)return false;
  var stride=raw.length+1,prev=-1;
  for(var i=0;i<cues.length;i++){
   var n=cues[i],start=n%stride;
   if(typeof n!=="number"||!isFinite(n)||n<0||n<prev||Math.floor(n)!==n||n>=4294967296*stride||
      start>=raw.length||(start&&raw.charAt(start-1)!=="\n"))return false;
   prev=n;
  }
  return true;
 }
 function lyricWords(line){return line.replace(/\[[^\]]*\]/g,"").trim();}
 function lyricIsTranslation(text){return text.indexOf(app.lyricTranslationPrefix)===0;}
 function lyricPlain(text){return lyricIsTranslation(text)?text.substring(app.lyricTranslationPrefix.length).trim():text;}
 // Pair same-timestamp 〔译〕 lines with their original line so neither the
 // full-screen list nor the compact player shows translations as stray rows.
 function groupLyricTranslations(rows){
  var out=[],trans={};
  for(var i=0;i<rows.length;i++){
   var r=rows[i],text=r.text||"";
   if(!text)continue;
   if(lyricIsTranslation(text)){
    var body=lyricPlain(text);
    if(body&&trans[r.at]===undefined)trans[r.at]=body;
   }else out.push({at:r.at,text:text});
  }
  for(var j=0;j<out.length;j++)if(trans[out[j].at]!==undefined)out[j].translation=trans[out[j].at];
  return out;
 }
 function parseLyricRows(text){
  var rows=[],re=/\[(\d+):(\d+(?:\.\d+)?)\]/g;
  for(var start=0;start<text.length;start=end+1){
   var end=text.indexOf("\n",start);if(end<0)end=text.length;
   var line=text.substring(start,end),words=lyricWords(line),m;
   if(!words)continue;
   re.lastIndex=0;
   while((m=re.exec(line))!==null){
    var at=Math.round(Number(m[1])*60000+Number(m[2])*1000);
    if(at<=4294967295)rows.push({at:at,text:words});
   }
  }
  rows.sort(function(a,b){return a.at-b.at;});
  return groupLyricTranslations(rows);
 }
 // The compact player keeps only a numeric cue index. Decode the selected
 // timestamp group once to recover both its original and its translation.
 function compactLyric(raw,index,elapsed){
  var empty={text:"",translation:"",at:0};
  if(!raw||!index||!index.length)return empty;
  var stride=raw.length+1,lo=0,hi=index.length,limit=(Math.floor(elapsed)+1)*stride;
  while(lo<hi){
   var mid=Math.floor((lo+hi)/2);
   if(index[mid]<limit)lo=mid+1;else hi=mid;
  }
  if(!lo)return empty;
  var at=Math.floor(index[lo-1]/stride),first=lo-1,last=lo;
  while(first>0&&Math.floor(index[first-1]/stride)===at)first--;
  while(last<index.length&&Math.floor(index[last]/stride)===at)last++;
  var original="",translation="";
  for(var i=first;i<last;i++){
   var start=index[i]%stride,end=raw.indexOf("\n",start);
   var words=lyricWords(raw.substring(start,end<0?raw.length:end));
   if(!words)continue;
   if(lyricIsTranslation(words)){if(!translation)translation=lyricPlain(words);}
   else original=words;
  }
  if(!original)translation="";
  return {text:original,translation:translation,at:at};
 }
 function parseLyrics(text,compact){
  // On the bounded player keep just one number per timestamp. A cue encodes
  // its millisecond time and source line offset; the service caps LRC at 64 KiB.
  // Sorting also handles shared lines, out-of-order tags and duplicate times.
  var a=[],stride=text.length+1,re=/\[(\d+):(\d+(?:\.\d+)?)\]/g;
  for(var start=0;start<text.length;start=end+1){
   var end=text.indexOf("\n",start);
   if(end<0)end=text.length;
   var line=text.substring(start,end),words=lyricWords(line),m;
   if(!words)continue;
   re.lastIndex=0;
   while((m=re.exec(line))!==null){
    var at=Math.round(Number(m[1])*60000+Number(m[2])*1000);
    if(at<=4294967295)a.push(compact?at*stride+start:{at:at,text:words});
   }
  }
  return compact?a.sort(function(a,b){return a-b;}):a.sort(function(a,b){return a.at-b.at;});
 }
 function lyricAt(text,start){
  if(start<0)return "";
  var end=text.indexOf("\n",start);
  return lyricWords(text.substring(start,end<0?text.length:end));
 }
 function consume(s){
  updateBufferRate(s.active&&!s.outputSwitching&&!s.downloadRecovering?s.player:null,Date.now());
  // Follow an edited or relocated queue only after its snapshot is accepted.
  // Reusing the acknowledged array keeps delegates stable on elapsed ticks.
  if(page==="queue"&&hasQueueCursor(s)&&rows!==s.queue)rows=s.queue;
  // A completed cache write changes the URL itself. Drop only the delayed
  // placeholder retries for that song, even on the same command revision.
  if(s.artState==="ready"&&s.artRevision!==sessionData.artRevision&&s.player&&s.player.song)cancelArtRetry(s.player.song.id);
  if(typeof s.thumbnailRevision==="number"&&s.thumbnailRevision!==thumbnailSeen){
   if(s.thumbnailId){
    cancelArtRetry(s.thumbnailId);
    if(rows.catalog){
     var doneTrack=cacheTrack(String(s.thumbnailId));if(doneTrack)doneTrack.artLocal=true;
    }
    if(thumbnailVersions[s.thumbnailId]===undefined){
     if(thumbnailOrder.length>=128)delete thumbnailVersions[thumbnailOrder.shift()];
     thumbnailOrder.push(s.thumbnailId);
    }
    thumbnailVersions[s.thumbnailId]=s.thumbnailRevision;
   }
   thumbnailSeen=s.thumbnailRevision;
  }
  var vr=typeof s.volumeRevision==="number"?s.volumeRevision:0;
  if(volumeSeen>=0&&vr!==volumeSeen&&s.active)showVolume(s.player.volume);
  var refreshAfterBatch=cachedList&&batchRunning&&(!s.batch||!s.batch.running);
  if(refreshAfterBatch)cacheFetchPending=true;
  var first=firstStatus;firstStatus=false;
  // status holds the last completed command, even across closing and reopening
  // the app. Snapshot it once, without replaying selection, login or logout.
  if(first)seen=s.revision;
  volumeSeen=vr;syncSharedNetwork(s);sessionData=s;if(s.active&&cacheFetchPending&&!s.busy&&!pending&&(page==="cache-settings"||(page==="list"&&listing==="cached")))fetchCache();if(s.active)ensureArt();
  restoreSession(s,s.revision!==seen);
  if(!s.active){
   if(audioReleased(s)||(!closing&&!s.pcm4Open&&!(s.player&&s.player.running)))visible=false;
   return;
  }
  if(first&&!networkConnected){
   if(s.audioOutput==="sony-bluetooth")notice="蓝牙耳机由 Sony 管理，可播放本地下载";
   else if(!s.phone)notice="请在设置中连接 WiFi";
  }
  if(s.active&&!networkConnected){
   if(wifiConnecting&&(!notice||notice==="请在设置中连接 WiFi"||notice==="WiFi 连接失败，请在设置中重试"))notice="正在连接 WiFi…";
   else if(s.network==="failed"&&(!notice||notice==="正在连接 WiFi…"))notice="WiFi 连接失败，请在设置中重试";
  }
  if(requestedQuality&&s.quality===requestedQuality){requestedQuality="";showToast("已保存"+qualityName(s.quality)+" · 下次播放生效");}
  // The last command and error survive repeated status polls and app reopen.
  // Keep discovery failures inline, but allow new playback errors on the same revision.
  var discovery=s.kind==="wifi-scan"||s.kind==="scan"||s.kind==="scan-headphones";
  var phoneReceipt=s.kind==="wifi-connect"||s.kind==="wifi-disconnect"||s.kind==="wifi-forget"||s.kind==="select-phone"||s.kind==="connect"||s.kind==="disconnect"||s.kind==="forget-phone"||s.kind==="restore-network";
  if(first||s.revision!==seen)scopedReceipt=(discovery||phoneReceipt)?s.message||"":"";
  var message=s.message&&s.message!=="正在连接音源…"&&s.message!=="正在缓冲"?s.message:"";
  var listResultStale=isListPageKind(s.kind)&&(!listContextMatches(s.kind)||pageLoadAbandoned);
  if(listResultStale){if(notice===s.message)notice="";message="";}
   if(wifiConnecting&&message==="请求未完成，请检查网络后重试")message="正在连接 WiFi…";
  if(message===scopedReceipt&&(discovery||!phonePanel||first||(s.revision===seen&&notice!==scopedReceipt)))message="";
  if(message)notice=message;else if(notice===backendNotice)notice="";backendNotice=message;
  syncLyrics();
  updateActiveLyric();
  // Handoffs can finish without a new revision (including an already selected
  // output). Wait for the actual idle state, not only the job receipt.
  if(audioScanPending){
   if(page!=="headphones"){audioScanPending=false;scanState="idle";}
   else if(!s.busy&&!pending){
    if(s.message){audioScanPending=false;scanState="error";scanError=s.message;}
    else if(s.audioOutput==="wired"||s.audioOutput==="balanced")startHeadphoneScan();
   }
  }
  if(requestedOutput&&!s.busy&&!pending){if(!s.message&&s.audioOutput===requestedOutput)outputFeedback(requestedOutput);requestedOutput="";}
  if(!s.busy&&!pending)pageLoadAbandoned=false;
  if(s.revision===seen)return;
  seen=s.revision;var k=s.kind,r=s.result||"";if(!s.message)notice="";
  if(pageLoadKind&&(k===pageLoadKind||(!s.busy&&!pending)))clearPageLoad();
  // The local service only retains its latest foreground reply. A newer
  // command can supersede the daily result between status polls.
  if(dailyRequest>=0&&k!=="daily"&&!s.busy&&!pending){
   dailyRequest=-1;if(!notice)notice="未收到每日推荐，请重试";
  }
  if(k===phoneJob)phoneJob="";
  else if(phoneJob&&!s.busy&&!pending){
   // The service exposes only its most recent completion. A superseding
   // command must neither trigger a stale selection nor leave retry locked.
   if(phoneJob==="wifi-scan")phoneScanError="未收到 WiFi 扫描结果，请重试";
   else if(phoneJob==="scan")phoneScanError="未收到手机搜索结果，请重试";
   phoneJob="";phoneTarget="";networkReturnPending=false;
  }
  if(s.message&&(k==="wifi-connect"||k==="select-phone"||k==="connect")){
   phoneTarget="";accountAfterConnect=false;networkReturnPending=false;return;
  }
  if(k==="wifi-forget"){
   if(!s.message&&!s.phone&&s.network!=="connected"){
    rows=[];notice="";showToast("已忘记此网络");
   }else if(!s.message)notice="正在核对网络状态，请稍后再试";
  }
  else if(k==="forget-phone"){
   if(!s.message&&!s.phone&&!s.autoConnect&&!s.panOwned&&s.network!=="connected"){
    rows=[];notice="";showToast("已忽略此热点");
   }else if(!s.message)notice="正在核对热点状态，请稍后再试";
  }
  else if(k==="account")consumeAccount(s,r);
  else if(k==="daily")acceptDaily(r,!!s.message);
  else if(k==="search"||k==="album-search"||k==="favorites"||k==="playlists"||k==="albums"||k==="playlist"||k==="album"){if(k===listing && (page==="list"||page==="search"))parseRows(r);}
  else if(k==="cached"||k==="clear-cache"||k==="delete-cache"){
   applyCacheResult(k,r);
  }
  else if(k==="login"){loginPolling=page==="login"&&s.qrSize>0;loginState=801;}
  else if(k==="verify"){loginPolling=page==="login"&&s.qrSize>0;loginState=8821;}
  else if(k==="login-poll") {var c=Number(r.trim().split("\t")[1]);loginState=c;if(c===803){account="";accountRetries=0;loginPolling=false;if(page==="login")back();action("account");}else if(c===800){loginPolling=false;notice="二维码已过期，请重新获取";}else if(c===8821){loginPolling=false;notice="需要安全验证，请点下方继续";}}
  else if(k==="logout"&&!s.message){account="";loginState=0;accountAfterConnect=false;notice="已退出账号";}
  else if(k==="wifi-scan"&&pickingPhone){phoneScanError=s.message||"";rows=phoneScanError?[]:parseWifi(r);}
  else if(k==="scan"&&pickingPhone){phoneScanError=s.message||"";rows=phoneScanError?[]:parseDevices(r,"");}
  else if(k==="scan-headphones"&&page==="headphones"){rows=parseDevices(r,s.phone||"");scanState=s.message?"error":"done";scanError=s.message||"";}
  else if(k==="select-phone")finishPhoneSelection(s);
  else if(k==="select-headphone"&&!s.message&&page==="headphones"){back();if(page!=="audio-output")go("audio-output","音频输出");chooseOutput("pan-bluetooth");}
  if(page==="login")qr.requestPaint();
 }
 property int pollEpoch:0
 property bool resyncStatus:true
 function resetPoll(){pollEpoch++;polling=false;resyncStatus=true;deferredSession=null;}
 function poll(){if(!polling&&visible&&api&&!closing)requestStatus();}
 function hasQueueCursor(s){
  return typeof s.queueRevision==="number"&&s.queueRevision>=0&&s.queueRevision<=4294967295&&
         Math.floor(s.queueRevision)===s.queueRevision&&Array.isArray(s.queue)&&s.queue.length===s.queueCount&&s.queueCount<=20;
 }
 // The client owns the acknowledged snapshot. Never carry a song over a
 // missing queue edit, a lost reply, a conflicting identity or a reopen.
 function hydrateQueue(state,base,pulse){
  if(state.queueRevision===undefined)return state.pulseSong===undefined&&!pulse;
  if(state.queue===undefined){
   if(pulse&&state.queueRevision===base.queueRevision)state.queue=base.queue;
   else if(state.queueCount===0)state.queue=[];
   else return false;
  }
  if(!hasQueueCursor(state))return false;
  if(state.pulseSong===undefined)return !pulse||!state.active||!!(state.player&&state.player.song)||state.queueCount===0;
  if(!pulse||!state.player||typeof state.pulseSong!=="string")return false;
  var slot=state.player.index,track=state.queue[slot];
  if(!state.queueCount)return state.pulseSong==="";
  if(typeof slot!=="number"||!track||!state.pulseSong||String(track.id)!==state.pulseSong)return false;
  state.player.song=track;
  return true;
 }
 function requestStatus(){
  // During a drag the newest complete snapshot may not have reached
  // consume() yet. Hydrate every reply before replacing that snapshot.
  var epoch=pollEpoch,base=deferredSession||sessionData;
  var delta=!firstStatus&&!resyncStatus&&base.statusDelta===1;
  var pulse=delta&&hasQueueCursor(base);
  var route=pulse?"pulse/"+base.revision+"/"+base.lyricRevision+"/"+base.queueRevision:
            delta?"status/"+base.revision+"/"+base.lyricRevision:"status";
  polling=true;
  request("GET",route,null,function(code,text){
   if(epoch!==pollEpoch)return;
   polling=false;
   if(!visible)return;
   resyncStatus=true;
   if(code!==200){if(!pending)notice="连接暂时中断，正在重试";return;}
   try{
    var state=JSON.parse(text);
    if(!hydrateQueue(state,base,pulse)){notice="状态读取失败";return;}
    if(delta&&state.statusDelta===1){
     if(state.result===undefined&&state.revision===base.revision)state.result=base.result;
     if(state.lyrics===undefined&&state.lyricRevision===base.lyricRevision){
      state.lyrics=base.lyrics;state.lyricCues=base.lyricCues;
     }
    }
    if(state.lyricCues&&state.lyricCues!==base.lyricCues&&!validLyricCues(state.lyrics,state.lyricCues))state.lyricCues=null;
    if((delta||state.statusDelta===1)&&
       (typeof state.revision!=="number"||typeof state.lyricRevision!=="number"||
        typeof state.result!=="string"||typeof state.lyrics!=="string")){
     notice="状态读取失败";return;
    }
    if(notice==="连接暂时中断，正在重试"||notice==="状态读取失败")notice="";
    resyncStatus=false;
    if(firstStatus)consume(state);else receive(state);
   }catch(e){resyncStatus=true;notice="状态读取失败";}
  });
 }
 function login(){go("login","登录网易云");loginState=0;loginPolling=false;action("login");}
 function icon(c,name,w,h,color){c.reset();c.strokeStyle=color;c.fillStyle=color;c.lineWidth=2;c.lineCap="round";c.lineJoin="round";c.translate(w/2,h/2);c.scale(Math.min(w,h)/32,Math.min(w,h)/32);c.beginPath();
  if(name==="back"){c.moveTo(5,-9);c.lineTo(-5,0);c.lineTo(5,9);c.stroke();}
  else if(name==="more"){for(var dot=-1;dot<=1;dot++){c.beginPath();c.arc(dot*8,0,1.8,0,Math.PI*2);c.fill();}}
  else if(name==="info"){c.arc(0,0,12,0,Math.PI*2);c.stroke();c.fillRect(-1,-7,2,2);c.fillRect(-1,-2,2,9);}
  else if(name==="trash"){c.moveTo(-11,-8);c.lineTo(11,-8);c.moveTo(-4,-8);c.lineTo(-4,-11);c.lineTo(4,-11);c.lineTo(4,-8);c.moveTo(-8,-5);c.lineTo(-7,10);c.lineTo(7,10);c.lineTo(8,-5);c.moveTo(-3,-3);c.lineTo(-3,6);c.moveTo(3,-3);c.lineTo(3,6);c.stroke();}
  else if(name==="tick"){c.moveTo(-8,0);c.lineTo(-2,6);c.lineTo(9,-6);c.stroke();}
  else if(name==="download"){c.moveTo(0,-11);c.lineTo(0,4);c.moveTo(-6,-1);c.lineTo(0,5);c.lineTo(6,-1);c.moveTo(-10,6);c.lineTo(-10,11);c.lineTo(10,11);c.lineTo(10,6);c.stroke();}
  else if(name==="chevron"){c.moveTo(-3,-6);c.lineTo(3,0);c.lineTo(-3,6);c.stroke();}
  else if(name==="down"){c.moveTo(-9,-4);c.lineTo(0,5);c.lineTo(9,-4);c.stroke();}
  else if(name==="play"){c.moveTo(-5,-10);c.lineTo(10,0);c.lineTo(-5,10);c.closePath();c.fill();}
  else if(name==="pause"){c.fillRect(-8,-9,5,18);c.fillRect(3,-9,5,18);}
  else if(name==="next"||name==="previous"){if(name==="previous")c.scale(-1,1);c.moveTo(-9,-9);c.lineTo(4,0);c.lineTo(-9,9);c.closePath();c.fill();c.fillRect(6,-9,3,18);}
  else if(name==="search"){c.arc(-2,-2,8,0,Math.PI*2);c.moveTo(4,4);c.lineTo(11,11);c.stroke();}
  else if(name==="music"){c.moveTo(-4,7);c.lineTo(-4,-9);c.lineTo(9,-11);c.lineTo(9,5);c.stroke();c.beginPath();c.ellipse(-11,4,7,6);c.fill();c.beginPath();c.ellipse(2,2,7,6);c.fill();}
  else if(name==="heart"){c.moveTo(0,10);c.bezierCurveTo(-24,-5,-7,-17,0,-6);c.bezierCurveTo(7,-17,24,-5,0,10);c.stroke();}
  else if(name==="library"){c.strokeRect(-10,-10,7,20);c.strokeRect(1,-10,7,20);}
  else if(name==="daily"){
   c.strokeRect(-11,-9,22,21);c.moveTo(-11,-3);c.lineTo(11,-3);
   c.moveTo(-6,-12);c.lineTo(-6,-6);c.moveTo(6,-12);c.lineTo(6,-6);c.stroke();
   c.beginPath();c.moveTo(-2,0);c.lineTo(5,4);c.lineTo(-2,8);c.closePath();c.fill();
  }
  else if(name==="settings"){c.arc(0,0,9,0,Math.PI*2);c.stroke();c.beginPath();c.arc(0,0,3,0,Math.PI*2);c.stroke();for(var i=0;i<8;i++){c.rotate(Math.PI/4);c.fillRect(-1,-13,2,5);}}
  else if(name==="queue"){for(var j=0;j<3;j++){c.fillRect(-11,-8+j*8,3,2);c.fillRect(-4,-8+j*8,15,2);}}
  else if(name==="sequence"){c.moveTo(-12,-7);c.lineTo(6,-7);c.moveTo(2,-11);c.lineTo(7,-7);c.lineTo(2,-3);c.moveTo(-12,0);c.lineTo(0,0);c.moveTo(-12,7);c.lineTo(0,7);c.stroke();}
  else if(name==="repeat"){c.moveTo(-12,-5);c.lineTo(8,-5);c.moveTo(4,-9);c.lineTo(9,-5);c.lineTo(4,-1);c.moveTo(12,5);c.lineTo(-8,5);c.moveTo(-4,1);c.lineTo(-9,5);c.lineTo(-4,9);c.stroke();}
  else if(name==="shuffle"){c.moveTo(-12,-7);c.lineTo(-3,-7);c.lineTo(4,7);c.lineTo(11,7);c.moveTo(7,3);c.lineTo(12,7);c.lineTo(7,11);c.moveTo(-12,7);c.lineTo(-3,7);c.lineTo(4,-7);c.lineTo(11,-7);c.moveTo(7,-11);c.lineTo(12,-7);c.lineTo(7,-3);c.stroke();}
  else if(name==="analysis"){for(var u=0;u<5;u++){var amp=[4,8,12,6,9][u];c.moveTo(u*5-10,-amp);c.lineTo(u*5-10,amp);}c.stroke();}
  else if(name==="lyrics"){c.moveTo(-11,-10);c.lineTo(11,-10);c.lineTo(11,7);c.lineTo(-2,7);c.lineTo(-7,12);c.lineTo(-7,7);c.lineTo(-11,7);c.closePath();c.stroke();c.beginPath();c.moveTo(-6,-4);c.lineTo(6,-4);c.moveTo(-6,1);c.lineTo(3,1);c.stroke();}
  else if(name==="coverflow"){c.strokeRect(-5,-10,10,20);c.moveTo(-8,-7);c.lineTo(-13,-4);c.lineTo(-13,7);c.lineTo(-8,10);c.moveTo(8,-7);c.lineTo(13,-4);c.lineTo(13,7);c.lineTo(8,10);c.stroke();}
  else if(name==="close"){c.moveTo(-7,-7);c.lineTo(7,7);c.moveTo(7,-7);c.lineTo(-7,7);c.stroke();}
  else if(name==="user"){c.arc(0,-6,5,0,Math.PI*2);c.stroke();c.beginPath();c.arc(0,13,10,Math.PI,Math.PI*2);c.stroke();}
  else if(name==="bluetooth"){c.moveTo(-7,-7);c.lineTo(7,7);c.lineTo(0,13);c.lineTo(0,-13);c.lineTo(7,-7);c.lineTo(-7,7);c.stroke();}
 else if(name==="wifi"){c.beginPath();c.arc(0,10,2.5,0,Math.PI*2);c.fill();c.beginPath();c.arc(0,10,8,Math.PI*1.25,Math.PI*1.75);c.stroke();c.beginPath();c.arc(0,10,14,Math.PI*1.25,Math.PI*1.75);c.stroke();}
  else if(name==="volume"){c.moveTo(-10,-4);c.lineTo(-5,-4);c.lineTo(1,-10);c.lineTo(1,10);c.lineTo(-5,4);c.lineTo(-10,4);c.closePath();c.stroke();c.beginPath();c.arc(1,0,9,-0.8,0.8);c.stroke();}
  else if(name==="effects"){c.moveTo(-12,-8);c.lineTo(12,-8);c.moveTo(-12,0);c.lineTo(12,0);c.moveTo(-12,8);c.lineTo(12,8);c.stroke();c.beginPath();c.arc(-5,-8,2.4,0,Math.PI*2);c.stroke();c.beginPath();c.arc(4,0,2.4,0,Math.PI*2);c.stroke();c.beginPath();c.arc(-2,8,2.4,0,Math.PI*2);c.stroke();}
 }
 Component {id: glyph;Canvas {id:glyphCanvas;property string name: parent.symbol||"music";property color ink: parent.ink||app.primary;onNameChanged:requestPaint();onInkChanged:requestPaint();onVisibleChanged:if(visible)requestPaint();onPaint:{var c=app.paintContext(glyphCanvas);if(c)app.icon(c,name,width,height,ink);}}}
 Component {id:frostTexture
  Canvas {id:frostCanvas;anchors.fill:parent
   onPaint:{var c=app.paintContext(frostCanvas);if(!c)return;c.reset();var seed=19088743;var w=width,h=height;for(var i=0;i<Math.floor(w*h/32);i++){seed=(seed*1664525+1013904223)>>>0;var x=(seed>>>16)%w;seed=(seed*1664525+1013904223)>>>0;var y=(seed>>>16)%h;var dark=(seed&1)===0;var a=0.012+((seed>>>8)%4)*0.008;c.fillStyle=dark?"rgba(24,25,30,"+a+")":"rgba(255,255,255,"+a+")";c.fillRect(x,y,1,1);}}
   onVisibleChanged:if(visible)requestPaint()
   onWidthChanged:requestPaint();onHeightChanged:requestPaint()
  }
 }

 Item {anchors.fill:parent;clip:true
  Rectangle {anchors.fill:parent;color:mediaPage?app.playerBase:app.baseInk}
  Image {id:atmosphere;objectName:"CloudAtmosphere";anchors.fill:parent;source:visible&&(!app.mediaPage||!app.playerBoundedArt)?art(backgroundId):"";sourceSize.width:8;sourceSize.height:8;fillMode:Image.PreserveAspectCrop;smooth:true;asynchronous:true;opacity:0.7;onStatusChanged:if(status===Image.Error&&backgroundId===song.id)artDecodeError()}
  Rectangle {anchors.fill:parent;color:mediaPage?"#30191919":"#a015131f"}
  Rectangle {anchors.fill:parent;color:mediaTint;opacity:mediaPage&&!app.playerBoundedArt?0.72:0}
 }
 Item {id:coverPosition;objectName:"CloudCoverPosition";width:480;height:800;visible:mediaPage
  property string heldArt:""
  readonly property bool heldReady:!!heldArt&&heldCover.status===Image.Ready
  readonly property bool artReady:app.visible&&(catalogCover.status===Image.Ready||(!app.coverMode&&heldReady))
  property real reveal:(artReady&&(app.coverMode||albumWashLoader.item!==null))?1:0
  Behavior on reveal {NumberAnimation {duration:160;easing.type:Easing.OutCubic}}
 // Keep lyric dimming on the artwork and its tint, not on the whole player.
 readonly property real jacketOpacity:app.page==="lyrics"?1-0.12*app.lyricReveal:1
 // Let the retired viewport drain before fetching the new cover. The
 // current playback status, not an old click, owns the one decoded image.
 Image {id:catalogCover;objectName:"CloudCatalogCover";width:480;height:480
  // Move the single live jacket into the full-screen view. Its URL, health
  // polling and decode dimensions stay unchanged during a long press.
  parent:app.coverMode?fullJacketSlot:coverPosition
  z:-1 // Reparenting back must keep the wash above the image.
  // Do not reveal the jacket until the lower wash layer is also ready. In
  // cover mode the wash is intentionally inactive, so only the image state
  // controls the full-screen view.
  opacity:app.coverMode?(status===Image.Ready?1:0):coverPosition.reveal*coverPosition.jacketOpacity
  x:app.coverMode?0:34*(1-playerReveal);y:app.coverMode?0:capsuleOriginY*(1-playerReveal)
  transformOrigin:Item.TopLeft;scale:app.coverMode?1:52/480+(1-52/480)*playerReveal
  visible:app.playerBoundedArt&&!app.analysisOpen
  asynchronous:true;cache:false;fillMode:Image.PreserveAspectCrop
  // A temporary visibility edge during reparenting must not reload the file.
  // A catalog list can make boundedArtwork true while a network song is
  // playing; the active song must still show its own cover in that state.
  readonly property string targetArt:app.visible&&app.mediaPage&&app.playerBoundedArt&&!app.analysisOpen&&
       app.song.id?app.art(app.song.id):""
  property int pressure:2
  property int decodePixels:0
  property int generation:0
  property bool checking:false
  function checkHealth(){
   if(!targetArt||checking||!app.api)return;
   var token=generation;checking=true;
   app.request("GET","analysis-health",null,function(code,text){
    if(token!==generation)return;
    checking=false;
    var budget=app.coverBudget(code,text);
    if(!budget){pressure=2;return;}
    // Never resize a decoded jacket on every pressure transition. Restart
    // with a smaller image only after the previous one has been released.
    if(pressure===2||!decodePixels)decodePixels=budget.playerPixels;
    else if(!budget.modern)decodePixels=budget.playerPixels;
    pressure=budget.level;
   });
  }
  onTargetArtChanged:{generation++;checking=false;pressure=2;decodePixels=0;if(targetArt)coverDelay.restart();else coverDelay.stop();}
  Timer {id:coverDelay;interval:120;onTriggered:catalogCover.checkHealth()}
  Timer {interval:1400;running:!!catalogCover.targetArt;repeat:true;onTriggered:catalogCover.checkHealth()}
  sourceSize:Qt.size(decodePixels||(app.localMedia?720:360),decodePixels||(app.localMedia?720:360))
  source:targetArt
  onStatusChanged:{if(status===Image.Error&&targetArt)app.artDecodeError();if(status===Image.Ready&&source)coverPosition.heldArt=source}
 }
 // While the next track's cover is downloading, keep the last ready cover
 // (and its GPU wash) on screen. This is only a small 240/360px fallback.
 Image {id:heldCover;objectName:"CloudHeldCover";width:480;height:480
  x:catalogCover.x;y:catalogCover.y;z:-2
  transformOrigin:Item.TopLeft;scale:catalogCover.scale
  visible:app.playerBoundedArt&&!app.analysisOpen&&!app.coverMode&&!!coverPosition.heldArt&&catalogCover.status!==Image.Ready
  opacity:coverPosition.reveal*coverPosition.jacketOpacity
  cache:false;asynchronous:true;fillMode:Image.PreserveAspectCrop
  source:coverPosition.heldArt
  sourceSize.width:app.localMedia?360:240;sourceSize.height:app.localMedia?360:240
 }
 // The pressure-checked cover is the live image; a small held copy keeps the
 // previous cover visible while the next one downloads. Its 8x8 GPU texture
 // feeds the bottom fade and chromatic backdrop without a full-size Canvas or
 // CPU pixel readback.
 Loader {id:albumWashLoader;objectName:"CloudAlbumWash";active:!app.coverMode&&app.mediaPage&&catalogCover.visible&&coverPosition.artReady
  opacity:coverPosition.reveal
  x:catalogCover.x;y:catalogCover.y+240*catalogCover.scale
  // Extend 40px past the screen so the lyrics page's -24px cover shift
  // cannot expose the base background at the bottom.
  width:480;height:600;scale:catalogCover.scale;transformOrigin:Item.TopLeft
  sourceComponent:Component {
   Item {id:albumWash
    property bool useShader:Qt.platform.os==="linux"
    ShaderEffectSource {id:albumTexture;objectName:"CloudAlbumPalette";visible:!albumWash.useShader
     opacity:albumWash.useShader?1:coverPosition.jacketOpacity
     y:180;width:480;height:360;sourceItem:catalogCover.status===Image.Ready?catalogCover:heldCover;textureSize:Qt.size(8,8);smooth:true;live:true
     sourceRect:albumWash.useShader?Qt.rect(0,0,480,480):Qt.rect(0,479,480,1)
    }
    Loader {anchors.fill:parent;active:albumWash.useShader
     sourceComponent:Component {
      ShaderEffect {id:albumShader;objectName:"CloudAlbumShader"
       property variant albumTex:albumTexture
       onStatusChanged:if(status===ShaderEffect.Error)shaderFallback.restart()
       Timer {id:shaderFallback;interval:1;onTriggered:albumWash.useShader=false}
       Timer {running:true;interval:1000;onTriggered:if(albumShader.status!==ShaderEffect.Compiled)albumWash.useShader=false}
       fragmentShader:
        "varying highp vec2 qt_TexCoord0; uniform lowp float qt_Opacity; uniform sampler2D albumTex;"+
        "mediump vec4 sampleTint(mediump vec2 p){"+
        " mediump vec3 c=texture2D(albumTex,p).rgb;"+
        " mediump float hi=max(max(c.r,c.g),c.b), lo=min(min(c.r,c.g),c.b);"+
        " return vec4(c,1.0)*step(0.137,hi-lo)*step(0.216,hi);"+
        "}"+
        "void main(){"+
        " mediump vec2 p=qt_TexCoord0;"+
        " mediump vec4 s=sampleTint(vec2(.25,.25))+sampleTint(vec2(.75,.25))"+
        "  +sampleTint(vec2(.50,.50))+sampleTint(vec2(.25,.75))+sampleTint(vec2(.75,.75));"+
        " mediump vec3 tint=s.a>0.0?s.rgb*(.8/s.a):vec3(.2706);"+
        " mediump vec3 bg=texture2D(albumTex,vec2(.2+.6*p.x,.375+.675*p.y)).rgb;"+
        " bg=mix(mix(vec3(.1255),bg,.7),vec3(.098),.188);"+
        " lowp float t=clamp((p.y*600.0)/240.0,0.0,1.0);"+
        " lowp float a=(t*t*(3.0-2.0*t))*qt_Opacity;"+
        " gl_FragColor=vec4(mix(bg,tint,.72)*a,a);"+
        "}"
      }
     }
    }
    Rectangle {objectName:"CloudAlbumShade";anchors.fill:parent;visible:!albumWash.useShader
     gradient:Gradient {
      GradientStop {position:0;color:"transparent"}
      GradientStop {position:1/3;color:"#a0000000"}
      GradientStop {position:1;color:"#a0000000"}
     }
    }
   }
  }
 }
 Loader {active:app.visible&&!app.playerBoundedArt;sourceComponent:Component {
 Canvas {id:coverFade;objectName:"CloudCoverFade";x:34*(1-playerReveal);y:capsuleOriginY*(1-playerReveal);width:480;height:480;visible:mediaPage
  opacity:coverPosition.jacketOpacity
  transformOrigin:Item.TopLeft;scale:52/480+(1-52/480)*playerReveal
  // Retain the previous cover until the next Canvas image is loaded.
  property string artwork:art(song.id)
  property string displayedArtwork:""
  property string sampledArtwork:""
  function refreshCover(){if(!app.canvasAttached(coverFade))return;if(!artwork){requestPaint();return;}if(isImageLoaded(artwork)){if(displayedArtwork&&displayedArtwork!==artwork)unloadImage(displayedArtwork);displayedArtwork=artwork;requestPaint();return;}if(!isImageLoading(artwork))loadImage(artwork);}
  onArtworkChanged:refreshCover()
  onAvailableChanged:if(available)refreshCover()
  onVisibleChanged:if(visible)refreshCover()
  onImageLoaded:{if(app.canvasAttached(coverFade)){if(artwork&&isImageLoaded(artwork)){if(displayedArtwork&&displayedArtwork!==artwork)unloadImage(displayedArtwork);displayedArtwork=artwork;}else if(artwork&&isImageError(artwork))artDecodeError();requestPaint();}}
  onPaint:{var c=app.paintContext(coverFade);if(!c)return;c.reset();c.clearRect(0,0,width,height);var shown=(artwork&&isImageLoaded(artwork))?artwork:displayedArtwork;if(!shown||!isImageLoaded(shown))return;
   // Sample only when the album changes, never during a drag or playback tick.
   // A dominant chromatic cluster avoids turning red portrait covers into grey.
   if(sampledArtwork!==shown){c.drawImage(shown,0,0,16,16);app.mediaTint=app.chromaticTint(c.getImageData(0,0,16,16).data)||"#454545";sampledArtwork=shown;}
   c.clearRect(0,0,width,height);c.drawImage(shown,0,0,480,480);
   c.globalCompositeOperation="destination-in";var fade=c.createLinearGradient(0,240,0,480);fade.addColorStop(0,"white");fade.addColorStop(0.25,"rgba(255,255,255,0.86)");fade.addColorStop(0.55,"rgba(255,255,255,0.48)");fade.addColorStop(0.8,"rgba(255,255,255,0.16)");fade.addColorStop(1,"transparent");c.fillStyle=fade;c.fillRect(0,0,width,height);c.globalCompositeOperation="source-over";}
 }
 }}
 }
 function coverBudget(code,text){
  if(code===200&&text&&text.length<160){
   try{
    var state=JSON.parse(text);
    if(!state||state.dark)return null;
    if(state.artPressure===undefined){
     if(state.pressure===0)return {level:0,playerPixels:app.localMedia?720:360,rowPixels:96,spacingMs:68};
     if(state.pressure===1)return {level:1,playerPixels:app.localMedia?720:240,rowPixels:80,spacingMs:120};
    }else if((state.artPressure===0||state.artPressure===1)&&
             (state.playerPixels===160||state.playerPixels===240||state.playerPixels===480)&&
             (state.rowPixels===64||state.rowPixels===80||state.rowPixels===96||state.rowPixels===128)&&
             (state.spacingMs===68||state.spacingMs===120)){
     // Keep the online player at the established 240px budget, but let local
     // files use a 720px ceiling so their player artwork is not reduced to a
     // browsing-sized thumbnail. Never decode beyond 720px here.
     state.playerPixels=app.localMedia?720:(state.artPressure===0?360:240);
     state.rowPixels=state.artPressure===0?96:80;
     state.level=state.artPressure;state.modern=true;return state;
    }
   }catch(e){}
  }
  return null;
 }
 MouseArea {anchors.fill:parent;onClicked:{}}
 // Navigation lives above content; no live blur or full-screen offscreen textures.
 Item {id:nav;visible:!app.waveWide;x:12;y:10;width:456;height:64;z:5
  Loader {objectName:"CloudNavBack";x:0;y:8;width:48;height:48;sourceComponent:glyph;property string symbol:history.length?(fullscreen?"down":"back"):"close";MouseArea {anchors.fill:parent;onClicked:history.length?back():closeApp()}}
  Text {objectName:"CloudNavTitle";font.family:app.uiFont;x:58;y:0;width:258;height:64;verticalAlignment:Text.AlignVCenter;visible:!mediaPage;text:page==="home"?"网易云音乐":pageTitle;color:primary;font.pixelSize:app.titleType;font.bold:true;elide:Text.ElideRight}
  // Always-on frosted status dock at the top right. Tapping it expands the
  // dark frosted volume panel; the old nav output/cache icons were removed.
  Rectangle {id:volumeDock;objectName:"ZX300VolumeDock";x:336;y:14;width:128;height:52;z:6;radius:26;color:"#3d000000";border.width:1;border.color:"#33ffffff";visible:app.visible&&!app.waveWide&&!app.volumeVisible
   Rectangle {anchors.fill:parent;radius:parent.radius;gradient:Gradient {GradientStop {position:0.0;color:"#12ffffff"} GradientStop {position:0.45;color:"#00ffffff"} GradientStop {position:1.0;color:"#00000000"}}}
   Loader {anchors.fill:parent;sourceComponent:frostTexture;active:parent.visible}
   Row {anchors.centerIn:parent;spacing:0
    Item {width:30;height:40
     Loader {objectName:"CloudDockOutput";anchors.centerIn:parent;width:26;height:26;sourceComponent:glyph;property string symbol:sessionData.audioOutput==="sony-bluetooth"||sessionData.audioOutput==="pan-bluetooth"?"bluetooth":"volume";property color ink:primary}
    }
    Item {width:30;height:40
     Loader {objectName:"CloudDockWifi";anchors.centerIn:parent;width:24;height:24;sourceComponent:glyph;property string symbol:"wifi";property color ink:app.networkConnected?accent:secondary}
    }
    Item {width:30;height:40
     Rectangle {anchors.centerIn:parent;width:26;height:26;radius:13;color:"transparent";border.width:2;border.color:"#66ffffff"}
     Canvas {id:dockCacheRing;objectName:"CloudDockCache";anchors.centerIn:parent;width:26;height:26
      property int pct:app.cachePercent
      property bool failed:app.cacheInfo.phase==="failed"
      onPctChanged:requestPaint();onFailedChanged:requestPaint();onVisibleChanged:if(visible)requestPaint()
      onPaint:{var c=app.paintContext(dockCacheRing);if(!c)return;c.reset();c.lineWidth=3;c.lineCap="round";c.strokeStyle=failed?dangerInk:accent;var span=Math.max(0,Math.min(100,pct))*Math.PI*2/100;if(span>0){c.beginPath();c.arc(13,13,11,-Math.PI/2,-Math.PI/2+span);c.stroke();}}
     }
    }
    Item {width:30;height:40
     Item {anchors.centerIn:parent;width:28;height:16
      Rectangle {x:1;y:3;width:20;height:10;radius:2;color:"transparent";border.width:1.5;border.color:app.batteryLevel>=0?primary:secondary}
      Rectangle {x:22;y:6;width:2;height:4;radius:1;color:app.batteryLevel>=0?primary:secondary}
      Rectangle {x:4;y:6;width:Math.max(1,Math.round(14*Math.max(0,Math.min(100,app.batteryLevel>=0?app.batteryLevel:0))/100));height:4;radius:1;color:primary;visible:app.batteryLevel>=0}
     }
    }
   }
   MouseArea {objectName:"CloudVolumeDockHit";anchors.fill:parent;onClicked:app.openVolumeDock()}
  }
 }
 Item {id:content;visible:!mediaPage&&page!=="flow";x:contentInset;y:coverList?76:96;width:480-contentInset*2;height:(coverList?800:(song.id?658:718))-y;clip:true
  SequentialAnimation {id:transition;ParallelAnimation {NumberAnimation {target:content;property:"opacity";from:0.65;to:1;duration:160} NumberAnimation {target:content;property:"x";from:app.contentInset+motion*16;to:app.contentInset;duration:180;easing.type:Easing.OutCubic}}}
  Flickable {id:homeScroll;objectName:"CloudHomeScroll";visible:page==="home";anchors.fill:parent;contentHeight:homeContent.height+16;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000;maximumFlickVelocity:2200
   Column {id:homeContent;width:432;spacing:16
    Item {width:432;height:86
     Text {font.family:app.uiFont;x:4;y:1;text:"音乐资料库";color:primary;font.pixelSize:32;font.bold:true}
     Row {x:6;y:54;spacing:9
      Rectangle {width:7;height:7;radius:4;y:9;color:app.networkConnected?accent:muted}
      Text {width:405;elide:Text.ElideRight;textFormat:Text.PlainText;font.family:app.uiFont;text:app.networkConnected?(app.hotspotName||"WiFi")+" · 已连接":"离线 · 可播放本地下载";color:secondary;font.pixelSize:app.sectionType}
     }
    }
    Row {spacing:12
     Repeater {model:[{name:"喜欢的歌曲",detail:"网易云收藏",symbol:"heart",kind:"favorites"},{name:"本地下载",detail:"网易云下载",symbol:"download",kind:"cached"},{name:"本地音乐",detail:"文件夹扫描",symbol:"music",kind:"local"}]
      Rectangle {width:136;height:162;radius:app.groupRadius;color:tileHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge
       // Concentric grooves echo the album browser without decoding more covers.
       Item {x:16;y:14;width:56;height:56
        Repeater {model:3
         Rectangle {anchors.centerIn:parent;width:56-index*8;height:width;radius:width/2;border.width:1;border.color:menuEdge;color:"transparent"}
        }
        Loader {anchors.centerIn:parent;width:27;height:27;sourceComponent:glyph;property string symbol:modelData.symbol;property color ink:app.accent}
       }
       Text {font.family:app.uiFont;x:14;y:82;width:parent.width-24;text:modelData.name;color:primary;font.pixelSize:22;font.bold:true;elide:Text.ElideRight}
       Text {font.family:app.uiFont;x:14;y:119;width:parent.width-24;text:modelData.detail;color:secondary;font.pixelSize:app.detailType;elide:Text.ElideRight}
       MouseArea {id:tileHit;objectName:modelData.kind==="cached"?"CloudCachedEntry":modelData.kind==="local"?"CloudLocalEntry":"CloudFavoritesEntry";anchors.fill:parent;onClicked:load(modelData.kind,modelData.name)}
      }
     }
    }
    Text {x:18;font.family:app.uiFont;text:"收藏与发现";color:secondary;font.pixelSize:app.sectionType}
    Rectangle {width:432;height:312;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
     Column {width:432
      Repeater {model:[{name:"每日推荐",symbol:"daily",kind:"daily"},{name:"我的歌单",detail:"创建和收藏的歌单",symbol:"library",kind:"playlists"},{name:"收藏的专辑",detail:"网易云收藏",symbol:"music",kind:"albums"},{name:"发现歌曲",detail:"搜索歌曲、歌手与专辑",symbol:"search",kind:"search"}]
       Item {width:432;height:78
        Rectangle {anchors.fill:parent;radius:app.groupRadius;color:homeHit.pressed?menuPressed:"transparent"}
        Loader {x:18;y:25;width:28;height:28;sourceComponent:glyph;property string symbol:modelData.symbol;property color ink:symbol==="daily"?app.accent:app.primary}
        Text {font.family:app.uiFont;x:60;y:11;text:modelData.name;color:primary;font.pixelSize:app.rowType}
        Text {font.family:app.uiFont;x:60;y:43;text:modelData.kind==="daily"?app.dailyHint:modelData.detail;color:secondary;font.pixelSize:app.detailType}
        Loader {x:394;y:29;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
        Rectangle {x:60;y:77;width:354;height:1;color:line;visible:index<3}
        MouseArea {id:homeHit;objectName:modelData.kind==="daily"?"CloudDailyEntry":"";anchors.fill:parent;onClicked:modelData.kind==="daily"?app.openDaily(0):modelData.kind==="search"?chooseTab(1):load(modelData.kind,modelData.name)}
       }
      }
     }
    }
   }
  }
  Item {visible:page==="search";anchors.fill:parent
   Rectangle {width:432;height:58;objectName:"CloudSearchField";radius:app.groupRadius;color:menuSurface;border.color:menuEdge;border.width:1
    Loader {x:12;y:14;width:30;height:30;sourceComponent:glyph;property string symbol:"search"}
    Text {font.family:app.uiFont;x:54;y:12;width:190;textFormat:Text.PlainText;text:searchText.text||(app.searchAlbum?"专辑":"歌曲、歌手");color:searchText.text?primary:secondary;font.pixelSize:23;elide:Text.ElideRight}
    TextInput {font.family:app.uiFont;id:searchText;visible:false;maximumLength:120}
    MouseArea {anchors.fill:parent;onClicked:keyboard=true}
    Rectangle {x:246;y:6;width:84;height:46;radius:13;color:menuEdge
     Text {font.family:app.uiFont;anchors.centerIn:parent;text:app.searchAlbum?"专辑":"歌曲";color:primary;font.pixelSize:20}
     MouseArea {objectName:"CloudSearchMode";anchors.fill:parent;onClicked:app.toggleSearchMode()}
    }
    Rectangle {x:338;y:6;width:88;height:46;radius:13;color:searchHit.pressed?secondary:accent;Text {font.family:app.uiFont;anchors.centerIn:parent;text:"搜索";color:baseInk;font.pixelSize:22} MouseArea {id:searchHit;anchors.fill:parent;onClicked:submitSearch()}}
   }
   Column {visible:rows.length===0&&!sessionData.busy;spacing:14;y:150;width:432
    Loader {anchors.horizontalCenter:parent.horizontalCenter;width:46;height:46;sourceComponent:glyph;property string symbol:"search";property color ink:accent}
    Text {font.family:app.uiFont;width:432;horizontalAlignment:Text.AlignHCenter;text:searchText.text?(app.searchAlbum?"没有找到匹配的专辑":"没有找到匹配的歌曲"):(app.searchAlbum?"搜索专辑":"搜索歌曲或歌手");color:primary;font.pixelSize:app.rowType}
    Text {font.family:app.uiFont;width:432;horizontalAlignment:Text.AlignHCenter;text:app.networkConnected?"轻点上方搜索框输入关键词":app.wifiConnecting?"正在连接 WiFi…":"请在设置中连接 WiFi";color:secondary;font.pixelSize:app.detailType}
   }
  }
  Text {font.family:app.uiFont;visible:page==="list"&&!dailyList&&!sessionData.busy&&rows.length===0&&!notice&&!catalogJob;y:150;width:parent.width;horizontalAlignment:Text.AlignHCenter;lineHeight:1.3;text:listing==="cached"?"暂无本地下载的歌曲\n在网易云下载完成后会保留在这里":listing==="local"?"暂无本地音乐\n把 MP3/FLAC/WAV/AIFF/DSF/DFF 等放入文件夹，或点右上角选择文件夹":"这里还没有内容\n可先搜索歌曲，或登录后查看收藏";color:secondary;font.pixelSize:20;wrapMode:Text.Wrap}
  Column {visible:dailyList&&!rows.length;anchors.horizontalCenter:parent.horizontalCenter;y:148;spacing:20;z:1
   Text {objectName:"CloudDailyStatus";anchors.horizontalCenter:parent.horizontalCenter;font.family:app.uiFont;font.pixelSize:21;color:secondary
    text:dailyRequest>=0?"正在获取今日推荐…":!app.networkConnected||!app.accountSaved||clockNeedsSync?dailyHint:notice?"暂时无法获取每日推荐":"今天暂无推荐歌曲"}
   Rectangle {width:162;height:52;radius:26;anchors.horizontalCenter:parent.horizontalCenter;visible:dailyRequest<0
    color:dailyRetry.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge
    Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:20;color:accent;text:!app.networkConnected?(app.wifiConnecting?"正在连接…":"连接 WiFi"):!app.accountSaved?"登录网易云":"重新获取"}
    MouseArea {id:dailyRetry;objectName:"CloudDailyRetry";anchors.fill:parent;onClicked:app.openDaily(0)}
   }
  }
  Rectangle {
   objectName:"CloudBatchStatus";visible:app.showBatch;x:20;width:440;y:4;height:78;radius:18;color:menuSurface;border.color:menuEdge;border.width:1
   Text {x:18;y:10;width:316;text:app.batchCaption(cacheBatch);textFormat:Text.PlainText;elide:Text.ElideRight;color:primary;font.family:app.uiFont;font.pixelSize:20;font.bold:true}
   Text {x:18;y:40;width:316;text:app.batchSummary(cacheBatch);elide:Text.ElideRight;color:secondary;font.family:app.uiFont;font.pixelSize:16}
   Rectangle {x:18;y:64;width:300;height:6;radius:3;color:menuEdge
    Rectangle {width:parent.width*app.batchProgress(cacheBatch);height:6;radius:3;color:primary}
   }
   Rectangle {x:338;y:16;width:88;height:46;radius:23;color:stopTap.pressed?menuPressed:menuSurface
    Text {anchors.centerIn:parent;color:primary;font.family:app.uiFont;font.pixelSize:18;text:batchRunning?"停止":"收起"}
    MouseArea {id:stopTap;objectName:"CloudBatchStop";anchors.fill:parent;onClicked:app.action(batchRunning?"batch-stop":"batch-hide")}
   }
  }
  ListView {id:results;objectName:"CloudResults";x:0;y:page==="search"?78:app.showBatch?90:0;width:parent.width;height:parent.height-y-(app.selectingCache?106:0);clip:true;visible:page==="list"||page==="search"||(page==="network"||page==="headphones")||page==="queue";model:visible?app.rows.length:0;cacheBuffer:0;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:1800;maximumFlickVelocity:2000;pixelAligned:true
   spacing:page==="network"||page==="headphones"?8:0
   // The model is always usable. Defer covers until this exact catalog has
   // received a healthy reading; a delayed reply must not revive old rows.
   // Keep retiring delegates on the lightweight path. Switching back to
   // regular loaders/image caching during teardown creates transient copies.
   // The native queue is bounded, and queue rows must keep the normal cover
   // path so their artwork is fetched like any other online song list.
   readonly property bool budgetQueue:false
   readonly property bool indexed:!!app.rows.catalog||budgetQueue
   readonly property var emptyRow:({name:"",artist:""})
   // The transport queue is an ordinary array, even for catalog playback.
   // A fresh object invalidates outstanding health requests on each visit.
   readonly property var listBank:!visible?null:budgetQueue?({checking:false}):app.cachedList&&indexed?app.catalogWindow:null
   readonly property var healthBank:app.api?listBank:null
   property int artPressure:2
   property bool healthStalled:false
   property int nextPixels:96
   property int nextDelay:68
   readonly property bool localCovers:app.cachedList||page==="queue"
   readonly property bool coversAllowed:artPressure<2||localCovers
   onListBankChanged:{
    trimRetired.stop();trimPending=false;
    if(listBank)catalogScroll.restart();else coverStep.stop();
   }
   // Collect retired QV4 wrappers outside the gesture and the tap handler.
   // One pass per pressure transition, never one per poll or row.
   Timer {id:trimRetired;interval:65;onTriggered:if(results.listBank&&results.artPressure&&!results.moving&&typeof gc==="function")gc()}
   onMovementEnded:{
    if(listBank){app.requestViewport();coverStep.restart();if(artPressure&&trimPending)trimRetired.restart();}
    trimPending=false;
   }
   property bool trimPending:false
   onHealthBankChanged:{healthStalled=false;artPressure=2;if(localCovers){nextPixels=64;nextDelay=140;}checkCoverHealth();}
   function checkCoverHealth(){
    var bank=healthBank;
    if(!bank||bank.checking||bank.failed)return;
    bank.checking=true;
    app.request("GET","analysis-health",null,function(code,text){
     bank.checking=false;
     if(bank!==results.healthBank||bank.failed)return;
     // A local image transfer can outlast the 850 ms health deadline.
     // Pause admissions on the first timeout without cycling live textures.
     // A second timeout, darkness or explicit high pressure unloads them.
     if(code===0&&!results.healthStalled&&results.coversAllowed&&!results.localCovers){
      results.healthStalled=true;coverStep.stop();return;
     }
     var stalled=results.healthStalled;
     results.healthStalled=false;
     var budget=app.coverBudget(code,text);
     if((budget?budget.level:2)>results.artPressure){
      if(results.moving)results.trimPending=true;else trimRetired.restart();
     }
     if(budget){results.nextPixels=budget.rowPixels;results.nextDelay=budget.spacingMs;}
     results.artPressure=budget?budget.level:2;
     if(stalled&&budget)coverStep.restart();
    });
   }
   Timer {interval:1100;running:!!results.healthBank;repeat:true;onTriggered:results.checkCoverHealth()}
   // Schedule one visible image at a time, without retaining delegates.
   // The first timer tick follows the text layout. Do no work while moving.
   Timer {id:coverStep;interval:results.nextDelay;onTriggered:results.loadNextCover()}
   function loadNextCover(){
    if(!listBank||!coversAllowed||healthStalled||moving)return;
    var first=null;
    for(var i=0;i<cachedSlots.count;i++){
     var slot=cachedSlots.itemAt(i),d=slot&&slot.item;
     if(!d||!slot.visible)continue;
     if(d.artLoading)return;
     if(d.wantedCover&&!d.admittedCover&&(!first||d.index<first.index))first=d;
    }
    // A synchronous hit may skip Image.Loading. In that case there is no
    // status edge to advance the queue, so arm one follow-up tick as well.
    if(first){
     // Changing sourceSize on a live image would decode every visible
     // row together. Apply the budget only when admitting a new cover.
     first.coverPixels=nextPixels;
     first.admittedCover=first.wantedCover;coverStep.start();
    }
   }
   Component {id:compactBadge
    Rectangle {property var design:parent.badgeStyle
     color:"#70292a2f";radius:5;border.width:1;border.color:design.ink
     Text {objectName:parent.parent.objectName+"Text";anchors.centerIn:parent;color:parent.design.ink;text:parent.design.label
      font.family:app.uiFont;font.pixelSize:14;font.bold:true;textFormat:Text.PlainText}
    }
   }
   // Qt otherwise retains item zero even after jumping to the last row.
   onCountChanged:if(app.cachedList&&count>0)currentIndex=-1
   onContentYChanged:if(listBank&&!catalogScroll.running)catalogScroll.start()
   onOriginYChanged:if(listBank&&!catalogScroll.running)catalogScroll.start()
   onHeightChanged:if(listBank&&!catalogScroll.running)catalogScroll.start()
   header:Item {width:results.width;height:page==="headphones"?166:page==="network"?124:app.coverList?54:0;visible:height>0&&(!app.dailyList||app.rows.length>0)
    Text {visible:page!=="headphones"&&page!=="network";font.family:app.uiFont;x:24;y:13;width:app.cachedList||app.batchList?180:310;elide:Text.ElideRight
     text:app.selectingCache?"已选 "+selectedCacheIds.length+" 首":app.cachedList?"离线 · "+(total||rows.length)+" 首":app.localList?(app.localLoading?"正在加载本地音乐…":(app.localAlbumOpen?("专辑 · "+app.localAlbumName+" · "+(total||rows.length)+" 首"):("本地 · "+(total||rows.length)+" 张专辑"))):app.playlistList?"我的与收藏的歌单":(app.albumList||(page==="search"&&listing==="album-search"))?((total||rows.length)+" 张专辑"):app.dailyList&&total>app.listPageSize?(offset+1)+"–"+(offset+rows.length)+" / "+total+" 首":(app.batchList?total||rows.length:rows.length)+" 首歌曲";color:secondary;font.pixelSize:18}
    Rectangle {x:198;y:2;width:140;height:44;radius:22;visible:app.dailyList
     color:dailyPlay.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
     Loader {x:14;y:11;width:22;height:22;active:parent.visible;sourceComponent:glyph;property string symbol:"play";property color ink:app.accent}
     Text {anchors.centerIn:parent;anchors.horizontalCenterOffset:12;font.family:app.uiFont;font.pixelSize:18;color:primary;text:total>app.listPageSize?"播放本页":"播放全部"}
     MouseArea {id:dailyPlay;objectName:"CloudDailyPlay";anchors.fill:parent;enabled:dailyRequest<0&&!sessionData.busy;onClicked:app.playAt(0)}
    }
    Rectangle {
     x:app.selectingCache?358:app.batchList?198:238;y:2;width:app.batchList?140:100;height:44;radius:22
     visible:(app.cachedList||app.batchList)&&rows.length>0
     color:manageTap.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
     Loader {visible:app.batchList;x:14;y:11;width:22;height:22;sourceComponent:glyph;property string symbol:"download";property color ink:primary}
     Text {font.family:app.uiFont;anchors.centerIn:parent;anchors.horizontalCenterOffset:app.batchList?12:0;color:primary;font.pixelSize:18
      text:app.batchList?(batchRunning?"缓存中":"缓存全部"):app.selectingCache?"取消":"多选"}
     MouseArea {id:manageTap;objectName:"CloudCacheManage";anchors.fill:parent;enabled:!app.batchList||!app.batchRunning
      onClicked:{
       if(app.batchList)app.offerBatch(listing==="favorites"?"":playlistId,pageTitle,total);
       else if(app.selectingCache)app.exitCacheSelection();
       else if(app.batchRunning)notice="请先停止批量缓存再删除";
       else app.selectingCache=true;
      }
     }
    }
    Column {visible:page==="network";x:18;width:396;spacing:10
     Text {objectName:"CloudPhoneScanTitle";width:396;font.family:app.uiFont;font.pixelSize:24;color:primary;elide:Text.ElideRight
      text:app.phoneJob==="wifi-scan"?"正在扫描 WiFi…":app.phoneScanError?"WiFi 扫描未完成":
           app.phoneJob==="wifi-connect"?"正在连接 WiFi…":
           app.joiningPhone||app.networkConnected?app.hotspotState:rows.length?"附近的 WiFi":"未发现 WiFi"}
     Text {objectName:"CloudPhoneScanHint";width:396;font.family:app.uiFont;font.pixelSize:17;color:secondary;wrapMode:Text.Wrap;textFormat:Text.PlainText;maximumLineCount:3;elide:Text.ElideRight
      text:app.phoneScanError||(app.networkConnected?"已连接 WiFi，返回 WiFi 设置查看详情。":
           app.joiningPhone||app.phoneJob==="wifi-connect"?"请稍候，正在连接 WiFi 网络。":
           sessionData.network==="failed"&&rows.length?"上次连接失败，请检查密码或信号后重试。":
           "选择附近的 WiFi 网络，然后输入密码连接。")}
    }
    Rectangle {visible:app.coverList&&listing!=="playlists"&&listing!=="albums"&&listing!=="local"&&!app.selectingCache&&!catalogJob;x:parent.width-130;y:2;width:108;height:44;radius:22;color:"#18ffffff";Text {font.family:app.uiFont;anchors.centerIn:parent;text:"封面浏览";color:primary;font.pixelSize:18}MouseArea {objectName:"CloudFlowEntry";anchors.fill:parent;onClicked:openFlow()}}
     Rectangle {visible:app.localList;x:parent.width-150;y:2;width:128;height:44;radius:22;color:localFolderHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge;Text {font.family:app.uiFont;anchors.centerIn:parent;text:app.localAlbumOpen?"返回专辑":"选择文件夹";color:primary;font.pixelSize:16}MouseArea {id:localFolderHit;objectName:"CloudLocalFolderEntry";anchors.fill:parent;onClicked:{if(app.localAlbumOpen)app.closeLocalAlbum();else app.openLocalFolder();}}}
    Column {visible:page==="headphones";x:18;width:396;spacing:12
     Text {width:396;font.family:app.uiFont;font.pixelSize:24;color:primary;text:audioScanPending?"正在准备蓝牙…":scanState==="scanning"?"正在搜索耳机…":scanState==="error"?"搜索未完成":rows.length?"附近的设备":"未发现耳机"}
     Text {width:396;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;wrapMode:Text.Wrap;text:scanState==="error"?scanError:"请让耳机进入配对状态，并靠近播放器。搜索通常需 10–15 秒，请只选择你的耳机。";maximumLineCount:3;elide:Text.ElideRight}
     Text {width:396;font.family:app.uiFont;font.pixelSize:17;color:secondary;text:scanBusy?"正在搜索时，WiFi 会暂时断开":"Sony 已配对耳机不会自动导入实验模式"}
    }
   }
   // The firmware's Qt predates ListView.reuseItems. Leave scroll geometry
   // to ListView, but keep at most seven heavy rows on its contentItem.
   // The same absolute row always occupies the same slot while in view.
   delegate:results.indexed?spacer:normalRow
   Component {id:spacer;Item {width:results.width;height:132}}
   Component {id:normalRow;Loader {
    property int rowIndex:index
    width:results.width;height:app.coverList?132:listing==="cached"?112:92
    sourceComponent:app.localAlbumList?localAlbumRow:trackRow
   }}
   // originY is the start of the inline header, not the first track.
   readonly property real rowOrigin:originY+(headerItem?headerItem.height:0)
   readonly property int firstVisible:Math.max(0,Math.floor((contentY-rowOrigin)/132))
   Item {
    parent:results.contentItem;z:1;width:results.width
    Repeater {
     id:cachedSlots;model:results.listBank?Math.min(results.count,7):0
     Loader {
      objectName:"CachedSlot"+index
      readonly property int rowIndex:results.firstVisible+(index+7-results.firstVisible%7)%7
      // Keep overlapping tilted jackets in song order across slot wrap.
      z:rowIndex-results.firstVisible
      width:results.width;height:132;y:results.rowOrigin+rowIndex*132
      visible:rowIndex<results.count&&y+height>results.contentY&&y<results.contentY+results.height
      sourceComponent:trackRow
     }
    }
   }
   Component {id:localAlbumRow
    Rectangle {width:results.width;height:132;color:albumHit.pressed?menuPressed:app.coverList?"#0cffffff":"transparent"
     readonly property int index:parent?parent.rowIndex:-1
     property var rowData:app.rows[index]||({id:"",name:"",artist:"",coverId:"",songCount:0,source:""})
     Item {x:18;y:32;width:68;height:68;rotation:-5
      Rectangle {anchors.fill:parent;radius:5;color:menuSurface}
      Loader {anchors.centerIn:parent;width:28;height:28;sourceComponent:glyph;property string symbol:"music";property color ink:secondary}
      Image {anchors.fill:parent;visible:!!rowData.coverId;source:visible?art(rowData.coverId):"";fillMode:Image.PreserveAspectCrop;asynchronous:true;sourceSize:Qt.size(app.localAlbumPixels,app.localAlbumPixels);cache:false;onStatusChanged:if(status===Image.Error)visible=false}
     }
     Text {font.family:app.uiFont;x:102;y:36;width:300;text:rowData.name||"未命名专辑";textFormat:Text.PlainText;color:primary;font.pixelSize:23;font.bold:true;elide:Text.ElideRight}
     Text {font.family:app.uiFont;x:102;y:72;width:300;text:(rowData.artist||"")+(rowData.songCount?" · "+rowData.songCount+" 首":"")+" · "+String(rowData.source||"");color:secondary;font.pixelSize:app.detailType;textFormat:Text.PlainText;elide:Text.ElideRight}
     Loader {x:444;y:56;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
     Rectangle {x:102;y:parent.height-1;width:parent.width-102;height:1;color:line}
     MouseArea {id:albumHit;objectName:"CloudLocalAlbum"+index;anchors.fill:parent;onClicked:app.openLocalAlbum(index)}
    }
   }
   Component {id:trackRow
   Rectangle {width:results.width;height:parent?parent.height:132;radius:(page==="network"||page==="headphones")?app.groupRadius:0;border.width:(page==="network"||page==="headphones")?1:0;border.color:menuEdge;color:rowHit.pressed?menuPressed:(page==="network"||page==="headphones")?menuSurface:app.coverList?"#0cffffff":"transparent"
    readonly property int index:parent?parent.rowIndex:-1
    property var currentRow:app.rows.catalog?app.peekCatalogRow(index):app.rows[index]
    property var rowData:currentRow||results.emptyRow
    readonly property bool artLoading:rowImage.status===Image.Loading
    readonly property bool inViewport:visible&&parent&&parent.y+height>results.contentY&&parent.y<results.contentY+results.height
    readonly property string wantedCover:!!results.listBank&&results.coversAllowed&&inViewport?app.cachedArt(rowData):""
    property string admittedCover:""
    // Search rows show 56px covers; matching the decoded thumbnail avoids
    // decoding the larger list/queue artwork for every search row.
    property int coverPixels:page==="search"?app.searchThumbnailSize:app.artThumbnailSize
    onWantedCoverChanged:{admittedCover="";if(wantedCover)coverStep.start();}
    onArtLoadingChanged:if(results.listBank&&!artLoading)coverStep.start()
    Item {x:app.coverList?-10:8;y:app.coverList?(index===0?8:-18):17;width:app.coverList?170:56;height:width;rotation:app.coverList?(index%2?-7:5):0
     Rectangle {anchors.fill:parent;radius:page==="network"||page==="headphones"?28:5;color:menuSurface}
     Loader {anchors.centerIn:parent;width:30;height:30;active:!results.indexed;sourceComponent:glyph;property string symbol:page==="network"?"wifi":page==="headphones"?"bluetooth":"music";property color ink:(page==="network"||page==="headphones")?accent:secondary}
     Text {anchors.centerIn:parent;visible:results.indexed&&rowImage.status!==Image.Ready;text:"♪";font.family:app.uiFont;font.pixelSize:26;color:secondary}
     Image {id:rowImage
      objectName:"CloudRowArt"+index;anchors.fill:parent;visible:page!=="network"&&page!=="headphones"
      source:visible&&results.visible&&page!=="network"&&page!=="headphones"&&(!app.cachedList||inViewport)?
        (results.indexed?admittedCover:app.cachedArt(rowData)):""
      fillMode:Image.PreserveAspectCrop;asynchronous:true
      cache:!results.indexed&&(!app.cachedList||app.rows.length<=20)
      sourceSize:Qt.size(app.localList?Math.min(coverPixels,app.localListPixels):coverPixels,app.localList?Math.min(coverPixels,app.localListPixels):coverPixels)
      onStatusChanged:if(status===Image.Error)queueArtRetry(app.coverKey(rowData))
     }
    }
    Text {font.family:app.uiFont;x:app.coverList?230:80;y:app.coverList?38:17;width:app.coverList?(app.cachedList||app.playlistList?174:230):272;text:rowData.name;textFormat:Text.PlainText;color:primary;font.pixelSize:app.coverList?22:23;font.bold:app.coverList||rowData.id===song.id;elide:Text.ElideRight}
    Text {font.family:app.uiFont;x:app.coverList?230:80;y:app.coverList?76:54;width:app.coverList?(app.cachedList||app.playlistList?174:230):272;text:page==="network"?(rowData.id===sessionData.phone?(app.networkConnected?"当前网络":"已保存的网络"):"轻点连接"):((rowData.artist||"")+(app.localList&&rowData.album?" · "+rowData.album:""));color:secondary;font.pixelSize:app.detailType;textFormat:Text.PlainText;elide:Text.ElideRight}
    Loader {objectName:"CloudCachedBadge"+index;visible:listing==="cached"&&!!rowData.id;active:results.indexed||visible;x:app.coverList?230:80;y:app.coverList?102:80;width:88;height:24;sourceComponent:results.indexed?compactBadge:qualityBadge;property var badgeStyle:app.sourceBadgeStyle(rowData.quality||{})}
    Rectangle {visible:page!=="network"&&page!=="headphones";x:app.coverList?172:80;y:parent.height-1;width:parent.width-x;height:1;color:line}
    // A recycled physical slot must never forward a stale press to a new song.
    property int pressedIndex:-1
    property string pressedId:""
    readonly property bool samePress:!results.indexed||(pressedIndex===index&&pressedId===String(rowData.id))
    MouseArea {id:rowHit;objectName:"CloudTrackRow"+index;anchors.fill:parent;enabled:!!rowData.id&&(page==="network"?!app.phoneControlsBusy:page!=="headphones"||(!pending&&!sessionData.busy&&!scanBusy))
     onPressed:{pressedIndex=index;pressedId=String(rowData.id);}
     onClicked:{if(!samePress)return;if(app.cachedList&&app.selectingCache)app.toggleCacheId(rowData.id);else if(page==="network")app.selectWifi(rowData.id);else if(page==="headphones")action("select-headphone",rowData.id);else if(page==="queue")playFlow(index);else playAt(index);}
     onPressAndHold:{if(!samePress)return;if(app.cachedList&&!app.batchRunning){app.selectingCache=true;app.toggleCacheId(rowData.id);}else if(listing!=="playlists"&&listing!=="albums"&&listing!=="album-search"&&page!=="network"&&page!=="headphones"){selectedSong=rowData;modal=true;}}
    }
    MouseArea {
     id:trackTool;objectName:"CloudTrackTool"+index
     x:parent.width-68;y:28;width:64;height:76
     visible:app.cachedList||app.playlistList
     enabled:!!rowData.id&&!app.catalogJob
     property bool chosen:app.selectedCacheIds.indexOf(String(rowData.id))>=0
     onPressed:{pressedIndex=index;pressedId=String(rowData.id);}
     onClicked:{
      if(!samePress)return;
      if(app.playlistList)app.offerBatch(rowData.id,rowData.name,rowData.duration);
      else if(app.selectingCache)app.toggleCacheId(rowData.id);
      else app.requestRemoval(rowData);
     }
     Rectangle {anchors.centerIn:parent;width:app.selectingCache?32:44;height:width;radius:width/2
      color:app.selectingCache&&trackTool.chosen?primary:trackTool.pressed?menuPressed:menuSurface
      border.color:app.selectingCache?secondary:menuEdge;border.width:1
      Text {anchors.centerIn:parent;visible:results.indexed&&(!app.selectingCache||trackTool.chosen)
       font.family:app.uiFont;font.pixelSize:app.selectingCache?20:28;color:app.selectingCache?"#292631":app.primary
       text:app.selectingCache?"✓":"−"}
      Loader {anchors.centerIn:parent;width:24;height:24;active:!results.indexed&&trackTool.visible&&(!app.selectingCache||trackTool.chosen);sourceComponent:glyph
       property string symbol:app.playlistList?"download":app.selectingCache?"tick":"trash"
       property color ink:app.selectingCache?"#292631":app.primary}
     }
    }
   }
   }
   footer:Item {id:resultsFooter;width:results.width;visible:height>0
    property bool paged:(page==="search"||page==="list")&&!app.cachedList&&!app.localList&&total>app.listPageSize
    height:app.coverList?150:(page==="network"||page==="headphones"?80:(paged?200:0))
    property int pageCount:Math.max(1,Math.ceil(total/app.listPageSize))
    property int pageNo:Math.min(pageCount,Math.max(1,Math.floor(offset/app.listPageSize)+1))
    property bool pageBusy:pending||sessionData.busy||scanBusy||dailyRequest>=0
    Text {opacity:scanAgainHit.enabled?1:0.4;font.family:app.uiFont;visible:page==="network"||page==="headphones";anchors.horizontalCenter:parent.horizontalCenter;y:18;text:page==="headphones"?"重新扫描附近耳机":"重新扫描附近 WiFi";color:accent;font.pixelSize:23}
    Row {visible:resultsFooter.paged;anchors.horizontalCenter:parent.horizontalCenter;y:8;spacing:8
     Rectangle {objectName:"CloudPrevPage";width:98;height:44;radius:22;color:prevHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge;opacity:resultsFooter.pageNo>1&&!resultsFooter.pageBusy?1:0.35
      Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:19;color:primary;text:"上一页"}
      MouseArea {id:prevHit;objectName:"CloudPrevPageHit";anchors.fill:parent;enabled:resultsFooter.pageNo>1&&!resultsFooter.pageBusy;onClicked:app.jumpToPage(resultsFooter.pageNo-1)}
     }
     Rectangle {objectName:"CloudPageNumber";width:200;height:44;radius:22;color:pageHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge;opacity:resultsFooter.pageBusy?0.45:1
      Text {x:0;y:4;width:parent.width;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:18;color:primary;text:"第 "+resultsFooter.pageNo+" / "+resultsFooter.pageCount+" 页"}
      Text {x:0;y:25;width:parent.width;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:11;color:secondary;text:"点击修改"}
      MouseArea {id:pageHit;objectName:"CloudPageJump";anchors.fill:parent;enabled:!resultsFooter.pageBusy;onClicked:app.openPageJump(resultsFooter.pageNo)}
     }
     Rectangle {objectName:"CloudNextPage";width:98;height:44;radius:22;color:nextHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge;opacity:resultsFooter.pageNo<resultsFooter.pageCount&&!resultsFooter.pageBusy?1:0.35
      Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:19;color:primary;text:"下一页"}
      MouseArea {id:nextHit;objectName:"CloudNextPageHit";anchors.fill:parent;enabled:resultsFooter.pageNo<resultsFooter.pageCount&&!resultsFooter.pageBusy;onClicked:app.jumpToPage(resultsFooter.pageNo+1)}
     }
    }
    MouseArea {id:scanAgainHit;objectName:"CloudScanAgain";anchors.fill:parent;enabled:page==="network"?!app.phoneControlsBusy:page==="headphones"?(!pending&&!sessionData.busy&&!scanBusy):false;onClicked:{if(page==="headphones")scanHeadphones();else if(page==="network")app.networkAction("scan");}}
   }
  }
  Column {visible:page==="library";width:432;spacing:16
   Rectangle {objectName:"CloudLibraryAccount";width:432;height:106;radius:app.groupRadius;color:libraryAccountHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge
    Rectangle {x:18;y:26;width:54;height:54;radius:27;color:"#209ce5d3"
     Loader {anchors.centerIn:parent;width:31;height:31;sourceComponent:glyph;property string symbol:"user";property color ink:accent}
    }
    Text {font.family:app.uiFont;x:90;y:18;width:292;text:app.accountLabel;textFormat:Text.PlainText;font.pixelSize:25;font.bold:true;color:primary;elide:Text.ElideRight}
    Text {font.family:app.uiFont;x:90;y:60;width:292;text:app.accountHint;color:secondary;font.pixelSize:app.detailType;elide:Text.ElideRight}
    Loader {x:394;y:43;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
    MouseArea {id:libraryAccountHit;anchors.fill:parent;onClicked:app.openSetting("account")}
   }
   Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"资料库"}
   Rectangle {width:432;height:384;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
    Column {width:432
     Repeater {model:["喜欢的歌曲","我的歌单","本地下载","播放队列","收藏的专辑","本地音乐"]
      Item {width:432;height:64
       Rectangle {anchors.fill:parent;radius:app.groupRadius;color:libraryHit.pressed?menuPressed:"transparent"}
       Loader {x:18;y:18;width:28;height:28;sourceComponent:glyph;property string symbol:["heart","library","download","queue","music","music"][index]}
       Text {font.family:app.uiFont;x:60;anchors.verticalCenter:parent.verticalCenter;text:modelData;color:primary;font.pixelSize:app.rowType}
       Text {x:206;y:10;width:170;horizontalAlignment:Text.AlignRight;visible:index===2&&!!cacheBatch.status;color:secondary;font.family:app.uiFont;font.pixelSize:app.detailType;elide:Text.ElideRight;text:app.batchCaption(app.cacheBatch);textFormat:Text.PlainText}
       Rectangle {x:206;y:43;width:170;height:5;radius:2.5;color:menuEdge;visible:index===2&&!!cacheBatch.status
        Rectangle {width:parent.width*app.batchProgress(cacheBatch);height:5;radius:2.5;color:primary}}
       Loader {x:394;y:22;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
       Rectangle {x:60;y:63;width:354;height:1;color:line;visible:index<5}
       MouseArea {id:libraryHit;anchors.fill:parent;onClicked:{if(index===3){go("queue","播放队列");rows=sessionData.queue||[];}else if(index===4)load("albums",modelData);else if(index===5)load("local",modelData);else load(index===2?"cached":index===0?"favorites":"playlists",modelData);}}
      }
     }
    }
   }
  }
  Flickable {objectName:"CloudSettingsScroll";visible:page==="settings";anchors.fill:parent;contentHeight:settingsColumn.height+16;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000
   Column {id:settingsColumn;width:432;spacing:12
    Repeater {model:[
     {label:"设备与服务",items:[{key:"connection",name:"WiFi",detail:app.networkConnected?app.hotspotTitle+" · 已连接":app.hotspotName?app.hotspotName+" · "+app.hotspotState:"选择无线网络",symbol:"wifi"},{key:"account",name:"网易云账号",detail:app.accountLabel,symbol:"user"}]},
     {label:"聆听",items:[{key:"output",name:"音频输出",detail:outputName(sessionData.audioOutput),symbol:"volume"},{key:"quality",name:"音源与音质",detail:qualityName(sessionData.quality||"default"),symbol:"music"},{key:"effects",name:"音效",detail:"DSEE HX · 原生音效",symbol:"volume"},{key:"cache",name:"下载与缓存",detail:app.folderLabel(sessionData.downloadFolder||"NetEase"),symbol:"download"}]}
    ]
     Column {id:settingsGroup;width:432;spacing:8;property var group:modelData
      Text {x:18;font.family:app.uiFont;text:settingsGroup.group.label;color:secondary;font.pixelSize:18}
      Rectangle {width:432;height:settingRows.height;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
       Column {id:settingRows;width:432
        Repeater {model:settingsGroup.group.items
         Item {width:432;height:64
          Rectangle {anchors.fill:parent;radius:app.groupRadius;color:settingHit.pressed?menuPressed:"transparent"}
          Loader {x:18;y:20;width:24;height:24;sourceComponent:glyph;property string symbol:modelData.symbol;property color ink:modelData.key==="connection"&&app.networkConnected?accent:primary}
          Text {x:58;y:7;width:320;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:modelData.name}
          Text {objectName:"CloudSettingDetail_"+modelData.key;x:58;y:36;width:320;font.family:app.uiFont;font.pixelSize:16;color:secondary;text:modelData.key==="cache"?app.folderLabel(sessionData.downloadFolder||"NetEase"):modelData.detail;textFormat:Text.PlainText;elide:Text.ElideRight}
          Loader {x:394;y:23;width:18;height:18;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
          Rectangle {x:58;y:63;width:356;height:1;color:line;visible:index<settingsGroup.group.items.length-1}
          MouseArea {id:settingHit;objectName:"CloudSetting_"+modelData.key;anchors.fill:parent;onClicked:openSetting(modelData.key)}
         }
        }
       }
      }
     }
    }
    Row {spacing:12
     Rectangle {width:210;height:60;radius:app.groupRadius;color:aboutHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge
      Rectangle {x:29;y:18;width:24;height:24;radius:12;border.width:2;border.color:primary;color:"transparent"
       Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:16;font.bold:true;text:"i";color:primary}
      }
      Text {x:67;anchors.verticalCenter:parent.verticalCenter;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"关于作者"}
      MouseArea {id:aboutHit;objectName:"CloudSetting_about";anchors.fill:parent;onClicked:openSetting("about")}
     }
     Rectangle {width:210;height:60;radius:app.groupRadius;color:sonyReturnHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge
      Loader {x:25;y:18;width:24;height:24;sourceComponent:glyph;property string symbol:"back"}
      Text {x:61;anchors.verticalCenter:parent.verticalCenter;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"返回 Sony"}
      MouseArea {id:sonyReturnHit;objectName:"CloudSetting_sony";anchors.fill:parent;onClicked:openSetting("sony")}
     }
    }
    Text {x:18;font.family:app.uiFont;text:"实体音量键随时可用";color:secondary;font.pixelSize:app.detailType}
   }
  }
  Flickable {id:effectsScroll;objectName:"CloudEffectsPage";visible:page==="effects";anchors.fill:parent;contentHeight:effectsColumn.height+22;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000
   Column {id:effectsColumn;width:432;spacing:16
    Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"Walkman DSEE"}
    Rectangle {width:432;height:128;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
     Text {x:18;y:14;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"DSEE HX"}
     Text {x:18;y:46;width:300;font.family:app.uiFont;font.pixelSize:16;color:secondary;text:app.r257Reachable?(app.r257Badge?("当前 "+app.r257Badge):"DSEE HX 已关闭"):"主系统连接中";textFormat:Text.PlainText;elide:Text.ElideRight}
     Text {x:18;y:74;width:300;font.family:app.uiFont;font.pixelSize:14;color:secondary;text:app.r257Reachable?"与 Walkman 音效分开保存":"主系统音效不可用"}
     Text {x:18;y:100;width:300;font.family:app.uiFont;font.pixelSize:14;color:accent;text:"类型："+app.dseeTypeName(app.r257DseeMode)+" >";elide:Text.ElideRight}
     MouseArea {objectName:"CloudDseeType";x:18;y:97;width:300;height:26;preventStealing:true;onClicked:app.cycleDseeType()}
     Rectangle {x:344;y:34;width:52;height:30;radius:15;color:app.r257Enabled?accent:menuEdge;border.width:1;border.color:menuEdge
      Rectangle {x:app.r257Enabled?25:3;y:3;width:24;height:24;radius:12;color:"#ffffff"}
      MouseArea {objectName:"CloudDseeSwitch";anchors.fill:parent;preventStealing:true;onClicked:app.setDsee(!app.r257Enabled)}
     }
    }
    Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"直接源"}
    Rectangle {width:432;height:92;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
     Text {x:18;y:14;width:300;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"直接源"}
     Text {x:18;y:44;width:300;font.family:app.uiFont;font.pixelSize:15;color:secondary;text:"绕过全部 DSP 与音效（Source Direct）";elide:Text.ElideRight}
     Rectangle {x:344;y:30;width:52;height:30;radius:15;color:app.r257Direct?accent:menuEdge;border.width:1;border.color:menuEdge
      Rectangle {x:app.r257Direct?25:3;y:3;width:24;height:24;radius:12;color:"#ffffff"}
      MouseArea {objectName:"CloudDirectSwitch";anchors.fill:parent;preventStealing:true;onClicked:app.setDirect(!app.r257Direct)}
     }
    }
    Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"Walkman 主系统音效"}
    Rectangle {width:432;height:132;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
     Text {x:18;y:8;width:300;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"动态音量均衡器"}
     Text {x:18;y:36;width:300;font.family:app.uiFont;font.pixelSize:15;color:secondary;text:"音量均衡"}
     Rectangle {x:344;y:17;width:52;height:30;radius:15;color:app.r257Dn?accent:menuEdge;border.width:1;border.color:menuEdge
      Rectangle {x:app.r257Dn?25:3;y:3;width:24;height:24;radius:12;color:"#ffffff"}
      MouseArea {objectName:"CloudDnSwitch";anchors.fill:parent;preventStealing:true;onClicked:app.setFx(!app.r257Dn,app.r257Eq,app.r257Dc,app.r257Vinyl)}
     }
     Rectangle {x:18;y:64;width:396;height:1;color:line}
     Text {x:18;y:72;width:300;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"均衡器"}
     Text {x:18;y:100;width:300;font.family:app.uiFont;font.pixelSize:15;color:secondary;text:"均衡器（下方增益可调）"}
     Rectangle {x:344;y:81;width:52;height:30;radius:15;color:app.r257Eq?accent:menuEdge;border.width:1;border.color:menuEdge
      Rectangle {x:app.r257Eq?25:3;y:3;width:24;height:24;radius:12;color:"#ffffff"}
      MouseArea {objectName:"CloudEqSwitch";anchors.fill:parent;preventStealing:true;onClicked:app.setFx(app.r257Dn,!app.r257Eq,app.r257Dc,app.r257Vinyl)}
     }
    }
     Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"均衡器增益"}
     Rectangle {width:432;height:144;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
      Text {x:18;y:8;width:396;font.family:app.uiFont;font.pixelSize:14;color:secondary;text:"-10 ~ +10 dB · 实时生效"}
      Repeater {model:10
       Item {x:12+index*40;y:32;width:36;height:108
        Text {anchors.horizontalCenter:parent.horizontalCenter;y:0;font.family:app.uiFont;font.pixelSize:11;color:secondary;text:app.eqFreqName(index)}
        Text {anchors.horizontalCenter:parent.horizontalCenter;y:20;font.family:app.uiFont;font.pixelSize:13;color:primary;text:(app.eqBandValue(index)>0?"+":"")+app.eqBandValue(index)}
        Rectangle {x:6;y:46;width:24;height:24;radius:6;color:menuEdge
         Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:17;color:primary;text:"+"}
         MouseArea {anchors.fill:parent;preventStealing:true;onClicked:app.setEqBand(index,app.eqBandValue(index)+1)}
        }
        Rectangle {x:6;y:78;width:24;height:24;radius:6;color:menuEdge
         Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:17;color:primary;text:"-"}
         MouseArea {anchors.fill:parent;preventStealing:true;onClicked:app.setEqBand(index,app.eqBandValue(index)-1)}
        }
       }
      }
     }
     Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"其他主系统滤镜"}
      Rectangle {width:432;height:128;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
       Text {x:18;y:8;width:300;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"DC相位线性器"}
       Text {x:18;y:36;width:300;font.family:app.uiFont;font.pixelSize:15;color:accent;text:"类型："+app.dcTypeName(app.r257DcFilter)+" >";elide:Text.ElideRight}
       MouseArea {objectName:"CloudDcType";x:18;y:34;width:300;height:26;preventStealing:true;onClicked:app.cycleDcType()}
       Rectangle {x:344;y:17;width:52;height:30;radius:15;color:app.r257Dc?accent:menuEdge;border.width:1;border.color:menuEdge
        Rectangle {x:app.r257Dc?25:3;y:3;width:24;height:24;radius:12;color:"#ffffff"}
        MouseArea {objectName:"CloudDcSwitch";anchors.fill:parent;preventStealing:true;onClicked:app.setFx(app.r257Dn,app.r257Eq,!app.r257Dc,app.r257Vinyl)}
       }
       Rectangle {x:18;y:64;width:396;height:1;color:line}
       Text {x:18;y:72;width:300;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"黑胶唱片处理器"}
       Text {x:18;y:100;width:300;font.family:app.uiFont;font.pixelSize:15;color:accent;text:"类型："+app.vinylTypeName(app.r257VinylType)+" >";elide:Text.ElideRight}
       MouseArea {objectName:"CloudVinylType";x:18;y:98;width:300;height:26;preventStealing:true;onClicked:app.cycleVinylType()}
       Rectangle {x:344;y:81;width:52;height:30;radius:15;color:app.r257Vinyl?accent:menuEdge;border.width:1;border.color:menuEdge
        Rectangle {x:app.r257Vinyl?25:3;y:3;width:24;height:24;radius:12;color:"#ffffff"}
        MouseArea {objectName:"CloudVinylSwitch";anchors.fill:parent;preventStealing:true;onClicked:app.setFx(app.r257Dn,app.r257Eq,app.r257Dc,!app.r257Vinyl)}
       }
      }
     Text {x:18;width:396;font.family:app.uiFont;font.pixelSize:15;color:secondary;wrapMode:Text.Wrap;text:"网易云与 Walkman 音效分开保存；播放时自动切换。"}
   }
  }
  Flickable {id:aboutScroll;objectName:"CloudAboutPage";visible:page==="about";anchors.fill:parent;contentHeight:aboutBody.height+22;clip:true;boundsBehavior:Flickable.StopAtBounds
   Column {id:aboutBody;width:432;spacing:16
    Rectangle {width:432;height:192;radius:20;color:menuSurface;border.color:menuEdge
     Rectangle {x:18;y:18;width:64;height:64;radius:32;color:"#25ffffff"
      Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:25;font.bold:true;color:primary;text:"KW"}
     }
     Text {x:98;y:17;font.family:app.uiFont;font.pixelSize:26;font.bold:true;color:primary;text:"kai-wu-cortex"}
     Text {x:98;y:55;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:"ZX300 Remix · 项目作者"}
     Rectangle {x:18;y:99;width:396;height:1;color:line}
     Rectangle {y:100;width:432;height:92;radius:app.groupRadius;color:repoHit.pressed?menuPressed:"transparent"
      Text {x:18;y:12;font.family:app.uiFont;font.pixelSize:21;color:primary;text:"项目源码"}
      Text {x:18;y:48;width:390;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:"github.com/kai-wu-cortex/zx300-remix"}
      Loader {x:395;y:17;width:18;height:18;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
      MouseArea {id:repoHit;objectName:"CloudAboutRepo";anchors.fill:parent;onClicked:showProject("ZX300 Remix","kai-wu-cortex/zx300-remix")}
     }
    }
    Row {x:14;spacing:16
     Text {font.family:app.uiFont;font.pixelSize:21;font.bold:true;color:primary;text:"开源致谢"}
     Text {y:3;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:"轻点项目，用手机扫码查看"}
    }
    Rectangle {width:432;height:creditRows.height;radius:app.groupRadius;color:menuSurface;border.color:menuEdge
     Column {id:creditRows;width:432
      Repeater {model:app.page==="about"||app.page==="project-code"?app.aboutProjects:[]
       Rectangle {width:432;height:84;radius:16;color:creditHit.pressed?menuPressed:"transparent"
        Text {x:18;y:9;font.family:app.uiFont;font.pixelSize:22;color:primary;text:modelData.name}
        Text {x:18;y:45;width:375;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:modelData.role}
        Loader {x:395;y:32;width:18;height:18;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
        Rectangle {x:18;y:83;width:396;height:1;color:line;visible:index+1<app.aboutProjects.length}
        MouseArea {id:creditHit;objectName:"CloudCredit_"+index;anchors.fill:parent;onClicked:showProject(modelData.name,modelData.repo)}
       }
      }
     }
    }
    Text {x:14;width:404;font.family:app.uiFont;font.pixelSize:app.detailType;wrapMode:Text.Wrap;color:secondary;text:"感谢各项目的作者和贡献者。各组件遵循各自许可，BTstack 商用需另行授权。拼音数据来自 Unicode Unihan。"}
   }
  }
  Column {visible:page==="project-code";width:432;spacing:20
   Rectangle {anchors.horizontalCenter:parent.horizontalCenter;width:320;height:320;radius:20;color:"white"
    Canvas {id:projectQR;anchors.centerIn:parent;width:300;height:300
     onVisibleChanged:if(visible)requestPaint()
     onPaint:{var c=app.paintContext(projectQR);if(!c)return;c.reset();c.fillStyle="white";c.fillRect(0,0,width,height);var n=Math.sqrt(projectBits.length);if(!n)return;var size=Math.floor(width/(n+8)),start=Math.floor((width-n*size)/2);c.fillStyle="black";for(var y=0;y<n;y++)for(var x=0;x<n;x++)if(projectBits[y*n+x]==="1")c.fillRect(start+x*size,start+y*size,size,size);}
    }
   }
   Text {width:432;font.family:app.uiFont;font.pixelSize:22;color:primary;horizontalAlignment:Text.AlignHCenter;text:"用手机扫码查看源码"}
   Text {width:432;font.family:app.uiFont;font.pixelSize:19;color:secondary;textFormat:Text.PlainText;horizontalAlignment:Text.AlignHCenter;wrapMode:Text.WrapAnywhere;text:"https://github.com/"+projectRepo}
  }
  Flickable {objectName:"CloudQualityPage";visible:page==="source-quality";anchors.fill:parent;contentHeight:qualityColumn.height+24;clip:true;boundsBehavior:Flickable.StopAtBounds
   Column {id:qualityColumn;width:432;spacing:16
    Text {x:18;width:396;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;wrapMode:Text.Wrap;text:"音质偏好 · 下次播放生效"}
    Rectangle {width:432;height:qualityModes.height;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
     Column {id:qualityModes;width:432
      Repeater {model:app.qualityOptions
       Item {width:432;height:84
        Rectangle {anchors.fill:parent;radius:app.groupRadius;color:qualityHit.pressed?menuPressed:(sessionData.quality||"default")===modelData.id?"#109ce5d3":"transparent"}
        Text {x:18;y:12;width:346;font.family:app.uiFont;font.pixelSize:24;color:primary;text:modelData.name}
        Text {x:18;y:44;width:348;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:requestedQuality===modelData.id?"正在保存…":modelData.detail;wrapMode:Text.Wrap}
        Text {objectName:"CloudQualitySelected_"+modelData.id;x:386;y:23;font.family:app.uiFont;font.pixelSize:26;color:accent;text:"✓";visible:(sessionData.quality||"default")===modelData.id}
        Rectangle {x:18;y:83;width:396;height:1;color:line;visible:index<app.qualityOptions.length-1}
        MouseArea {id:qualityHit;objectName:"CloudQuality_"+modelData.id;anchors.fill:parent;enabled:!requestedQuality;onClicked:chooseQuality(modelData.id)}
       }
      }
     }
    }
    Text {objectName:"CloudActualQuality";x:18;width:396;font.family:app.uiFont;font.pixelSize:20;color:primary;wrapMode:Text.Wrap;text:sourceQualityText()}
    Text {x:18;width:396;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;wrapMode:Text.Wrap;lineHeight:1.26;text:"可用音质取决于歌曲和会员权限。在线播放会提前加载下一首，缓存完成后可离线播放。\n蓝牙输出会转为 48 kHz / 16 bit 再编码，多声道会混合为立体声。实际音质以播放页为准。"}
   }
  }
  Flickable {objectName:"CloudAudioPage";visible:page==="audio-output";anchors.fill:parent;contentHeight:audioColumn.height+24;clip:true;boundsBehavior:Flickable.StopAtBounds
  Column {id:audioColumn;width:432;spacing:10
   Text {x:18;font.family:app.uiFont;text:"输出方式";color:secondary;font.pixelSize:18}
   Rectangle {width:432;height:audioModes.height;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
    Column {id:audioModes;width:432
     Repeater {model:app.outputOptions
      Item {width:432;height:74
       Rectangle {anchors.fill:parent;radius:app.groupRadius;color:audioHit.pressed?menuPressed:sessionData.audioOutput===outputMode(modelData.mode)?"#109ce5d3":"transparent"}
       Text {x:18;y:10;width:338;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:modelData.name}
       Text {x:18;y:42;width:348;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:requestedOutput===outputMode(modelData.mode)?"正在切换…":modelData.hint}
       Text {objectName:"CloudAudioSelected_"+modelData.mode;x:386;y:23;font.family:app.uiFont;font.pixelSize:26;color:accent;text:"✓";visible:sessionData.audioOutput===outputMode(modelData.mode)}
       Rectangle {x:18;y:73;width:396;height:1;color:line;visible:index<app.outputOptions.length-1}
       MouseArea {id:audioHit;objectName:"CloudAudioMode_"+modelData.mode;anchors.fill:parent;enabled:!pending&&(!sessionData.busy||sessionData.audioReconnecting===true);onClicked:chooseOutput(modelData.mode)}
      }
     }
    }
   }
   Text {x:18;font.family:app.uiFont;text:"设备连接";color:secondary;font.pixelSize:18}
   Rectangle {width:432;height:audioDevice.height+32;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
    Column {id:audioDevice;x:18;y:16;width:396;spacing:12
     Text {objectName:"CloudHeadphoneName";width:396;font.family:app.uiFont;font.pixelSize:22;color:primary;elide:Text.ElideRight;maximumLineCount:1;textFormat:Text.PlainText
      text:sessionData.audioOutput==="sony-bluetooth"?"在 Sony 中连接耳机":sessionData.audioOutput==="pan-bluetooth"?(sessionData.headphoneName||"蓝牙耳机")+" · "+headphoneStatus():"连接对应接口的有线耳机"}
     Rectangle {width:396;height:56;radius:12;color:sonyPairHit.pressed?menuPressed:menuSurface;visible:sessionData.audioOutput==="sony-bluetooth"
      Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:21;color:accent;text:"返回 Sony 配对耳机"}
      MouseArea {id:sonyPairHit;objectName:"CloudSonyPair";anchors.fill:parent;enabled:!pending&&!sessionData.busy;onClicked:closeApp()}
     }
     Rectangle {width:396;height:56;radius:12;color:scanHit.pressed?menuPressed:menuSurface;visible:sessionData.panAudioAvailable===true&&sessionData.audioOutput!=="sony-bluetooth";opacity:scanHit.enabled?1:0.5
      Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:21;color:accent;text:"搜索实验耳机"}
      MouseArea {id:scanHit;objectName:"CloudScanHeadphones";anchors.fill:parent;enabled:!pending&&!sessionData.busy&&!scanBusy;onClicked:scanHeadphones()}
     }
     Text {visible:sessionData.audioOutput==="sony-bluetooth";width:396;font.family:app.uiFont;font.pixelSize:21;color:accent;text:"打开本地下载";height:44;verticalAlignment:Text.AlignVCenter
      MouseArea {anchors.fill:parent;onClicked:load("cached","本地下载")}
     }
    }
   }
   Text {x:18;width:396;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;wrapMode:Text.Wrap;lineHeight:1.23
    text:sessionData.audioOutput==="sony-bluetooth"?"切换后热点会断开。请在 Sony 设置中连接耳机，然后播放已缓存的歌曲。":
         sessionData.audioOutput==="pan-bluetooth"?"请保持手机蓝牙共享开启。搜索耳机时热点会暂时断开。实验模式使用 SBC，需要单独选择耳机。":
         "切换输出时保留歌曲进度与暂停状态。"+(sessionData.panAudioAvailable?"边联网边使用蓝牙耳机，请选择实验模式。":"")}

  }
  }
  Flickable {objectName:"CloudCacheSettingsPage";visible:page==="cache-settings";anchors.fill:parent;contentHeight:cacheSettingsColumn.height+24;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000
   Column {id:cacheSettingsColumn;width:432;spacing:14
   Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"下载与本地音乐"}
   Rectangle {objectName:"CloudDownloadFolderEntry";width:432;height:96;radius:app.groupRadius;color:folderHit.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
    Loader {x:18;y:32;width:30;height:30;sourceComponent:glyph;property string symbol:"download";property color ink:accent}
    Text {font.family:app.uiFont;x:64;y:14;width:306;text:"下载文件夹";color:primary;font.pixelSize:25;font.bold:true}
    Text {font.family:app.uiFont;x:64;y:50;width:306;text:app.folderLabel(sessionData.downloadFolder||"NetEase");color:secondary;font.pixelSize:app.detailType;elide:Text.ElideRight}
    Loader {x:394;y:37;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
    MouseArea {id:folderHit;anchors.fill:parent;onClicked:app.openDownloadFolder()}
   }
   Rectangle {width:432;height:106;radius:app.groupRadius;color:cachedHit.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
    Loader {x:18;y:38;width:30;height:30;sourceComponent:glyph;property string symbol:"download";property color ink:accent}
    Text {font.family:app.uiFont;x:64;y:18;width:306;text:"本地下载";color:primary;font.pixelSize:25;font.bold:true}
    Text {font.family:app.uiFont;x:64;y:60;width:306;text:cachedCount+" 首 · "+cacheSize(cachedBytes);color:secondary;font.pixelSize:app.detailType}
    Loader {x:394;y:43;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
    MouseArea {id:cachedHit;anchors.fill:parent;onClicked:load("cached","本地下载")}
   }
   Rectangle {objectName:"CloudLocalMusicEntry";width:432;height:106;radius:app.groupRadius;color:localHit.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
    Loader {x:18;y:38;width:30;height:30;sourceComponent:glyph;property string symbol:"music";property color ink:accent}
    Text {font.family:app.uiFont;x:64;y:18;width:306;text:"本地音乐";color:primary;font.pixelSize:25;font.bold:true}
    Text {font.family:app.uiFont;x:64;y:60;width:306;text:app.folderLabel(sessionData.localFolder||".")+" · 独立文件夹";color:secondary;font.pixelSize:app.detailType;elide:Text.ElideRight}
    Loader {x:394;y:43;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
    MouseArea {id:localHit;anchors.fill:parent;onClicked:load("local","本地音乐")}
   }
   Rectangle {objectName:"CloudAutoCacheEntry";width:432;height:92;radius:app.groupRadius;color:autoCacheHit.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
    Loader {x:18;y:30;width:30;height:30;sourceComponent:glyph;property string symbol:"download";property color ink:accent}
    Text {font.family:app.uiFont;x:64;y:16;width:270;text:"播放时自动缓存";color:primary;font.pixelSize:23;font.bold:true}
    Text {font.family:app.uiFont;x:64;y:52;width:270;text:"关闭后仅手动缓存/下载";color:secondary;font.pixelSize:app.detailType;elide:Text.ElideRight}
    Rectangle {x:352;y:30;width:58;height:32;radius:16;color:app.sessionData.autoCache===false?menuEdge:accent
     Rectangle {x:app.sessionData.autoCache===false?2:28;y:2;width:28;height:28;radius:14;color:"white";Behavior on x {NumberAnimation{duration:150}}}
    }
    MouseArea {id:autoCacheHit;objectName:"CloudAutoCacheToggle";anchors.fill:parent;enabled:!sessionData.busy;onClicked:action("auto-cache",app.sessionData.autoCache===false?"1":"0")}
   }
   Rectangle {objectName:"CloudNextCacheEntry";width:432;height:92;radius:app.groupRadius;color:nextCacheHit.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
    Loader {x:18;y:30;width:30;height:30;sourceComponent:glyph;property string symbol:"queue";property color ink:accent}
    Text {font.family:app.uiFont;x:64;y:16;width:270;text:"预缓存下一首";color:primary;font.pixelSize:23;font.bold:true}
    Text {font.family:app.uiFont;x:64;y:52;width:270;text:"关闭后不提前下载下一首";color:secondary;font.pixelSize:app.detailType;elide:Text.ElideRight}
    Rectangle {x:352;y:30;width:58;height:32;radius:16;color:app.sessionData.nextCache===false?menuEdge:accent
     Rectangle {x:app.sessionData.nextCache===false?2:28;y:2;width:28;height:28;radius:14;color:"white";Behavior on x {NumberAnimation{duration:150}}}
    }
    MouseArea {id:nextCacheHit;objectName:"CloudNextCacheToggle";anchors.fill:parent;enabled:!sessionData.busy;onClicked:action("next-cache",app.sessionData.nextCache===false?"1":"0")}
   }
   Text {font.family:app.uiFont;x:18;width:396;text:"下载的歌曲保存在 "+app.folderLabel(sessionData.downloadFolder||"NetEase")+"；本地音乐使用独立文件夹，并按目录分专辑显示。更新 Sony 音乐库后，已下载歌曲也能在原厂播放器中找到。";color:secondary;font.pixelSize:app.detailType;wrapMode:Text.Wrap;lineHeight:1.26}
   Rectangle {objectName:"CloudSonyDbUpdate";width:432;height:64;radius:app.groupRadius;color:dbUpdateHit.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
    Text {font.family:app.uiFont;anchors.centerIn:parent;text:"更新原生播放器曲库";color:primary;font.pixelSize:app.rowType}
    MouseArea {id:dbUpdateHit;objectName:"CloudSonyDbUpdateButton";anchors.fill:parent;enabled:!pending&&!sessionData.busy&&!batchRunning;onClicked:app.cachePrompt={kind:"db",title:"Sony 原生播放器"}}
   }
   Text {x:18;width:396;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;wrapMode:Text.Wrap;lineHeight:1.26;text:"在线刷新原生播放器曲库，不重启设备；扫描完成后新下载的歌曲会出现在原生播放器中。"}
   Rectangle {width:432;height:64;radius:app.groupRadius;color:clearHit.pressed?dangerWash:menuSurface;border.color:menuEdge;border.width:1
    Text {font.family:app.uiFont;anchors.centerIn:parent;text:"清除临时缓存";color:dangerInk;font.pixelSize:app.rowType}
    MouseArea {id:clearHit;objectName:"CloudClearTemporary";anchors.fill:parent;enabled:!pending&&!sessionData.busy&&!batchRunning;onClicked:clearCacheConfirm=true}
   }
   Text {x:18;width:396;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;wrapMode:Text.Wrap;text:"清理时会停止播放，已保存的歌曲会保留。"}
   }
  }
  Flickable {objectName:"CloudDownloadFolderPage";visible:page==="download-folder";anchors.fill:parent;contentHeight:folderColumn.height+24;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000
   Column {id:folderColumn;width:432;spacing:12
    Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:app.folderTarget==="local"?"本地音乐文件夹":"下载文件夹"}
    Text {x:18;width:396;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;wrapMode:Text.Wrap;lineHeight:1.26;text:app.folderTarget==="local"?"本地音乐只扫描所选位置；可选择本机 MUSIC 或 SD 卡 MUSIC。":"下载的歌曲保存到所选位置；可选择本机 MUSIC 或 SD 卡 MUSIC；不会改变本地音乐文件夹。"}
    Text {x:18;font.family:app.uiFont;font.pixelSize:app.detailType;color:primary;text:"当前："+app.folderLabel(app.folderCurrent())}
    Text {x:18;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:"存储位置"}
    Row {x:18;spacing:10
     Repeater {model:app.folderRoots()
      Rectangle {width:200;height:46;radius:23;color:app.folderBrowse===modelData[0]?menuSurface:"transparent";border.width:1;border.color:app.folderBrowse===modelData[0]?accent:menuEdge
       Text {anchors.centerIn:parent;text:modelData[1];font.family:app.uiFont;font.pixelSize:16;color:primary}
       MouseArea {anchors.fill:parent;onClicked:app.folderBrowse=modelData[0]}
      }
     }
    }
    Text {visible:folderLoading;x:18;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:"正在读取文件夹…"}
    Rectangle {visible:app.folderCanGoUp();width:432;height:48;radius:app.groupRadius;color:folderUpHit.pressed?menuPressed:menuSurface;border.color:menuEdge;border.width:1
     Loader {x:16;y:14;width:20;height:20;sourceComponent:glyph;property string symbol:"back";property color ink:secondary}
     Text {x:48;width:366;anchors.verticalCenter:parent.verticalCenter;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:"上一级："+app.folderLabel(app.folderParent(app.folderBrowse));elide:Text.ElideRight}
     MouseArea {id:folderUpHit;anchors.fill:parent;onClicked:app.folderBrowse=app.folderParent(app.folderBrowse)}
    }
    Rectangle {objectName:"CloudFolderSelectCurrent";width:432;height:64;radius:app.groupRadius;color:folderSelectHit.pressed?menuPressed:menuSurface;border.color:accent;border.width:1
     Text {x:18;y:9;width:390;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:app.folderTarget==="local"?"选择此文件夹（本地音乐）":"选择此文件夹（下载）";font.bold:true}
     Text {x:18;y:37;width:390;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:app.folderLabel(app.folderBrowse);elide:Text.ElideRight}
     MouseArea {id:folderSelectHit;anchors.fill:parent;onClicked:app.chooseFolder(app.folderBrowse)}
    }
    Text {x:18;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:"子文件夹"}
    Text {visible:!folderLoading&&app.folderChildren(app.folderBrowse,folderRows).length===0;x:18;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:"没有子文件夹"}
    Repeater {model:app.folderChildren(app.folderBrowse,folderRows)
     Rectangle {width:432;height:58;radius:app.groupRadius;color:folderPickHit.pressed?menuPressed:menuSurface;border.color:app.folderCurrent()===modelData?accent:menuEdge;border.width:1
      Text {x:18;width:350;anchors.verticalCenter:parent.verticalCenter;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:app.folderName(modelData);elide:Text.ElideRight}
      Loader {x:394;y:19;width:20;height:20;sourceComponent:glyph;property string symbol:app.folderCurrent()===modelData?"tick":"chevron";property color ink:app.folderCurrent()===modelData?accent:secondary}
      MouseArea {id:folderPickHit;anchors.fill:parent;onClicked:app.folderBrowse=modelData}
     }
    }
   }
  }
  Flickable {objectName:"CloudConnectionPage";visible:page==="connection";anchors.fill:parent;contentHeight:connectionColumn.height+24;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000
   Column {id:connectionColumn;width:432;spacing:14
    Rectangle {objectName:"CloudHotspotCard";width:432;height:116;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
     Rectangle {x:18;y:29;width:58;height:58;radius:29;color:app.networkConnected?"#209ce5d3":menuSurface
      Loader {anchors.centerIn:parent;width:34;height:34;sourceComponent:glyph;property string symbol:"wifi";property color ink:app.networkConnected?accent:secondary}
     }
     Text {objectName:"CloudHotspotName";x:94;y:23;width:320;font.family:app.uiFont;font.pixelSize:app.titleType;font.bold:true;color:primary;text:app.hotspotTitle;textFormat:Text.PlainText;elide:Text.ElideRight}
     Rectangle {x:95;y:76;width:8;height:8;radius:4;color:app.networkConnected?(app.clockNeedsSync?"#ffd398":accent):muted}
     Text {objectName:"CloudHotspotState";x:112;y:66;width:300;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:app.hotspotState+(app.networkConnected&&!app.clockNeedsSync?" · WiFi":"");elide:Text.ElideRight}
    }
    Text {objectName:"CloudClockHelp";width:396;x:18;visible:app.clockNeedsSync
     font.family:app.uiFont;font.pixelSize:app.detailType;wrapMode:Text.Wrap;color:"#ffd398";text:app.clockHint
    }
    Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"连接管理"}
    Rectangle {width:432;height:networkActions.height;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
     Column {id:networkActions;width:432
      Repeater {model:[
       {key:"connect",name:"连接已保存的网络",detail:app.phoneSaved?"使用已保存的密码":"请先选择附近的 WiFi",enabled:app.phoneSaved,show:!app.networkConnected&&!app.joiningPhone},
       {key:"disconnect",name:app.joiningPhone?"停止连接":"断开 WiFi",detail:"保留网络配置，下次可以直接连接",enabled:true,show:app.networkConnected||app.joiningPhone},
       {key:"scan",name:"选择附近 WiFi",detail:app.networkConnected||app.joiningPhone?"断开后可扫描其他 WiFi":"扫描附近的无线网络",enabled:true,show:true}
      ]
       Item {width:432;height:74;visible:modelData.show;opacity:networkHit.enabled?1:0.54
        Rectangle {anchors.fill:parent;radius:app.groupRadius;color:networkHit.pressed?menuPressed:"transparent"}
        Text {x:18;y:10;width:348;font.family:app.uiFont;font.pixelSize:app.rowType;color:primary;text:modelData.name}
        Text {x:18;y:42;width:362;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;text:modelData.detail;elide:Text.ElideRight}
        Loader {x:392;y:27;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary;visible:modelData.key==="scan"}
        Rectangle {x:18;y:73;width:396;height:1;color:line;visible:modelData.key!=="scan"}
        MouseArea {id:networkHit;objectName:"CloudNetwork_"+modelData.key;anchors.fill:parent;enabled:!app.networkWorking&&modelData.enabled;onClicked:app.networkAction(modelData.key)}
       }
      }
     }
    }
    Rectangle {visible:app.phoneSaved;width:432;height:64;radius:app.groupRadius;color:forgetHit.pressed?dangerWash:menuSurface;border.width:1;border.color:menuEdge
     Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:app.rowType;color:dangerInk;text:"忘记此网络"}
     MouseArea {id:forgetHit;objectName:"CloudNetwork_forget";anchors.fill:parent;enabled:!app.networkWorking;onClicked:app.networkAction("forget")}
    }
    Text {x:18;width:396;font.family:app.uiFont;font.pixelSize:app.detailType;color:secondary;wrapMode:Text.Wrap;lineHeight:1.24
     text:app.phoneSaved?
       "忘记后不会再自动连接。要恢复使用，请从附近 WiFi 中重新选择。":
       "选择附近的 WiFi 网络，输入密码后连接。"}
   }
  }
  Column {visible:page==="account";width:432;spacing:14
   Text {x:18;font.family:app.uiFont;font.pixelSize:app.sectionType;color:secondary;text:"网易云账号"}
   Rectangle {width:432;height:106;radius:app.groupRadius;color:menuSurface;border.width:1;border.color:menuEdge
    Loader {x:18;y:37;width:32;height:32;sourceComponent:glyph;property string symbol:"user";property color ink:accent}
    Text {x:66;y:18;width:346;font.family:app.uiFont;text:app.accountLabel;color:primary;font.pixelSize:25;font.bold:true;elide:Text.ElideRight;textFormat:Text.PlainText}
    Text {x:66;y:60;width:346;font.family:app.uiFont;text:app.accountHint;color:secondary;font.pixelSize:app.detailType;elide:Text.ElideRight}
   }
   Text {x:18;font.family:app.uiFont;width:396;text:"授权仅保存在这台播放器上。退出后需要重新扫码登录。";color:secondary;font.pixelSize:app.detailType;lineHeight:1.26;wrapMode:Text.Wrap}
   Rectangle {width:432;height:64;radius:app.groupRadius;color:logoutHit.pressed?dangerWash:menuSurface;border.width:1;border.color:menuEdge
    Text {font.family:app.uiFont;anchors.centerIn:parent;text:"退出账号";color:dangerInk;font.pixelSize:app.rowType}
    MouseArea {id:logoutHit;anchors.fill:parent;enabled:!pending&&!sessionData.busy;onClicked:{action("logout");back();}}
   }
  }
  Column {visible:page==="login";width:432;spacing:20
   Text {font.family:app.uiFont;width:432;text:loginState===8821?"完成安全验证":"用网易云 App 扫码";font.pixelSize:28;font.bold:true;color:primary;horizontalAlignment:Text.AlignHCenter}
   Rectangle {width:300;height:300;anchors.horizontalCenter:parent.horizontalCenter;radius:12;color:"white"
    Canvas {id:qr;x:14;y:14;width:272;height:272;onPaint:{var c=app.paintContext(qr);if(!c)return;c.reset();c.fillStyle="white";c.fillRect(0,0,width,height);var n=sessionData.qrSize||0;if(!n)return;var size=Math.floor(width/(n+8)),start=Math.floor((width-n*size)/2);c.fillStyle="black";for(var y=0;y<n;y++)for(var x=0;x<n;x++)if(sessionData.qrBits[y*n+x]==="1")c.fillRect(start+x*size,start+y*size,size,size);}}
   }
   Text {font.family:app.uiFont;width:432;text:loginState===802?"已扫码，请在手机上确认":loginState===8821?"请用手机系统相机扫码，在浏览器中完成验证":loginState===800?"二维码已过期":"在手机确认后，将自动返回我的音乐";color:secondary;font.pixelSize:22;wrapMode:Text.Wrap;horizontalAlignment:Text.AlignHCenter;lineHeight:1.4}
   Rectangle {width:432;height:64;radius:app.groupRadius;color:qrRefresh.pressed?secondary:accent;Text {font.family:app.uiFont;anchors.centerIn:parent;text:loginState===8821?"继续安全验证":"重新获取二维码";font.pixelSize:23;color:baseInk}MouseArea {id:qrRefresh;anchors.fill:parent;onClicked:{loginPolling=false;action(loginState===8821?"verify":"login");}}}
  }
 }

 Item {id:immersivePlayer;objectName:"CloudPlayerContent";anchors.fill:parent;visible:mediaPage;enabled:!capsuleAnimating&&!lyricAnimating
  opacity:playerReveal;transform:Translate {y:40*(1-app.playerReveal)}
  MouseArea {objectName:"ZX300CoverHit";x:0;y:76;width:480;height:335;property real sx;property real sy;property bool held:false
   onPressed:{sx=mouse.x;sy=mouse.y;held=false;}
   onPressAndHold:{held=true;coverMode=true;}
   onReleased:{if(held)return;if(Math.abs(mouse.x-sx)<16&&Math.abs(mouse.y-sy)<16)openLyrics();else if(mouse.y-sy< -65&&page==="player")openLyrics();}
  }
  Item {id:lyricSizeControls;objectName:"CloudLyricSizeControls";visible:page==="lyrics";x:376;y:76;width:84;height:40;z:6
   Rectangle {width:40;height:40;radius:20;color:"#66101010";border.width:1;border.color:"#44ffffff"
    Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:18;font.bold:true;color:"white";text:"A-"}
    MouseArea {objectName:"CloudLyricSizeDown";anchors.fill:parent;onClicked:{var n=Math.max(28,app.lyricFontSize-4);app.lyricFontSize=n;action("lyric-size",String(n));}}
   }
   Rectangle {x:44;width:40;height:40;radius:20;color:"#66101010";border.width:1;border.color:"#44ffffff"
    Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:18;font.bold:true;color:"white";text:"A+"}
    MouseArea {objectName:"CloudLyricSizeUp";anchors.fill:parent;onClicked:{var n=Math.min(60,app.lyricFontSize+4);app.lyricFontSize=n;action("lyric-size",String(n));}}
   }
  }
  Item {id:playerMetadata;objectName:"CloudPlayerMetadata";width:480;height:520
  Text {id:playerTitle;font.family:app.uiFont;x:34;y:444;width:345;text:song.name||"未知歌曲";textFormat:Text.PlainText;color:"white";font.pixelSize:29;font.bold:true;elide:Text.ElideRight}
  Text {id:playerArtist;objectName:"CloudPlayerArtist";font.family:app.uiFont;x:34;y:483;width:345;textFormat:Text.PlainText;text:app.fillingAudio?app.bufferingText():(song.artist||"")+(song.album?" · "+song.album:"")+(player.offline?" · 离线":"");color:"#ccffffff";font.pixelSize:21;elide:Text.ElideRight}
  Text {id:playerLyric;objectName:"CloudPlayerLyric";x:34;y:508;width:412;height:22
   visible:page==="player"&&!app.analysisOpen&&!app.coverMode&&!!app.song.id
   // Binding the index to the string, rather than the polling object, keeps
   // unchanged lyrics indexed across status deltas. Release it on page exit.
   readonly property string raw:visible&&app.compactLyrics?(app.sessionData.lyrics||""):""
   readonly property var cues:raw?(app.indexedLyrics?app.sessionData.lyricCues:app.parseLyrics(raw,true)):null
   readonly property var compactLine:raw&&cues?app.compactLyric(raw,cues,app.player.elapsed||0):null
   readonly property var plainLine:app.activeLine>=0&&app.activeLine<app.lyrics.length?app.lyrics[app.activeLine]:null
   readonly property string translation:compactLine?(compactLine.translation||""):(plainLine&&plainLine.translation?plainLine.translation:"")
   text:!visible?"":app.compactLyrics?(compactLine?compactLine.text:""):(plainLine?plainLine.text:"")
   font.family:app.uiFont;font.pixelSize:18;color:"#eeffffff";textFormat:Text.PlainText
   elide:Text.ElideRight;maximumLineCount:1;verticalAlignment:Text.AlignVCenter
  }
  Text {id:playerLyricTranslation;objectName:"CloudPlayerLyricTranslation";x:34;y:529;width:412;height:20
   visible:playerLyric.visible&&!!playerLyric.translation
   text:playerLyric.translation
   font.family:app.uiFont;font.pixelSize:18;color:"#b3ffffff";textFormat:Text.PlainText
   elide:Text.ElideRight;maximumLineCount:1;verticalAlignment:Text.AlignVCenter
  }
  Rectangle {id:playerMore;x:394;y:452;width:50;height:50;radius:25;color:menuSurface
   Loader {anchors.centerIn:parent;width:26;height:26;sourceComponent:glyph;property string symbol:page==="lyrics"?((player.running&&!player.paused)?"pause":"play"):"more"}
   MouseArea {objectName:"CloudPlayerMore";anchors.fill:parent;onClicked:{if(page==="lyrics")action("toggle");else playerMenu=true;}}
  }
  }
  Item {id:playerControls;visible:page==="player"||(page==="lyrics"&&lyricAnimating);x:34;y:550;width:412;height:230
 Rectangle {x:0;y:0;width:412;height:5;radius:3;color:"#44ffffff";Rectangle {height:5;radius:3;color:"white";width:parent.width*Math.min(1,playerSeek.displayPosition/Math.max(1,song.duration))}}
 MouseArea {id:playerSeek;objectName:"CloudPlayerSeek";x:0;y:-18;width:412;height:44;preventStealing:true;enabled:!!song.id&&song.duration>0
  property real preview:0
  property string dragSong:""
  property real displayPosition:pressed&&dragSong===String(song.id)?preview:(player.elapsed||0)
  function position(px){return Math.round(Math.max(0,Math.min(1,px/width))*Math.max(0,song.duration||0));}
  onPressed:{dragSong=String(song.id);preview=position(mouse.x);}
  onPositionChanged:if(pressed)preview=position(mouse.x)
  onReleased:{if(dragSong===String(song.id))action("seek","",{value:position(mouse.x)});dragSong="";}
  onCanceled:dragSong=""
 }
   Text {font.family:app.uiFont;y:23;text:time(playerSeek.displayPosition);color:"#ccffffff";font.pixelSize:18}
   Text {font.family:app.uiFont;y:23;width:412;text:"−"+time(Math.max(0,song.duration-playerSeek.displayPosition));horizontalAlignment:Text.AlignRight;color:"#ccffffff";font.pixelSize:18}
   Row {anchors.horizontalCenter: parent.horizontalCenter;y:23;spacing:8
    Loader {objectName:"CloudSourceBadge";width:88;height:24;sourceComponent:qualityBadge;property var badgeStyle:app.sourceBadge;property int tier:badgeStyle.tier}
    Loader {objectName:"CloudBitrateBadge";width:app.bitrateBadge?64:0;height:24;visible:!!app.bitrateBadge;sourceComponent:qualityBadge;property var badgeStyle:({label:app.bitrateBadge,ink:"#c9ccd1",tier:0});property int badgeWidth:64;property int badgeFontSize:13;property string accessiblePrefix:"码率：";property int tier:0}
    Loader {objectName:"CloudR257Badge";width:app.r257Badge?132:0;height:24;visible:!!app.r257Badge;sourceComponent:qualityBadge;property var badgeStyle:({label:app.r257Badge,ink:app.r257BadgeInk,tier:2});property int badgeWidth:132;property int badgeFontSize:13;property string accessiblePrefix:"DSEE：";property int tier:2}
   }
   Repeater {model:["heart","previous",(player.running||player.waiting)&&!player.paused?"pause":"play","next","mode"]
    Item {x:index*83-1;y:66;width:80;height:72
     Loader {anchors.centerIn:parent;width:index===0||index===4?27:44;height:44;sourceComponent:glyph;property string symbol:index===4?app.playModeSymbol():modelData;property color ink:index===0||index===4?"#bfffffff":"white"}
     MouseArea {objectName:"CloudTransport"+index;anchors.fill:parent;onClicked:{if(index===0)action(player.liked?"unlike":"like",song.id);else if(index===2)action("toggle");else if(index===4)app.cyclePlayMode();else action(modelData);}}
    }
   }
   Row {y:174;spacing:10;anchors.horizontalCenter:parent.horizontalCenter
    Repeater {model:[{label:"歌词",symbol:"lyrics"},{label:"封面浏览",symbol:"coverflow"},{label:"音效",symbol:"effects"},{label:"播放队列",symbol:"queue"}]
     Rectangle {width:72;height:48;radius:24;color:smallHit.pressed?"#30ffffff":"#0dffffff";Accessible.role:Accessible.Button;Accessible.name:modelData.label
      Loader {objectName:"CloudPlayerUtilityIcon"+index;anchors.centerIn:parent;width:28;height:28;sourceComponent:glyph;property string symbol:modelData.symbol;property color ink:"#ddffffff"}
      MouseArea {id:smallHit;objectName:index===2?"CloudPlayerEffects":index===3?"CloudPlayerQueue":"";anchors.fill:parent;onClicked:{if(index===0)go("lyrics","歌词");else if(index===1)openFlow();else if(index===2)go("effects","音效");else if(index===3){go("queue","播放队列");rows=sessionData.queue||[];}}}
     }
    }
   }
  }
  ListView {id:lyricList;objectName:"CloudLyrics";visible:mediaPage;enabled:page==="lyrics";opacity:0;x:34;y:480;width:412;height:322;clip:true;model:app.deferCatalogLyrics?[]:lyricRows;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:1700
   highlightRangeMode:lyricFollowing?ListView.ApplyRange:ListView.NoHighlightRange
   preferredHighlightBegin:Math.max(0,(height-(currentItem?currentItem.height:94))/2)
   preferredHighlightEnd:preferredHighlightBegin+(currentItem?currentItem.height:94)
   highlightMoveDuration:page!=="lyrics"||lyricEntering||lyricAnimating?0:420;highlightMoveVelocity:-1
   header:Item {height:lyricList.height/2;width:1}
   footer:Item {height:lyricList.height/2;width:1}
   onDraggingChanged:if(dragging){lyricFollowing=false;lyricReturn.stop();}
   onMovementEnded:if(!lyricFollowing)lyricReturn.restart()
   delegate:Item {objectName:"CloudLyricRow"+index;width:412;height:Math.max(94,lyricContent.implicitHeight+32)
    property bool active:index===activeLine
    opacity:active?1:0.3
    Behavior on opacity {enabled:app.visible&&page==="lyrics"&&!lyricEntering&&!lyricAnimating;NumberAnimation {duration:360;easing.type:Easing.InOutQuad}}
    Column {id:lyricContent;width:360;anchors.verticalCenter:parent.verticalCenter;spacing:6
     Text {font.family:app.uiFont;id:lyricText;width:360;text:modelData.text;textFormat:Text.PlainText;color:"white";font.pixelSize:app.lyricFontSize;font.bold:true;wrapMode:Text.Wrap
      transform:Translate {x:active?0:8;y:active?0:6
       Behavior on x {enabled:app.visible&&page==="lyrics"&&!lyricEntering&&!lyricAnimating;NumberAnimation {duration:420;easing.type:Easing.OutCubic}}
       Behavior on y {enabled:app.visible&&page==="lyrics"&&!lyricEntering&&!lyricAnimating;NumberAnimation {duration:420;easing.type:Easing.OutCubic}}
      }
     }
     Text {objectName:"CloudLyricTranslationRow"+index;font.family:app.uiFont;visible:!!modelData.translation;width:360;text:modelData.translation||"";textFormat:Text.PlainText;color:"#b3ffffff";font.pixelSize:app.lyricTranslationFontSize;wrapMode:Text.Wrap}
    }
        MouseArea {anchors.fill:parent;onClicked:{lyricReturn.stop();lyricFollowing=true;action("seek","",{value:Math.round(modelData.at)});}}
   }
  }
  Text {id:emptyLyrics;font.family:app.uiFont;visible:page==="lyrics"&&lyrics.length===0;x:34;y:520;width:412;text:sessionData.lyricPending?"正在在线获取歌词…":"暂无同步歌词";color:secondary;font.pixelSize:26}
 }
 property bool waveActive:page==="flow"&&listing==="cached"
 property bool waveWide:waveActive&&!!waveView.item&&waveView.item.fullView
 Loader {
  id:waveView;z:app.waveWide?39.5:0;active:app.visible&&app.waveActive;anchors.fill:parent
  sourceComponent:Component { WaveLibrary { host:app } }
 }
 Item {visible:page==="flow"&&!app.waveActive;anchors.fill:parent
  PathView {id:coverFlow;objectName:app.waveActive?"QueueFlow":"CloudCoverFlow";x:0;y:84;width:480;height:520;clip:true;model:app.visible&&page==="flow"&&!app.waveActive?rows:[];pathItemCount:7;preferredHighlightBegin:0.5;preferredHighlightEnd:0.5;highlightRangeMode:PathView.StrictlyEnforceRange;snapMode:PathView.SnapToItem;dragMargin:200;flickDeceleration:1200;maximumFlickVelocity:1500;highlightMoveDuration:260
   path:Path {startX:app.flowVertical?240:10;startY:app.flowVertical?-20:268
    PathAttribute {name:"turn";value:80}PathAttribute {name:"size";value:0.55}PathAttribute {name:"depth";value:0}
    PathLine {x:app.flowVertical?240:66;y:app.flowVertical?90:268}PathPercent {value:0.4}PathAttribute {name:"turn";value:74}PathAttribute {name:"size";value:0.72}PathAttribute {name:"depth";value:2}
    PathLine {x:240;y:268}PathPercent {value:0.5}PathAttribute {name:"turn";value:0}PathAttribute {name:"size";value:1}PathAttribute {name:"depth";value:10}
    PathLine {x:app.flowVertical?240:414;y:app.flowVertical?446:268}PathPercent {value:0.6}PathAttribute {name:"turn";value:-74}PathAttribute {name:"size";value:0.72}PathAttribute {name:"depth";value:2}
    PathLine {x:app.flowVertical?240:470;y:app.flowVertical?556:268}PathPercent {value:1}PathAttribute {name:"turn";value:-80}PathAttribute {name:"size";value:0.55}PathAttribute {name:"depth";value:0}
   }
   delegate:Item {id:flowCard;width:304;height:318;scale:PathView.size||1;z:PathView.depth||0;rotation:(1-Math.abs(turnAngle)/80)*(app.flowVertical?6:-5)
    // PathView assigns its custom attributes after delegate creation.
    readonly property real turnAngle:PathView.turn||0
    transform:Rotation {origin.x:152;origin.y:152;axis.x:app.flowVertical?1:0;axis.y:app.flowVertical?0:1;axis.z:0;angle:flowCard.turnAngle}
    Rectangle {x:3;y:7;width:304;height:306;color:"#33000000";radius:4}
    Rectangle {width:304;height:304;color:"#50464f";Loader {anchors.centerIn:parent;width:50;height:50;sourceComponent:glyph;property string symbol:"music"}}
    // On long queues keep only the seven live delegates, not every passed jacket in Qt's image cache.
    Image {objectName:"CloudQueueArt"+index;width:304;height:304;cache:coverFlow.count<=20;source:art(modelData.id);fillMode:Image.PreserveAspectCrop;asynchronous:true;sourceSize.width:256;sourceSize.height:256;onStatusChanged:if(status===Image.Error)queueArtRetry(modelData.id)}
    Rectangle {y:304;width:304;height:14;color:index%3===0?"#b99066":index%3===1?"#9f687f":"#758f9d";Text {font.family:app.uiFont;anchors.centerIn:parent;width:286;text:modelData.name;color:"white";font.pixelSize:10;elide:Text.ElideRight;horizontalAlignment:Text.AlignHCenter}}
    MouseArea {objectName:"CloudFlowCard"+index;anchors.fill:parent;onClicked:{if(coverFlow.currentIndex===index)playFlow(index);else coverFlow.currentIndex=index;}}
   }
  }
  Text {font.family:app.uiFont;x:32;y:620;width:416;text:flowSong.name;color:primary;font.pixelSize:26;font.bold:true;horizontalAlignment:Text.AlignHCenter;elide:Text.ElideRight}
  Text {font.family:app.uiFont;x:32;y:658;width:416;text:flowSong.artist||"";textFormat:Text.PlainText;color:secondary;font.pixelSize:19;horizontalAlignment:Text.AlignHCenter;elide:Text.ElideRight}
  Rectangle {x:156;y:708;width:168;height:52;radius:26;color:"#25ffffff";border.width:1;border.color:"#20ffffff";Text {font.family:app.uiFont;anchors.centerIn:parent;text:app.flowVertical?"切换横向浏览":"切换纵向浏览";color:primary;font.pixelSize:18}MouseArea {objectName:app.waveActive?"QueueFlowOrientation":"CloudFlowOrientation";anchors.fill:parent;onClicked:app.flowVertical=!app.flowVertical}}
 }
 property bool cachedList:page==="list"&&listing==="cached"
 property bool localList:page==="list"&&listing==="local"
 property bool localAlbumOpen:false
 property var localAlbums:[]
 property string localAlbumName:""
 property bool localAlbumList:localList&&!localAlbumOpen
 property bool batchList:page==="list"&&(listing==="playlist"||listing==="favorites")
 property bool playlistList:page==="list"&&listing==="playlists"
 property bool albumList:page==="list"&&listing==="albums"
 property bool selectingCache:false
 property var selectedCacheIds:[]
 property var cachePrompt:null
 property var cacheBatch:sessionData.batch||({})
 property bool batchRunning:!!cacheBatch.running
 property bool showBatch:!!cacheBatch.status&&(cachedList||batchList||playlistList)&&!selectingCache
 property bool selectedPage:{
  if(!rows.length||!selectingCache||selectedCacheIds.length<Math.min(rows.length,500))return false;
  if(rows.catalog||rows.length>500)return true;
  var ids={};
  for(var j=0;j<selectedCacheIds.length;j++)ids[selectedCacheIds[j]]=true;
  for(var i=0;i<Math.min(rows.length,500);i++)if(!ids[rows[i].id])return false;
  return true;
 }
 onCachedListChanged:if(!cachedList)exitCacheSelection()
 function exitCacheSelection(){catalogJob=null;selectingCache=false;selectedCacheIds=[];}
 function toggleCacheId(id){
  if(catalogJob||!id)return;
  var ids=selectedCacheIds.slice(),key=String(id),at=ids.indexOf(key);
  if(at>=0)ids.splice(at,1);
  else if(ids.length<500)ids.push(key);
  else notice="一次最多选择 500 首";
  selectedCacheIds=ids;
 }
 function toggleCachePage(){
  if(catalogJob||!selectingCache)return;
  if(rows.catalog){
   if(!catalogWindow||catalogWindow.failed||!rows.length)return;
   if(selectedPage){selectedCacheIds=[];notice="";return;}
   // The explicit select-all operation needs only IDs. Publish atomically
   // after the last reply; cancelling never exposes a partial selection.
   var seen={};
   for(var j=0;j<selectedCacheIds.length;j++)seen[selectedCacheIds[j]]=true;
   catalogJob={ids:selectedCacheIds.slice(),seen:seen,next:0,stop:Math.min(500,rows.length)};
   catalogDispatch.restart();return;
  }
  // Cap destructive actions at the service's explicit 500-track guard.
  if(rows.length>500&&selectedPage){selectedCacheIds=[];notice="";return;}
  var remove=selectedPage,before={},ids=[],i;
  for(i=0;i<Math.min(500,rows.length);i++)before[rows[i].id]=true;
  for(i=0;i<selectedCacheIds.length;i++){
   var key=selectedCacheIds[i];
   if(!remove||!before[key])ids.push(key);
   delete before[key];
  }
  if(!remove){
   for(i=0;i<rows.length&&ids.length<500;i++)if(before[rows[i].id])ids.push(String(rows[i].id));
   if(rows.length>500)notice="一次最多选择 500 首";
  }
  selectedCacheIds=ids;
 }
 function requestRemoval(track){
  if(catalogJob||track&&!track.id)return;
  if(batchRunning){notice="请先停止批量缓存再删除";return;}
  var ids=track?[String(track.id)]:selectedCacheIds.slice();
  if(!ids.length||pending||sessionData.busy)return;
  cachePrompt={kind:"delete",ids:ids,title:track?track.name:"已选 "+ids.length+" 首歌曲"};
 }
 function offerBatch(list,title,count){
  if(pending||sessionData.busy||batchRunning)return;
  if(!networkConnected){notice="请先连接 WiFi，再缓存歌单";return;}
  if(!list&&listing!=="favorites"){notice="歌单信息不完整，请重新打开";return;}
  cachePrompt={kind:"batch",list:String(list||""),title:title,count:count};
 }
 function offerCurrentCache(){
  if(!song.id||pending||sessionData.busy||batchRunning)return;
  if(!networkConnected){notice="请先连接 WiFi，再缓存当前歌曲";return;}
  cachePrompt={kind:"track",title:song.name||"当前歌曲",count:1};
 }
 function confirmCachePrompt(){
  var p=cachePrompt;
  cachePrompt=null;
  if(!p||pending||sessionData.busy)return;
  if(p.kind==="delete")action("delete-cache","",{ids:p.ids,offset:offset,confirm:true});
  else if(p.kind==="track")action("cache-current","",{confirm:true});
  else if(p.kind==="db")action("sony-db-update","",{confirm:true});
  else action("cache-batch",p.list,{confirm:true});
 }
 function batchCaption(b){
  var labels={"reading":"正在读取歌单","waiting":"等待播放缓冲完成","memory":"内存紧张，稍后自动继续","saving":"正在保存","media":"正在补齐封面和歌词","downloading":"正在缓存","stopping":"正在完成当前保存","cancelled":"已停止缓存","done":"批量缓存完成","space":"存储空间不足","storage":"保存失败，请检查存储","network":"下载中断，请检查网络","list-error":"歌单读取失败，请重试"};
  return (labels[b.status]||"批量缓存")+(b.running&&b.title&&(b.status==="saving"||b.status==="downloading"||b.status==="media")?" · "+b.title:"");
 }
 function batchCount(b){return (b.saved||0)+(b.skipped||0)+(b.failed||0);}
 function batchProgress(b){
  if(!b||!b.total)return 0;
  var done=(b.saved||0)+(b.skipped||0)+(b.failed||0),frac=0;
  if(b.running){
   if(b.status==='downloading')frac=Math.max(0,Math.min(1,(b.percent||0)/100));
   else if(b.status==='saving'||b.status==='media'||b.status==='stopping')frac=1;
  }
  return Math.max(0,Math.min(1,(done+frac)/b.total));
 }
 function batchSummary(b){
  var pct=b.total?'  '+Math.round(batchProgress(b)*100)+'%':'';
  return (b.total?batchCount(b)+' / '+b.total+'  ·  ':'')+'新增 '+(b.saved||0)+'  跳过 '+(b.skipped||0)+'  失败 '+(b.failed||0)+pct;
 }
 // The ListView models a count. Keep one generation, not a JS object per
 // track. Fixed-size slots cover a list viewport, or five independent lanes
 // straddling two blocks each, plus the focused jacket.
 readonly property int catalogBlock:8
 property int catalogRevision:0
 property var catalogJob:null
 property bool catalogReading:false
 property bool catalogRefreshTried:false
 property var catalogWindow:visible&&(cachedList||waveActive)&&rows.catalog?
     ({ticket:rows.catalog,count:rows.length,pages:[],stamp:0,wanted:[],active:-1,partial:null,failed:false}):null
 property var retainedWindow:null
 onCatalogWindowChanged:{
  // A pending request captures its window until completion or timeout.
  // Let stale callbacks keep only the identity, never the retired blocks.
  var old=retainedWindow;
  retainedWindow=catalogWindow;
  if(old&&old!==catalogWindow){
   old.failed=true;old.pages.length=0;old.wanted.length=0;
   old.partial=null;
  }
  if(!catalogWindow)catalogDispatch.stop();
 }
 Timer {id:catalogDispatch;interval:8;onTriggered:app.pumpCatalog()}
 // Coalesce rapid jumps. Never queue every row crossed by the scrollbar.
 Timer {id:catalogScroll;interval:results.moving?50:12;onTriggered:if(app.catalogWindow&&app.cachedList)app.requestViewport()}
 function requestViewport(){
  var bank=catalogWindow;
  if(!bank||!cachedList)return;
  bank.wanted.length=0;
  // Seven slots intersect at most two eight-row pages.
  var first=results.firstVisible,last=Math.min(bank.count-1,first+6);
  if(first>last)return;
  catalogRow(first,true);
  if(Math.floor(first/catalogBlock)!==Math.floor(last/catalogBlock))catalogRow(last,true);
 }
 function cancelCatalog(){
  catalogJob=null;
  catalogScroll.stop();
 }
 function catalogError(stale){
  cancelCatalog();
  if(catalogWindow)catalogWindow.failed=true;
  if(cachedList){
   exitCacheSelection();rows=[];total=0;
   if(stale&&!catalogRefreshTried){catalogRefreshTried=true;fetchCache();return;}
  }
  notice=stale?"缓存目录已更新，请重新打开本地下载":"缓存列表读取失败，请重试";
 }
 function readCatalog(ticket,count,openBrowser){
  cancelCatalog();
  if(typeof ticket!=="string"||!/^\d{1,31}$/.test(ticket)||count<0||count>1000000||count!==Math.floor(count)){
   catalogError(false);return;
  }
  var model={catalog:ticket,length:count};
  if(openBrowser){
   if(player.catalog!==ticket||player.catalogIndex<0||player.catalogIndex>=count){catalogError(true);return;}
   go("flow","封面浏览",model,"cached",player.catalogIndex);
  }else{
   offset=0;total=count;rows=model;results.positionViewAtBeginning();
   if(count>0)catalogScroll.restart();
  }
 }
 // A binding must not mutate recency or queue HTTP work while Qt creates
 // a delegate. Only explicit actions and the viewport timer request rows.
 function peekCatalogRow(index){
  var bank=catalogWindow,revision=catalogRevision;
  if(!bank||bank.ticket!==rows.catalog||index<0||index>=bank.count)return null;
  return catalogLookup(bank,index,true);
 }
 function catalogLookup(bank,index,peek){
  if(!bank||bank.failed)return null;
  for(var i=0;i<bank.pages.length;i++){
   var block=bank.pages[i],local=index-block.start;
   if(local>=0&&local<block.items.length){
    if(!peek)block.used=++bank.stamp;
    return block.items[local];
   }
  }
  return null;
 }
 // The player's Qt 5 QV4 can reallocate an array on a front insertion.
 // Keep hot pages in stable slots, including when straddling a page seam.
 function publishCatalogBlock(bank,block){
  var pages=bank.pages,cap=waveActive?12:3,oldest=0;
  block.used=++bank.stamp;
  for(var i=0;i<pages.length;i++){
   if(pages[i].start===block.start){pages[i]=block;return;}
   if(pages[i].used<pages[oldest].used)oldest=i;
  }
  pages[pages.length<cap?pages.length:oldest]=block;
 }
 function takeCatalogRequest(bank){
  var q=bank.wanted,start=q[0];
  for(var n=1;n<q.length;n++)q[n-1]=q[n];
  q.pop();return start;
 }
 function catalogRow(index,viewport){
  if(index<0||index>=rows.length)return null;
  if(!rows.catalog)return rows[index]||null;
  var bank=catalogWindow,revision=catalogRevision;
  if(!bank||bank.failed||bank.ticket!==rows.catalog)return null;
  var row=catalogLookup(bank,index);
  if(row)return row;
  if(!viewport&&cachedList&&results.moving){
   catalogScroll.start();
   return null;
  }
  var start=index-index%catalogBlock;
  if(bank.active!==start&&(!bank.partial||bank.partial.start!==start)&&bank.wanted.indexOf(start)<0){
   if(bank.wanted.length>=(waveActive?12:2))takeCatalogRequest(bank);
   bank.wanted.push(start);
   catalogDispatch.start();
  }
  return null;
 }
 function catalogReply(code,text,start,limit,count){
  if(code!==200)return null;
  try{
   var part=JSON.parse(text),items=part.items;
   if(part.offset!==start||part.total!==count||!Array.isArray(items)||
      !items.length||items.length>limit||start+items.length>count)return null;
   for(var i=0;i<items.length;i++)
    if(!items[i]||typeof items[i].id!=="string"||!/^\d{1,18}$/.test(items[i].id))return null;
   return items;
  }catch(e){return null;}
 }
 function pumpCatalog(){
  var bank=catalogWindow;
  if(catalogReading||!bank||bank.failed)return;
  var start=-1,limit=catalogBlock,job=null;
  if(bank.partial){
   start=bank.partial.start+bank.partial.items.length;
   limit=catalogBlock-bank.partial.items.length;
  }
  while(start<0&&bank.wanted.length){
   var candidate=takeCatalogRequest(bank);
   if(!catalogLookup(bank,candidate)){start=candidate;break;}
  }
  if(start<0&&catalogJob){
   job=catalogJob;start=job.next;limit=Math.min(32,job.stop-start);
  }
  if(start<0||start>=bank.count)return;
  bank.active=job?-1:start-start%catalogBlock;
  catalogReading=true;
  request("GET","catalog/"+bank.ticket+"/"+start+"/"+limit,null,function(code,text){
   catalogReading=false;bank.active=-1;
   // A callback may outlive navigation, deletion or a new generation.
   if(bank!==catalogWindow||bank.failed||(job&&job!==catalogJob)){if(catalogWindow)catalogDispatch.restart();return;}
   var items=catalogReply(code,text,start,limit,bank.count);
   if(!items){catalogError(code===409);return;}
   if(job){
    for(var i=0;i<items.length&&job.ids.length<500;i++){
     var id=items[i].id;
     if(!job.seen[id]){job.ids.push(id);job.seen[id]=true;}
    }
    job.next+=items.length;
    if(job.next>=job.stop||job.ids.length===500){
     selectedCacheIds=job.ids;catalogJob=null;
     if(bank.count>500)notice="一次最多选择 500 首";
    }
   }else{
    // A size-limited response can end early. Publish only a complete slot.
    var block=bank.partial;
    if(!block)block={start:start,items:items};
    else for(var k=0;k<items.length;k++)block.items.push(items[k]);
    var end=block.start+block.items.length;
    if(end<Math.min(bank.count,block.start+catalogBlock)){
     bank.partial=block;
    }else{
     bank.partial=null;
     publishCatalogBlock(bank,block);
     catalogRevision++;
    }
   }
   catalogDispatch.restart();
  });
 }
 function applyCacheResult(k,r){
  try{
   var cache=JSON.parse(r);
   cachedCount=cache.total||0;cachedBytes=cache.bytes||0;
   if(visible&&cachedList){
    if(cache.catalog!==undefined)readCatalog(cache.catalog,cachedCount,false);
    else{cancelCatalog();rows=cache.items||[];total=cachedCount;offset=cache.offset||0;results.positionViewAtBeginning();}
   }
   if(k==="delete-cache"){
    exitCacheSelection();
    notice="已删除 "+(cache.removed||0)+" 首"+(cache.protected?" · 播放或预加载中跳过 "+cache.protected+" 首":"")+(cache.failed?" · 失败 "+cache.failed+" 首":"");
   }else if(k==="clear-cache")notice=cache.failed?"部分缓存未能清除，请检查存储后重试":"临时缓存已清除，歌曲已保留";
  }catch(e){notice="缓存列表读取失败，请重试";}
 }
 property bool playerMenu:false
 property bool analysisOpen:false
 property var analysisSony:null
 function openAnalyzer(provider){
  if(analysisOpen)return;
  analysisSony=provider;
  analysisOpen=true;
 }
 function closeAnalyzer(){analysisOpen=false;analysisSony=null;}
 function fetchAnalysis(panel,tab,health){
  request("GET",health?"analysis-health":"analysis/"+tab,null,function(code,text){
   if(panel&&analyzerLoader.item===panel){
    if(health)panel.healthReply(code,text);
    else panel.reply(code,text,tab);
   }
  });
 }
 onVisibleChanged:{if(visible)readBattery();if(analysisOpen&&visible===!!analysisSony)closeAnalyzer();if(!visible){
  actionQueue=[];cancelCatalog();cacheFetchPending=false;cachePrompt=null;exitCacheSelection();
  history=[];if(rows.catalog)rows=[];
 }}
 Loader {
  id:analyzerLoader;objectName:"AnalyzerLoader"
  parent:app.analysisSony?app.parent:app
  width:480;height:800;z:185
  active:app.analysisOpen&&(app.visible||!!app.analysisSony)
  sourceComponent:Component { Analyzer { host:app;sony:app.analysisSony;onDismissed:app.closeAnalyzer() } }
 }
 Rectangle {anchors.fill:parent;visible:playerMenu;z:28;color:curtain
  MouseArea {anchors.fill:parent;onClicked:playerMenu=false}
  Rectangle {x:16;y:352;width:448;height:428;radius:28;color:sheetInk;border.color:menuEdge;border.width:1
   MouseArea {anchors.fill:parent}
   Rectangle {x:201;y:14;width:46;height:5;radius:3;color:"#68ffffff"}
   Column {x:16;y:30;width:416;spacing:4
   Repeater {model:["播放队列","歌词","封面浏览","音量","取消"]
    Rectangle {width:416;height:60;radius:app.groupRadius;color:choice.pressed?menuPressed:index===4?menuSurface:"transparent"
      Loader {visible:index!==4;x:18;y:16;width:28;height:28;sourceComponent:glyph;property string symbol:["queue","lyrics","coverflow","volume","close"][index];property color ink:accent}
      Text {font.family:app.uiFont;x:index===4?0:64;width:index===4?416:310;horizontalAlignment:index===4?Text.AlignHCenter:Text.AlignLeft;anchors.verticalCenter:parent.verticalCenter;text:modelData;color:primary;font.pixelSize:app.rowType}
      Rectangle {x:64;y:59;width:334;height:1;color:line;visible:index<4}
      MouseArea {id:choice;anchors.fill:parent;onClicked:{playerMenu=false;if(index===0){go("queue","播放队列");rows=sessionData.queue||[];}else if(index===1)go("lyrics","歌词");else if(index===2)openFlow();else if(index===3)showVolume(player.volume);}}}
   }
   }
  }
 }
 // A single persistent mini-player, never duplicated in the header.
 Rectangle {id:miniPlayer;objectName:"CloudMiniPlayer";x:20;y:app.coverList?704:658;width:440;height:72;radius:36;border.width:1;border.color:menuEdge;color:sheetInk;visible:!app.selectingCache&&(!fullscreen||app.coverList)&&song.id!==""
  Image {objectName:"CloudMiniArt";x:14;y:10;width:52;height:52;rotation:-7;cache:false
   source:visible&&(!results.indexed||results.coversAllowed)?art(song.id):""
   fillMode:Image.PreserveAspectCrop;asynchronous:true;sourceSize.width:48;sourceSize.height:48}
  Text {font.family:app.uiFont;x:80;y:13;width:245;text:song.name||"未知歌曲";textFormat:Text.PlainText;color:primary;font.pixelSize:21;elide:Text.ElideRight}
  Text {font.family:app.uiFont;x:80;y:42;width:245;textFormat:Text.PlainText;text:(song.artist||"")+(song.album?" · "+song.album:"")+(player.offline?" · 离线":"");color:secondary;font.pixelSize:17;elide:Text.ElideRight}
  MouseArea {x:0;y:0;width:340;height:64;onClicked:openFromCapsule()}
  Loader {x:328;y:14;width:44;height:44;sourceComponent:glyph;property string symbol:(player.running||player.waiting)&&!player.paused?"pause":"play";MouseArea {anchors.fill:parent;onClicked:action("toggle")}}
  Loader {x:382;y:14;width:42;height:44;sourceComponent:glyph;property string symbol:"next";MouseArea {anchors.fill:parent;onClicked:action("next")}}
 }
 Rectangle {id:tabBar;objectName:"CloudTabBar";x:0;y:730;width:480;height:70;color:"transparent";visible:!fullscreen;clip:true
  Rectangle {anchors.fill:parent;color:"#2615131f"}
  Rectangle {width:480;height:1;color:line}
  Row {anchors.fill:parent;Repeater {model:[{label:"音乐",icon:"music"},{label:"搜索",icon:"search"},{label:"我的",icon:"library"},{label:"设置",icon:"settings"}]
   Item {width:120;height:70;Rectangle {x:31;y:4;width:58;height:36;radius:18;color:"#189ce5d3";visible:tab===index}Loader {x:45;y:7;width:30;height:30;sourceComponent:glyph;property string symbol:modelData.icon;property color ink:tab===index?accent:muted}
    Text {font.family:app.uiFont;y:42;width:120;text:modelData.label;color:tab===index?accent:muted;horizontalAlignment:Text.AlignHCenter;font.pixelSize:17}
    MouseArea {anchors.fill:parent;onClicked:chooseTab(index)}
   }
  }}
 }
 Rectangle {objectName:"CloudOutputToast";x:24;y:fullscreen?110:592;width:432;height:58;radius:app.groupRadius;z:39;color:sheetInk;border.width:1;border.color:menuEdge;visible:outputToast!==""&&!decision.visible
  Text {anchors.centerIn:parent;width:404;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:20;color:primary;text:outputToast;elide:Text.ElideRight}
 }
 Rectangle {x:24;y:fullscreen?102:Math.min(598,(song.id?650:710)-height);width:432;height:noticeText.implicitHeight+24;radius:app.groupRadius;color:sheetInk;border.width:1;border.color:menuEdge;visible:notice!==""&&!decision.visible&&!outputToast
  Text {font.family:app.uiFont;id:noticeText;x:18;y:12;width:396;textFormat:Text.PlainText;text:notice;color:primary;font.pixelSize:20;wrapMode:Text.Wrap}
  MouseArea {anchors.fill:parent;onClicked:notice=""}
 }
 Rectangle {x:170;y:90;width:140;height:34;radius:17;color:sheetInk;border.width:1;border.color:menuEdge;visible:((!!sessionData.busy&&!pageLoadAbandoned)||!!catalogJob)&&page!=="headphones"&&(!dailyList||rows.length>0)
  Text {font.family:app.uiFont;anchors.centerIn:parent;text:"正在加载";color:primary;font.pixelSize:18}
 }
 Rectangle {
  visible:app.selectingCache&&app.cachedList;x:18;y:698;width:444;height:82;radius:30;z:9
  color:sheetInk;border.width:1;border.color:menuEdge
  MouseArea {anchors.fill:parent}
  Text {x:18;height:82;width:144;verticalAlignment:Text.AlignVCenter;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:21;color:primary;text:app.selectedPage?"取消全选":rows.length>500?"选满 500 首":"全选"
   MouseArea {objectName:"CloudSelectPage";anchors.fill:parent;onClicked:app.toggleCachePage()}
  }
  Rectangle {x:184;y:12;width:244;height:58;radius:29;color:deleteTap.pressed?menuPressed:dangerWash;opacity:deleteTap.enabled?1:.5
   Text {anchors.centerIn:parent;color:dangerInk;font.family:app.uiFont;font.bold:true;font.pixelSize:21;text:"删除所选  "+selectedCacheIds.length}
   MouseArea {id:deleteTap;objectName:"CloudDeleteSelected";anchors.fill:parent;enabled:!app.catalogJob&&!!app.selectedCacheIds.length&&!pending&&!sessionData.busy;onClicked:app.requestRemoval(null)}
  }
 }
 // A single confirmation sheet. The subject stays bound to the item that
 // opened it, even if a new status arrives before the second tap.
 Rectangle {
  id:decision;visible:!!app.cachePrompt||!!app.forgetTarget||app.clearCacheConfirm;anchors.fill:parent;color:curtain;z:32
  property var prompt:app.cachePrompt||({})
  property bool forgetting:!!app.forgetTarget
  property bool clearing:app.clearCacheConfirm
  property bool removing:prompt.kind==="delete"
  property bool track:prompt.kind==="track"
  property bool db:prompt.kind==="db"
  property bool destructive:forgetting||clearing||removing
  function dismiss(){app.forgetTarget=null;app.clearCacheConfirm=false;app.cachePrompt=null;}
  function accept(){
   if(forgetting)app.confirmForget();
   else if(clearing)app.clearPlaybackCache();
   else app.confirmCachePrompt();
  }
  MouseArea {anchors.fill:parent;onClicked:decision.dismiss()}
  Rectangle {
   x:16;y:decision.forgetting?440:410;width:448;height:decision.forgetting?340:370;radius:28;color:sheetInk;border.width:1;border.color:menuEdge
   MouseArea {anchors.fill:parent}
   Rectangle {x:201;y:14;width:46;height:5;radius:3;color:"#68ffffff"}
   Text {x:24;y:36;color:primary;font.family:app.uiFont;font.bold:true;font.pixelSize:app.titleType
    text:decision.forgetting?"忘记此网络？":decision.clearing?"清除临时缓存？":decision.removing?"删除本地歌曲？":decision.track?"缓存当前歌曲？":decision.db?"更新原生播放器曲库？":"缓存全部歌曲？"}
   Text {objectName:"CloudConfirmSubject";x:24;y:85;width:400;elide:Text.ElideRight;textFormat:Text.PlainText;color:primary;font.family:app.uiFont;font.pixelSize:22
    text:decision.forgetting?app.forgetTarget.name:decision.clearing?app.folderLabel(sessionData.downloadFolder||"NetEase"):decision.prompt.title||""}
   Text {x:24;y:131;width:400;color:secondary;font.family:app.uiFont;font.pixelSize:19;wrapMode:Text.Wrap;lineHeight:1.2
    text:decision.forgetting?
     (app.networkConnected?"将断开 WiFi，":"")+"不再自动连接此网络。保留网易云登录。":
     decision.clearing?"将停止播放并清除临时下载文件。已保存的歌曲、旧版缓存、账号和收藏都会保留。":
     decision.removing?"同时删除 MUSIC/NetEase 中对应的歌曲，更新 Sony 音乐库后生效。保留网易云收藏，跳过播放或预加载中的歌曲。":
     decision.track?"将当前歌曲下载到本地下载。当前音质："+qualityName(sessionData.quality||"default")+"\n同时补齐封面和歌词；使用网络流量，缓存期间保持连接。":
     decision.db?"将在线刷新原生播放器曲库，不会重启设备。扫描完成后新下载的歌曲才会出现在原生播放器中。":
     (decision.prompt.count?"共 "+decision.prompt.count+" 首 · ":"")+qualityName(sessionData.quality||"default")+"\n同时缓存封面和歌词，已有歌曲只补缺项。使用网络流量，退出后停止，已存歌曲保留。"}
   Item {x:22;y:parent.height-93;width:404;height:66
    Repeater {model:2
     Rectangle {x:index*208;width:196;height:66;radius:app.groupRadius;color:confirmHit.pressed?menuPressed:index===0?menuSurface:decision.destructive?dangerWash:accent;border.color:menuEdge;border.width:1
      Text {anchors.centerIn:parent;text:index===0?"取消":decision.forgetting?"确认忽略":decision.clearing?"停止并清除":decision.removing?"确认删除":decision.db?"开始更新":"开始缓存";color:index===0?primary:decision.destructive?dangerInk:baseInk;font.family:app.uiFont;font.pixelSize:22;font.bold:index===1}
      MouseArea {id:confirmHit;objectName:decision.forgetting?(index===1?"CloudForgetConfirm":"CloudForgetCancel"):decision.clearing?(index===1?"CloudClearConfirm":"CloudClearCancel"):(index===1?"CloudCacheConfirm":"CloudCacheCancel");anchors.fill:parent;onClicked:if(index)decision.accept();else decision.dismiss()}
     }
    }
   }
  }
 }
 property var selectedSong: ({})
 Rectangle {anchors.fill:parent;color:curtain;visible:modal;z:10;MouseArea {anchors.fill:parent;onClicked:modal=false}
  Rectangle {x:16;y:508;width:448;height:272;radius:28;color:sheetInk;border.color:menuEdge;border.width:1
   MouseArea {anchors.fill:parent}
   Column {x:16;y:16;width:416;spacing:8
   Rectangle {width:44;height:5;radius:3;color:"#68ffffff";anchors.horizontalCenter:parent.horizontalCenter}
   Repeater {model:["下一首播放","收藏歌曲","取消"]
    Rectangle {width:416;height:70;radius:app.groupRadius;color:songChoice.pressed?menuPressed:index===2?menuSurface:"transparent";Text {font.family:app.uiFont;anchors.centerIn:parent;text:modelData;color:primary;font.pixelSize:app.rowType}
     MouseArea {id:songChoice;anchors.fill:parent;onClicked:{modal=false;if(index===0){action("enqueue","",{song:selectedSong});}else if(index===1)action("like",selectedSong.id);}}
    }
    }
   }
  }
 }
 // Opaque touch keyboard; composition and candidates stay above the letter rows.
 Rectangle {id:keyboardPanel;objectName:"CloudKeyboard";x:0;y:320;width:480;height:480;color:baseInk;visible:keyboard;z:40
  MouseArea {anchors.fill:parent;onWheel:wheel.accepted=true}
  Rectangle {width:parent.width;height:1;color:menuEdge}
  Rectangle {x:12;y:12;width:392;height:48;radius:8;color:menuSurface
   TextInput {font.family:app.uiFont;id:editor;objectName:"CloudKeyboardEditor";x:12;y:7;width:368;height:34;color:primary;selectionColor:"#39796f";font.pixelSize:25;text:app.wifiPasswordMode?app.wifiPasswordText:(app.pageJumpMode?app.pageJumpText:searchText.text);echoMode:app.wifiPasswordMode?TextInput.Password:TextInput.Normal;maximumLength:app.wifiPasswordMode?63:(app.pageJumpMode?4:120);clip:true;selectByMouse:true
    onTextChanged:{
     if(app.wifiPasswordMode)app.wifiPasswordText=text;
     else if(app.pageJumpMode)app.pageJumpText=text;
     else searchText.text=text;
    }
    onAccepted:if(app.wifiPasswordMode)app.submitWifiPassword();else if(app.pageJumpMode)app.submitPageInput();else submitSearch()
    Keys.onPressed:{
     if(event.key===Qt.Key_Backspace){keyboardBackspace();event.accepted=true;}
     else if(event.key===Qt.Key_Space&&composing){if(candidates.length)commit(0);else finishComposition();event.accepted=true;}
     else if(event.key===Qt.Key_Escape){app.closeKeyboard();event.accepted=true;}
     else if(event.text&&!(event.modifiers&(Qt.ControlModifier|Qt.MetaModifier|Qt.AltModifier))&&event.key!==Qt.Key_Return&&event.key!==Qt.Key_Enter){
      if(app.pageJumpMode){if(/^[0-9]$/.test(event.text))editor.insert(editor.cursorPosition,event.text);event.accepted=true;}
      else{typeKey(event.text);event.accepted=true;}
     }
    }
   }
  }
  Rectangle {x:412;y:10;width:56;height:52;radius:8;color:hideKey.pressed?menuPressed:menuSurface
   Loader {anchors.centerIn:parent;width:26;height:26;sourceComponent:glyph;property string symbol:"down"}
   MouseArea {id:hideKey;objectName:"CloudKeyboardHide";anchors.fill:parent;onClicked:app.closeKeyboard()}
  }
  Text {objectName:"CloudComposition";x:16;y:69;width:448;height:29;text:app.pageJumpMode?("输入 1–"+Math.max(1,Math.ceil(total/app.listPageSize))+" 的页码"):(app.wifiPasswordMode?("WiFi 密码 · "+(app.wifiTarget||"")):(composing?composingLabel:(chinese?"输入连续拼音，轻点候选词":"英文输入")));color:composing?"#ffffff":secondary;font.family:app.uiFont;font.pixelSize:22;elide:Text.ElideLeft}
  Row {objectName:"CloudCandidates";x:12;y:104;spacing:4;visible:!app.wifiPasswordMode&&!app.pageJumpMode
   Repeater {model:6
    Rectangle {width:index===0||index===5?40:89;height:60;radius:7;color:candidateHit.pressed?menuPressed:menuSurface
     property int candidateIndex:candidatePage*4+index-1
     Text {font.family:app.uiFont;anchors.centerIn:parent;width:parent.width-8;horizontalAlignment:Text.AlignHCenter;text:index===0?"‹":index===5?"›":(candidateIndex>=0&&candidateIndex<candidates.length?candidates[candidateIndex].text:"");color:candidateHit.enabled?primary:"#646a75";font.pixelSize:25;minimumPixelSize:16;fontSizeMode:Text.HorizontalFit;elide:Text.ElideRight}
     MouseArea {id:candidateHit;objectName:"CloudCandidate"+index;anchors.fill:parent;enabled:index===0?candidatePage>0:index===5?(candidatePage+1)*4<candidates.length:candidateIndex>=0&&candidateIndex<candidates.length
      onClicked:{if(index===0)candidatePage--;else if(index===5)candidatePage++;else commit(index-1);}
     }
    }
   }
  }
  Column {x:5;y:178;spacing:6
   Repeater {model:numbers?["1234567890","-/:;()$&@\"",".,?!'_"]:["qwertyuiop","asdfghjkl","zxcvbnm'"]
    Row {x:(470-modelData.length*47)/2;height:56;spacing:3
     Repeater {model:modelData.split("")
      Rectangle {width:44;height:56;radius:6;color:keyHit.pressed?menuPressed:panelInk
       Text {font.family:app.uiFont;anchors.centerIn:parent;text:caps?modelData.toUpperCase():modelData;color:primary;font.pixelSize:25}
       MouseArea {id:keyHit;objectName:"CloudKey_"+modelData;anchors.fill:parent;onClicked:typeKey(caps?modelData.toUpperCase():modelData)}
      }
     }
    }
   }
   Row {height:58;spacing:5;Repeater {model:app.pageJumpMode?["退格","跳转"]:["123","语言","空格","退格","搜索"]
    Rectangle {width:app.pageJumpMode?(index===1?200:120):(index===2?130:80);height:58;radius:8;color:controlHit.pressed?menuPressed:(app.pageJumpMode?index===1:index===4)?accent:panelInk
     Text {font.family:app.uiFont;anchors.centerIn:parent;text:app.pageJumpMode?modelData:(index===1?(app.wifiPasswordMode?(caps?"小写":"大写"):(chinese?"中 / 英":"英 / 中")):index===4&&app.wifiPasswordMode?"连接":modelData);color:(app.pageJumpMode?index===1:index===4)?baseInk:primary;font.pixelSize:index===1?18:22}
     MouseArea {id:controlHit;objectName:"CloudKeyboardControl"+index;anchors.fill:parent;onClicked:{if(app.pageJumpMode){if(index===0)keyboardBackspace();else app.submitPageInput();}else if(index===0)numbers=!numbers;else if(index===1){if(app.wifiPasswordMode)caps=!caps;else{finishComposition();chinese=!chinese;}}else if(index===2){if(composing){if(candidates.length)commit(0);else finishComposition();}else editor.insert(editor.cursorPosition," ");}else if(index===3)keyboardBackspace();else if(app.wifiPasswordMode)app.submitWifiPassword();else submitSearch();}}
    }
   }}
  }
  Text {x:16;y:442;text:app.pageJumpMode?("输入 1–"+Math.max(1,Math.ceil(total/app.listPageSize))+" 的页码"):(composing?(candidatePage+1)+" / "+Math.max(1,Math.ceil(candidates.length/4))+" 页":(chinese?"中文 · 连续拼音":"English"));font.family:app.uiFont;font.pixelSize:17;color:secondary}
 }
 Rectangle {id:coverView;objectName:"ZX300FullCover";anchors.fill:parent;z:35;color:"#000000";visible:coverMode
  opacity:coverMode?1:0
  Behavior on opacity {NumberAnimation {duration:160}}
  Item {id:fullJacketSlot;width:480;height:480;anchors.centerIn:parent}
  Image {id:fullArt;objectName:"CloudFullArt";anchors.fill:parent;cache:false;source:visible&&!app.playerBoundedArt?art(song.id):"";fillMode:Image.PreserveAspectFit;asynchronous:true;sourceSize.width:360;sourceSize.height:360;opacity:status===Image.Ready?1:0}
  readonly property int jacketStatus:app.playerBoundedArt?catalogCover.status:fullArt.status
  Text {font.family:app.uiFont;anchors.centerIn:parent;visible:coverView.jacketStatus!==Image.Ready;text:sessionData.artState==="failed"?"封面暂不可用":app.playerBoundedArt&&catalogCover.pressure===2&&!catalogCover.checking?"等待封面加载条件":"正在加载封面";color:secondary;font.pixelSize:24}
  MouseArea {anchors.fill:parent;onClicked:app.coverMode=false}
  Rectangle {x:140;y:630;width:200;height:56;radius:4;color:"#25272b";visible:coverView.jacketStatus===Image.Error&&sessionData.artState==="failed"
   Text {font.family:app.uiFont;anchors.centerIn:parent;text:"重试封面";color:primary;font.pixelSize:22}
   MouseArea {anchors.fill:parent;onClicked:{app.artRequested="";app.ensureArt();}}
  }
  Rectangle {x:12;y:20;width:52;height:52;radius:26;color:"#aa181b21"
   Loader {anchors.centerIn:parent;width:28;height:28;sourceComponent:glyph;property string symbol:"down"}
   MouseArea {anchors.fill:parent;onClicked:app.coverMode=false}
  }
 }
 MouseArea {objectName:"CloudVolumeBackdrop";anchors.fill:parent;z:37;visible:app.volumeVisible&&!app.waveWide;onClicked:app.closeVolumePanel()}
 Rectangle {id:volumePopup;objectName:"ZX300VolumePopup";x:12;y:12;width:456;height:192;z:38;radius:app.groupRadius;color:"#d9353535";border.width:1;border.color:"#4dffffff"
  visible:app.volumeVisible&&!app.waveWide;opacity:app.volumeVisible?1:0
  Behavior on opacity {NumberAnimation {duration:100}}
  Rectangle {anchors.fill:parent;radius:parent.radius;gradient:Gradient {GradientStop {position:0.0;color:"#1cffffff"} GradientStop {position:0.35;color:"#00ffffff"} GradientStop {position:1.0;color:"#00000000"}}}
  Loader {anchors.fill:parent;sourceComponent:frostTexture;active:parent.visible}
  Loader {x:18;y:13;width:28;height:28;sourceComponent:glyph;property string symbol:"volume";property color ink:primary}
  Text {font.family:app.uiFont;x:58;y:15;text:"音量";color:primary;font.pixelSize:22}
  Text {font.family:app.uiFont;x:338;y:15;width:96;horizontalAlignment:Text.AlignRight;text:app.popupVolume+" / 120";color:primary;font.pixelSize:22}
  Rectangle {x:24;y:56;width:408;height:4;color:menuEdge;Rectangle {width:parent.width*app.popupVolume/120;height:4;color:accent}}
  MouseArea {objectName:"CloudVolumePanelHit";anchors.fill:parent}
  MouseArea {x:0;y:42;width:parent.width;height:30;property double lastSend:0
   function change(x){var v=Math.round(Math.max(0,Math.min(1,(x-24)/408))*120);app.showVolume(v);app.action("volume","",{value:v});lastSend=Date.now();}
   onPressed:change(mouse.x);onPositionChanged:if(pressed&&Date.now()-lastSend>100)change(mouse.x);onReleased:change(mouse.x)
  }
  Row {x:24;y:72;width:408;height:86
   Item {width:102;height:86
    Loader {objectName:"CloudOutputGlyph";anchors.horizontalCenter:parent.horizontalCenter;y:0;width:36;height:36;sourceComponent:glyph;property string symbol:app.sessionData.audioOutput==="sony-bluetooth"||app.sessionData.audioOutput==="pan-bluetooth"?"bluetooth":"volume";property color ink:primary}
    Text {objectName:"CloudOutputLabel";font.family:app.uiFont;y:46;width:102;horizontalAlignment:Text.AlignHCenter;font.pixelSize:15;color:secondary;text:app.sessionData.audioOutput==="balanced"?"4.4 mm":app.sessionData.audioOutput==="sony-bluetooth"||app.sessionData.audioOutput==="pan-bluetooth"?"蓝牙":"3.5 mm"}
    MouseArea {objectName:"CloudOutputShortcut";anchors.fill:parent;onClicked:{app.closeVolumePanel();app.outputMenu=!app.outputMenu;}}
   }
   Item {width:102;height:86
    Loader {anchors.horizontalCenter:parent.horizontalCenter;y:0;width:36;height:36;sourceComponent:glyph;property string symbol:"wifi";property color ink:app.networkConnected?accent:secondary}
    Text {font.family:app.uiFont;y:46;width:102;horizontalAlignment:Text.AlignHCenter;font.pixelSize:15;color:secondary;text:app.networkConnected?"已连接":"离线"}
    MouseArea {objectName:"CloudVolumeWifiShortcut";anchors.fill:parent;onClicked:{app.closeVolumePanel();app.go("connection","WiFi");}}
   }
   Item {width:102;height:86
    Canvas {id:popupCacheRing;objectName:"CloudVolumeCacheRing";anchors.horizontalCenter:parent.horizontalCenter;y:0;width:36;height:36
     property int pct:app.cachePercent
     property bool failed:app.cacheInfo.phase==="failed"
     property bool spinning:app.cachePending
     onPctChanged:requestPaint();onFailedChanged:requestPaint();onSpinningChanged:requestPaint();onVisibleChanged:if(visible)requestPaint()
     onPaint:{var c=app.paintContext(popupCacheRing);if(!c)return;c.reset();c.lineWidth=3;c.lineCap="round";c.strokeStyle="rgba(255,255,255,0.22)";c.beginPath();c.arc(18,18,14,0,Math.PI*2);c.stroke();c.strokeStyle=failed?app.dangerInk:app.accent;var span=spinning?Math.PI*.6:Math.max(0,Math.min(100,pct))*Math.PI*2/100;if(span>0){c.beginPath();c.arc(18,18,14,-Math.PI/2,-Math.PI/2+span);c.stroke();}}
    }
    Text {anchors.centerIn:popupCacheRing;font.family:app.uiFont;font.pixelSize:11;color:primary;text:app.cachePercent>=0?app.cachePercent+"%":"—"}
    Text {font.family:app.uiFont;y:46;width:102;horizontalAlignment:Text.AlignHCenter;font.pixelSize:15;color:secondary;text:app.cacheInfo.phase==="retrying"?"重试中":app.cacheInfo.phase==="failed"?"缓存失败":app.sessionData.audioReconnecting?"重连中":app.sessionData.outputSwitching?"切换中":app.cachePending?"连接中":app.cacheInfo.target==="next"?"下首":app.fillingAudio?"缓冲中":"当前"}
    MouseArea {objectName:"CloudCacheRingAction";anchors.fill:parent;enabled:app.mediaPage&&!!app.song.id&&!app.pending&&!app.sessionData.busy&&!app.batchRunning&&!app.coverMode&&!app.analysisOpen;onClicked:app.offerCurrentCache()}
   }
   Item {width:102;height:86
    Item {anchors.horizontalCenter:parent.horizontalCenter;y:6;width:40;height:24
     Rectangle {x:1;y:4;width:28;height:17;radius:3;color:"transparent";border.width:2;border.color:app.batteryLevel>=0?primary:secondary}
     Rectangle {x:30;y:9;width:3;height:7;radius:1;color:app.batteryLevel>=0?primary:secondary}
     Rectangle {x:5;y:8;width:Math.max(2,Math.round(20*(app.batteryLevel>=0?Math.min(100,app.batteryLevel):0)/100));height:9;radius:1;color:primary;visible:app.batteryLevel>=0}
    }
    Text {font.family:app.uiFont;y:46;width:102;horizontalAlignment:Text.AlignHCenter;font.pixelSize:15;color:secondary;text:app.batteryLevel>=0?app.batteryLevel+"%":"—"}
   }
  }
  Text {font.family:app.uiFont;x:24;y:160;width:408;horizontalAlignment:Text.AlignHCenter;font.pixelSize:13;color:secondary;text:"拖动滑块调节音量，轻点空白处收起"}
 }
 Rectangle {anchors.fill:parent;z:40;color:"#bb08090b";visible:!!sessionData.hold
  MouseArea {anchors.fill:parent}
  Text {font.family:app.uiFont;anchors.centerIn:parent;text:"请关闭 HOLD 后操作";color:primary;font.pixelSize:26}
 }
 // Edge swipe is resolved once on release and never competes with list drags.
 MouseArea {enabled:!app.waveWide;x:0;y:112;width:16;height:parent.height-112;z:30;property real startX:0;onPressed:startX=mouse.x;onReleased:{if(mouse.x-startX>65)history.length?back():closeApp();}}
 Timer {id:r257Timeout;interval:2500;onTriggered:app.r257Busy=false}
 Timer {interval:1000;running:app.visible&&(app.page==="player"||app.page==="effects");repeat:true;onTriggered:app.pollR257()}
 Timer {interval:500;running:app.visible;repeat:true;onTriggered:poll()}
 Timer {interval:2200;running:app.visible&&loginPolling;repeat:true;onTriggered:if(!sessionData.busy&&!pending)action("login-poll")}
 Item {anchors.fill:parent;z:40;visible:outputMenu
  Rectangle {anchors.fill:parent;color:curtain}
  MouseArea {anchors.fill:parent;onClicked:outputMenu=false}
  Rectangle {x:20;y:84;width:440;height:outputChoices.height+92;radius:app.groupRadius;color:sheetInk;border.color:menuEdge;border.width:1
   MouseArea {anchors.fill:parent}
   Text {x:20;y:18;font.family:app.uiFont;font.pixelSize:25;font.bold:true;color:primary;text:"音频输出"}
   Text {x:20;y:54;font.family:app.uiFont;font.pixelSize:18;color:secondary;text:"切换后自动续播 · 保留歌曲与进度"}
   Column {id:outputChoices;x:12;y:86;width:416
    Repeater {model:app.outputOptions
     Rectangle {width:416;height:78;radius:10;color:quickOutputHit.pressed?menuPressed:(sessionData.audioOutput===(modelData.mode==="bluetooth"?"sony-bluetooth":modelData.mode)?menuSurface:"transparent")
      Text {x:16;y:12;width:345;font.family:app.uiFont;font.pixelSize:23;color:primary;text:modelData.name;elide:Text.ElideRight}
      Text {x:16;y:43;width:380;font.family:app.uiFont;font.pixelSize:17;color:secondary;text:modelData.hint;elide:Text.ElideRight}
      Loader {x:374;y:24;width:28;height:28;sourceComponent:glyph;property string symbol:"tick";property color ink:accent;visible:sessionData.audioOutput===outputMode(modelData.mode)}
      MouseArea {id:quickOutputHit;objectName:"CloudQuickOutput_"+modelData.mode;anchors.fill:parent;enabled:!pending&&(!sessionData.busy||sessionData.audioReconnecting===true);onClicked:chooseOutput(modelData.mode)}
     }
    }
   }
  }
 }

}

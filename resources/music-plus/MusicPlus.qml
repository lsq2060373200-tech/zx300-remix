// SPDX-License-Identifier: MIT
import QtQuick 2.3
Rectangle {
 id: app; objectName: "ZX300MusicPlus"; width: 480; height: 800; z: 150; color: "#25232d"; visible: false
 property var providerCatalog: [{"id": "netease", "name": "网易云音乐", "category": "音乐"}, {"id": "qq", "name": "QQ音乐", "category": "音乐"}, {"id": "kugou", "name": "酷狗音乐", "category": "音乐"}, {"id": "kuwo", "name": "酷我音乐", "category": "音乐"}, {"id": "migu", "name": "咪咕音乐", "category": "音乐"}, {"id": "bilibili", "name": "Bilibili音乐", "category": "音乐"}, {"id": "bodian", "name": "波点音乐", "category": "音乐"}, {"id": "fivesing", "name": "5SING", "category": "音乐"}, {"id": "moov", "name": "MOOV", "category": "音乐"}, {"id": "qianqian", "name": "千千音乐", "category": "音乐"}, {"id": "soda", "name": "汽水音乐", "category": "音乐"}, {"id": "streetvoice", "name": "街声", "category": "音乐"}, {"id": "apple", "name": "AppleMusic", "category": "国际与独立"}, {"id": "audius", "name": "Audius", "category": "国际与独立"}, {"id": "ccmixter", "name": "ccMixter", "category": "国际与独立"}, {"id": "deezer", "name": "Deezer", "category": "国际与独立"}, {"id": "fma", "name": "FMA", "category": "国际与独立"}, {"id": "jamendo", "name": "Jamendo", "category": "国际与独立"}, {"id": "joox", "name": "JOOX", "category": "国际与独立"}, {"id": "jiosaavn", "name": "JioSaavn", "category": "国际与独立"}, {"id": "opengameart", "name": "OpenGameArt", "category": "国际与独立"}, {"id": "qobuz", "name": "Qobuz", "category": "国际与独立"}, {"id": "soundcloud", "name": "SoundCloud", "category": "国际与独立"}, {"id": "spotify", "name": "Spotify", "category": "国际与独立"}, {"id": "suno", "name": "Suno", "category": "国际与独立"}, {"id": "tidal", "name": "TIDAL", "category": "国际与独立"}, {"id": "wikimedia", "name": "Wikimedia", "category": "国际与独立"}, {"id": "youtube", "name": "YouTube", "category": "国际与独立"}, {"id": "itunes", "name": "苹果播客", "category": "播客与有声"}, {"id": "lizhi", "name": "荔枝FM", "category": "播客与有声"}, {"id": "lrts", "name": "懒人听书", "category": "播客与有声"}, {"id": "qingting", "name": "蜻蜓FM", "category": "播客与有声"}, {"id": "ximalaya", "name": "喜马拉雅", "category": "播客与有声"}, {"id": "gdstudio", "name": "GD音乐台", "category": "聚合线路"}, {"id": "jbsou", "name": "煎饼搜", "category": "聚合线路"}, {"id": "mp3juice", "name": "MP3Juice", "category": "聚合线路"}, {"id": "myfreemp3", "name": "MyFreeMP3", "category": "聚合线路"}, {"id": "tunehub", "name": "TuneHub", "category": "聚合线路"}, {"id": "xiaobai", "name": "小白音乐", "category": "聚合线路"}]
 property string api: ""
 property bool sonyAudioReserved:false
 property var sessionData: ({player:{volume:31},queue:[]})
 property string page: "home"
 property string pageTitle: "音乐+"
 
 property int tab: 0
 property var history: []
 property var rows: []
 property var lyrics: []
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
  OpacityAnimator {target:coverPosition;from:1;to:0.88;duration:300;easing.type:Easing.OutCubic}
  OpacityAnimator {target:emptyLyrics;from:0;to:1;duration:300;easing.type:Easing.OutCubic}
  onStopped:if(page==="lyrics"&&!lyricTransitionPending){if(lyricRefreshPending){lyricRefreshPending=false;lyricRows=lyrics;enterLyrics(false);}else updateActiveLyric();}
 }
 Component.onCompleted: {lyricReady=true;if(page==="lyrics")enterLyrics();}
 onPageChanged: {if(page!=="headphones"){audioScanPending=false;scanState="idle";}if(page!=="player"){capsuleMotion.stop();playerReveal=1;}if(page==="player"||page==="lyrics")ensureArt(true);if(!lyricReady)return;if(page==="lyrics")enterLyrics(true);else{lyricEntry.stop();lyricReturn.stop();lyricPageMotion.stop();lyricTransitionPending=false;lyricReveal=1;lyricEntering=false;resetLyricVisuals();if(lyricRefreshPending){lyricRefreshPending=false;lyricRows=lyrics;}updateActiveLyric();}}
 onLyricsChanged: {lyricPreparedLine=-2;if(lyricAnimating){lyricRefreshPending=true;return;}lyricRefreshPending=false;lyricRows=lyrics;if(lyricReady){updateActiveLyric();if(page==="lyrics")enterLyrics();}}
 function resetLyricVisuals(){playerMetadata.y=0;coverPosition.y=0;coverPosition.opacity=1;playerControls.opacity=1;lyricList.y=480;lyricList.opacity=0;emptyLyrics.opacity=0;}
 function updateActiveLyric(){
  if(lyricAnimating&&!lyricEntering)return;
  var at=-1,elapsed=player.elapsed||0;
  for(var i=0;i<lyrics.length;i++){if(lyrics[i].at<=elapsed)at=i;else break;}
  activeLine=at;
  if(page==="lyrics"&&lyricFollowing&&!lyricEntering)lyricList.currentIndex=at;
  else if(page==="player"&&visible&&lyricPreparedLine!==at)lyricWarmup.restart();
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
 Timer {id:lyricWarmup;interval:180;onTriggered:if(app.visible&&page==="player"&&!capsuleAnimating)alignLyrics()}
 Timer {id:lyricReturn;interval:3200;onTriggered:{if(page==="lyrics"&&!lyricList.moving){lyricList.currentIndex=-1;lyricFollowing=true;lyricList.currentIndex=activeLine;}}}
 property int seen: -1
 property int lyricSeen: -1
 property int offset: 0
 property int total: 0
 property string listing: ""
 property string playlistId: ""
 property string account: ""
 property string notice: ""
 property string backendNotice: ""
 property bool polling: false
 property bool opening: false
 property bool pending: false
 property var inflight: []
 // Old Qt can omit DONE on abort; release request state before aborting.
 Timer {interval:500;running:inflight.length>0;repeat:true;onTriggered:expireRequests(Date.now())}
 function expireRequests(now){var rs=inflight.slice();for(var i=0;i<rs.length;i++)if(now>=rs[i].until)rs[i].fail();}
 property bool cacheFetchPending:false
 property bool outputMenu:false
 function outputName(mode){return mode==="balanced"?"4.4 mm 平衡耳机":mode==="sony-bluetooth"?"Sony 蓝牙耳机":mode==="pan-bluetooth"?"热点 + 蓝牙耳机":"3.5 mm 有线耳机";}
 property string requestedOutput:""
 property string outputToast:""
 property var outputOptions:[{mode:"wired",name:"3.5 mm 有线",hint:"连接耳机即可播放"},{mode:"balanced",name:"4.4 mm 平衡",hint:"独立音量 · 支持在线播放"},{mode:"bluetooth",name:"Sony 蓝牙耳机",hint:"原厂配对 · 支持在线播放"}].concat(sessionData.panAudioAvailable?[{mode:"pan-bluetooth",name:"热点 + 蓝牙耳机",hint:"实验 · 支持在线播放"}]:[])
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
  if(pending||requestedQuality)return;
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
 // Badge follows returned source quality, never the saved request preference.
 function sourceBadgeStyle(quality){
  var q=quality===undefined?(sessionData.sourceQuality||{}):(quality||{}),level=q.level;
  var styles={
   standard:{label:"标准音质",ink:"#c9ccd1",tier:0},
   exhigh:{label:"极高音质",ink:"#a9c9ef",tier:1},
   lossless:{label:"无损音质",ink:"#a8d9c5",tier:2},
   hires:{label:"Hi-Res",ink:"#f0d49d",tier:3},
   jyeffect:{label:"高清环绕声",ink:"#edbca5",tier:4},
   sky:{label:"沉浸环绕声",ink:"#c9b8ed",tier:5},
   jymaster:{label:"超清母带",ink:"#efb96f",tier:6},
   vivid:{label:"臻音全景声",ink:"#efc0d5",tier:7}
  };
  if(styles[level])return styles[level];
  return {label:q.format?q.format.toUpperCase()+" 音源":"音源待确认",ink:"#bdbdc7",tier:0};
 }
 property var sourceBadge:sourceBadgeStyle()
 // Shared text-only badge with a tonal rim in the source quality's color.
 Component {id:qualityBadge
  Item {id:badgeShell;property var design:parent.badgeStyle;width:88;height:24
   property color ink:design.ink
   property bool premium:design.tier>=3
   property bool master:design.tier>=6
   onDesignChanged:badgeSurface.requestPaint()
   // Paint only the rim and translucent fill; no opaque rectangle underneath.
   Canvas {id:badgeSurface;anchors.fill:parent
    onPaint:{
     var c=getContext("2d"),w=width,h=height;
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
   Accessible.role:Accessible.StaticText;Accessible.name:"实际音源："+design.label
   // Static, low-opacity halo keeps Qt 5 compatibility without a blur shader.
   Repeater {model:[[-1.5,0],[1.5,0],[0,-1.5],[0,1.5],[-1,-1],[1,-1],[-1,1],[1,1]]
    Text {x:6+modelData[0];y:modelData[1];width:76;height:24;verticalAlignment:Text.AlignVCenter;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:14;font.bold:true;color:badgeShell.ink;opacity:badgeShell.master?0.085:badgeShell.premium?0.07:0.05;text:badgeShell.design.label}
   }
   Text {objectName:parent.parent.objectName+"Text";x:6;y:0;width:76;height:24;verticalAlignment:Text.AlignVCenter;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:14;font.bold:true;color:design.ink;text:design.label}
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
 property bool networkWorking:sessionData.busy===true||pending
 property string hotspotName:sessionData.phoneName||""
 property string hotspotTitle:hotspotName||(networkConnected?"热点名称未获取":sessionData.phone?"已保存的手机":"尚未选择手机")
 property string hotspotState:networkConnected?"已连接":sessionData.network==="connecting"||sessionData.network==="reconnecting"?"正在连接…":sessionData.network==="dhcp"?"正在获取网络…":sessionData.network==="scanning"?"正在搜索…":"未连接"
 property color menuSurface:"#18ffffff"
 property color menuPressed:"#30ffffff"
 property color menuEdge:"#20ffffff"
 function openSetting(key){
  if(key==="connection")go("connection","蓝牙联网");
  
  else if(key==="cache"){go("cache-settings","播放缓存");offset=0;fetchCache();}
  else if(key==="output")go("audio-output","音频输出");
  else if(key==="quality")go("source-quality","音源与音质");
  else if(key==="sony")closeApp();
 }
 function networkAction(kind){
  if(networkWorking)return;
  if(sessionData.audioOutput==="sony-bluetooth"){
   go("audio-output","音频输出");showToast("请先选择可联网的输出方式");return;
  }
  if(kind==="scan"){
   if(networkConnected){showToast("请先断开当前热点，再搜索手机");return;}
   go("network","选择手机");rows=[];action("scan");
  }else if(kind==="connect"){if(sessionData.phone&&!networkConnected)action("connect");}
  else if(kind==="disconnect"&&networkConnected)action("disconnect");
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
 property bool loginPolling: false
 property bool accountAfterConnect: false
 property bool networkReturnPending: false
 property alias searchQuery: searchText.text
 property int loginState: 0
 property real playerReveal:1
 property real capsuleOriginY:668
 property bool capsuleAnimating:capsuleMotion.running
 function openFromCapsule(){if(capsuleAnimating||page==="player")return;capsuleOriginY=miniPlayer.y+10;playerReveal=0;go("player","正在播放");capsuleMotion.restart();}
 NumberAnimation {id:capsuleMotion;target:app;property:"playerReveal";from:0;to:1;duration:320;easing.type:Easing.OutCubic}
 property int motion: 0
 property color primary: "#ffffff"
 property color secondary: "#c8c4d0"
 property color line: "#24ffffff"
 property color accent: "#ffffff"
 property color surface: "#18ffffff"
 property color muted: "#aaa5b2"
 function deviceFont(){var families=Qt.fontFamilies();for(var i=0;i<families.length;i++)if(families[i]==="DFHeiW5-A-SONY")return families[i];return "sans-serif";}
 FontLoader {id:completeFont;source:deviceFont()==="DFHeiW5-A-SONY"?"file:///system/vendor/sony/fonts-zx300/NotoSansCJKsc-Regular.otf":""}
 property string uiFont:completeFont.status===FontLoader.Ready?completeFont.name:deviceFont()
 property int textSize: 24
 property var song: sessionData.player && sessionData.player.song ? sessionData.player.song : ({id:"",name:"尚未播放",artist:"选择一首歌曲",duration:0})
 property var player: sessionData.player || ({volume:31})
 property bool coverMode: false
 property int volumeSeen: -1
 property bool volumeVisible: false
 property int popupVolume: 31
 property string artRequested: ""
 property double artRequestedAt:0
 property string badArtSeen: ""
 property var imageRetries:({})
 property var imageRetryQueue:[]
 function queueArtRetry(id){id=String(id||"");if(!/^\d+$/.test(id)||(imageRetries[id]||0)>=2||imageRetryQueue.indexOf(id)>=0||imageRetryQueue.length>=20)return;imageRetryQueue=imageRetryQueue.concat([id]);}
 function retryArtwork(){if(!imageRetryQueue.length)return;var pendingImages=imageRetryQueue.slice();imageRetryQueue=[];var retries={};for(var k in imageRetries)retries[k]=imageRetries[k];for(var i=0;i<pendingImages.length;i++)retries[pendingImages[i]]=(retries[pendingImages[i]]||0)+1;imageRetries=retries;}
 Timer {interval:700;running:app.visible&&imageRetryQueue.length>0;repeat:true;onTriggered:retryArtwork()}
 function artDecodeError(){queueArtRetry(song.id);}
 function showVolume(v){popupVolume=v;volumeVisible=true;volumeHide.restart();}
 Timer {id:volumeHide;interval:1600;onTriggered:app.volumeVisible=false}
 function ensureArt(reenter){
  var id=String(song.id||""),t=Date.now();if(!api||!id)return;
  if(artRequested===id&&!(reenter&&sessionData.artState==="failed"&&sessionData.network==="connected"&&t-artRequestedAt>=10000))return;
  artRequested=id;artRequestedAt=t;
  request("POST","action",{command:"art",arg:id},function(){});
 }
 property var thumbnailVersions:({})
 property var thumbnailTried:({})
 property int thumbnailSeen:-1
 property bool thumbnailPending:false
 onRowsChanged:{thumbnailTried=({});settledFlowIndex=Math.max(0,Math.min(flowIndex,rows.length-1));}
 function fetchVisibleArtwork(){
  if(!api||!visible||thumbnailPending||sessionData.thumbnailBusy||sessionData.network!=="connected"||player.waiting||(page==="queue"?player.offlineOnly:listing==="cached"||listing==="playlists"))return;
  if(song.id&&sessionData.artState==="loading")return;
  var start=0,end=0;
  if(page==="flow"){if(coverFlow.moving)return;start=Math.max(0,flowIndex-3);end=Math.min(rows.length,flowIndex+4);}
  else if(coverList||page==="search"){if(results.moving)return;start=Math.max(0,Math.floor((results.contentY-(coverList?54:0))/(coverList?132:92)));end=Math.min(rows.length,start+6);}
  else return;
  for(var n=start;n<end;n++){var id=String(rows[n].id);if(id===String(song.id)||thumbnailVersions[id]||!/^\d+$/.test(id)||Date.now()-(thumbnailTried[id]||0)<30000)continue;
   thumbnailTried[id]=Date.now();thumbnailPending=true;
   request("POST","action",{command:"thumbnail",arg:id},function(){thumbnailPending=false;});return;
  }
 }
 Timer {interval:800;repeat:true;running:app.visible&&!!app.api;onTriggered:fetchVisibleArtwork()}

 property var cacheInfo: sessionData.cache || ({percent:-1,phase:"idle",target:"current"})
 property int cachePercent: typeof cacheInfo.percent === "number" ? cacheInfo.percent : -1
 property bool cachePending: sessionData.outputSwitching||cacheInfo.phase==="connecting"||cacheInfo.phase==="retrying"
 property alias flowIndex:coverFlow.currentIndex
 property int settledFlowIndex:0
 property bool flowVertical:false
 property bool sceneMoving:lyricAnimating||(page==="flow"?coverFlow.moving:page==="lyrics"?(!lyricFollowing&&lyricList.moving):coverList?results.moving:false)
 property var deferredSession:null
 onSceneMovingChanged:if(!sceneMoving&&deferredSession){var latest=deferredSession;deferredSession=null;consume(latest);}
 function receive(s){if(sceneMoving&&s.active&&s.hold===sessionData.hold&&s.volumeRevision===volumeSeen){deferredSession=s;return;}deferredSession=null;consume(s);}
 Timer {id:flowMetadata;interval:180;onTriggered:if(!coverFlow.moving)settledFlowIndex=flowIndex}
 Connections {target:coverFlow;onCurrentIndexChanged:flowMetadata.restart();onMovementEnded:flowMetadata.restart()}
 property bool mediaPage:page==="player"||page==="lyrics"
 property bool coverList:page==="list"||page==="queue"
 property real contentInset:coverList?0:24
 property var flowSong:rows[settledFlowIndex]||({id:"",name:"暂无歌曲",artist:""})
 property string backgroundId:page==="flow"?flowSong.id:song.id
 property color mediaTint:"#51465e"
 function openFlow(){if(page==="player"||page==="lyrics"||page==="queue"){var q=sessionData.queue||[];if(!q.length){notice="播放队列为空";return;}go("flow","封面浏览");rows=q;listing=player.offlineOnly?"cached":"queue";}else if(listing==="playlists"){notice="请先打开一个歌单";}else if(rows.length){go("flow","封面浏览");}else notice="暂无可浏览的歌曲";}
 function playFlow(i){if(i<0||i>=rows.length)return;action("play","",{queue:rows,index:i,offline:listing==="cached"});go("player","正在播放");}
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
 function submitSearch(){if(sessionData.sourceEnabled===false){showToast("请先在来源中勾选平台");return;}finishComposition();keyboard=false;listing="search";rows=[];action("search",searchText.text);}
 function createRequest(){return new XMLHttpRequest();}
 function request(method,route,body,callback) {
  var r=createRequest(),done=false,entry={until:Date.now()+(route==="status"?3000:12000)};
  function finish(code,text){if(done)return;done=true;r.onreadystatechange=null;var next=[];for(var n=0;n<inflight.length;n++)if(inflight[n]!==entry)next.push(inflight[n]);inflight=next;if(callback)callback(code,text);}
  entry.fail=function(){try{finish(0,"");}finally{r.abort();}};
  inflight=inflight.concat([entry]);
  r.onreadystatechange=function(){if(r.readyState===XMLHttpRequest.DONE)finish(r.status,r.responseText);};
  try{r.open(method,api+route);if(body!==null)r.setRequestHeader("Content-Type","application/json");r.send(body===null?"":JSON.stringify(body));}catch(e){entry.fail();}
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
 function openApp(){if(opening)return;outputMenu=false;volumeSeen=-1;volumeVisible=false;artRequested="";opening=true;request("POST","open",{},function(code){opening=false;if(code===202){visible=true;page="home";pageTitle="音乐+";history=[];notice="";seen=-1;networkReturnPending=false;accountAfterConnect=false;request("GET","status",null,function(code,text){if(code===200){var s=JSON.parse(text);consume(s);if(s.network!=="connected"){if(s.audioOutput==="sony-bluetooth")notice="蓝牙耳机模式 · 请先连接 Sony 耳机";else if(s.autoConnect)action("connect");else notice="请在设置中连接蓝牙网络";}}});}else{notice="请先暂停 Sony 播放，再打开音乐+";}});}
 function closeApp(){clearCacheConfirm=false;coverMode=false;loginPolling=false;keyboard=false;request("POST","action",{command:"close"},function(){visible=false;});}
 function providerStatus(id){if(id==="apple")return "待配置 · 完整播放未接入";return id==="netease"?(sessionData.sourceStatus||"尚未检测"):"待适配";}
 function supportedTrack(s){return !!s&&(s.source===undefined||s.source==="netease")&&s.playable!==false;}
 function supportedAction(cmd,extra){if(cmd==="play"){var q=(extra||{}).queue||[];for(var i=0;i<q.length;i++)if(!supportedTrack(q[i]))return false;}if(cmd==="enqueue"&&!supportedTrack((extra||{}).song))return false;return true;}
 function action(cmd,arg,extra){if(!supportedAction(cmd,extra)){showToast("此来源尚未接入授权播放");return;}if(["login","login-poll","verify","logout","account","playlists","playlist"].indexOf(cmd)>=0){showToast("音乐+ 使用本机资料库");return;}if(cmd==="audio-output"||cmd==="scan-headphones"||cmd==="select-headphone"){accountAfterConnect=false;networkReturnPending=false;}if(cmd==="connect"){accountAfterConnect=false;networkReturnPending=(page==="network"||page==="headphones");}if(cmd==="disconnect"){accountAfterConnect=false;networkReturnPending=false;}var body=extra||{};body.command=cmd;body.arg=arg||"";pending=true;request("POST","action",body,function(code){pending=false;if(code!==202){notice="操作未完成，请稍后重试";if(cmd==="connect")networkReturnPending=false;if(cmd==="audio-output")requestedOutput="";if(cmd==="quality")requestedQuality="";if(cmd==="scan-headphones"||(cmd==="audio-output"&&audioScanPending)){audioScanPending=false;scanState="error";scanError=notice;}}else poll();});}
 function syncSharedNetwork(s){
  if(s.active&&s.network==="connected"&&sessionData.network!=="connected"&&page!=="login"&&page!=="headphones"&&!audioScanPending)accountAfterConnect=false;
  if(s.network==="connected"&&networkReturnPending){networkReturnPending=false;if((page==="network"||page==="headphones"))back();}
 }
 function go(p,title){coverMode=false;history=history.concat([{page:page,title:pageTitle,rows:rows,listing:listing,offset:offset,total:total,playlistId:playlistId}]);page=p;pageTitle=title;keyboard=false;notice="";motion=1;if(mediaPage)transition.stop();else transition.restart();}
 function back(){if(outputMenu){outputMenu=false;return;}if(playerMenu){playerMenu=false;return;}if(clearCacheConfirm){clearCacheConfirm=false;return;}if(coverMode){coverMode=false;return;}keyboard=false;modal=false;loginPolling=false;if(history.length){var h=history.slice(),last=h.pop();history=h;page=last.page;pageTitle=last.title;rows=last.rows;listing=last.listing;offset=last.offset;total=last.total;playlistId=last.playlistId;}else{page="home";pageTitle="音乐+";}motion=-1;transition.restart();}
 function chooseTab(t){playerMenu=false;clearCacheConfirm=false;coverMode=false;tab=t;history=[];keyboard=false;loginPolling=false;notice="";rows=[];page=["home","search","library","settings"][t];pageTitle=["音乐+","搜索","音乐来源","设置"][t];motion=1;transition.restart();}
 function time(ms){var s=Math.max(0,Math.floor((ms||0)/1000));return Math.floor(s/60)+":"+(s%60<10?"0":"")+(s%60);}
 function artVersion(id){return String(id)===String(song.id)?sessionData.artRevision||0:thumbnailVersions[id]||0;}
 function art(id){return id && api ? api+"art/"+id+"?v="+artVersion(id)+"r"+(imageRetries[id]||0) : "";}
 function load(kind,title,id){if(kind==="queue"){go("queue","播放队列");rows=sessionData.queue||[];return;}go("list",title);listing=kind;playlistId=id||"";rows=[];offset=0;total=0;fetchRows();}
 function fetchRows(){if(listing==="cached"){fetchCache();return;}action(listing,listing==="playlist"?playlistId+":"+offset:String(offset));}
 function playAt(i){if(listing==="playlists"){load("playlist",rows[i].name,rows[i].id);return;}action("play","",{queue:rows,index:i,offline:listing==="cached"});go("player","正在播放");}
 function fetchCache(){if(pending||sessionData.busy){cacheFetchPending=true;notice="正在读取缓存…";return;}cacheFetchPending=false;action("cached",String(offset));}
 function cacheSize(n){return (n/1048576).toFixed(1)+" MB";}
 function clearPlaybackCache(){clearCacheConfirm=false;action("clear-cache","",{confirm:true});}
 function parseRows(text){var a=[],lines=text.split("\n");total=0;for(var i=0;i<lines.length;i++){var s=lines[i].split("\t");if(s[0]==="page"){offset=Number(s[1]);total=Number(s[2]);}else if(s.length>=4 && /^\d+$/.test(s[0]))a.push({id:s[0],duration:Number(s[1]),name:s[2],artist:s[3]});}rows=a;}
 function parseLyrics(text){var a=[],lines=text.split("\n");for(var i=0;i<lines.length;i++){var re=/\[(\d+):(\d+(?:\.\d+)?)\]/g,m;var words=lines[i].replace(/\[[^\]]*\]/g,"").trim();while((m=re.exec(lines[i]))!==null)if(words)a.push({at:Number(m[1])*60000+Number(m[2])*1000,text:words});}a.sort(function(a,b){return a.at-b.at;});lyrics=a;}
 function consume(s){
  if(typeof s.thumbnailRevision==="number"&&s.thumbnailRevision!==thumbnailSeen){thumbnailSeen=s.thumbnailRevision;if(s.thumbnailId){var versions={};for(var key in thumbnailVersions)versions[key]=thumbnailVersions[key];if(Object.keys(versions).length>400)versions={};versions[s.thumbnailId]=s.thumbnailRevision;thumbnailVersions=versions;}}
  var vr=typeof s.volumeRevision==="number"?s.volumeRevision:0;
  if(volumeSeen>=0&&vr!==volumeSeen&&s.active)showVolume(s.player.volume);
  volumeSeen=vr;syncSharedNetwork(s);sessionData=s;if(cacheFetchPending&&!s.busy&&!pending&&(page==="cache-settings"||(page==="list"&&listing==="cached")))fetchCache();if(s.active)ensureArt();if(!s.active){visible=false;return;}
  if(requestedQuality&&s.quality===requestedQuality){requestedQuality="";showToast("已保存"+qualityName(s.quality)+" · 下次播放生效");}
  var message=s.message&&s.message!=="正在连接音源…"&&s.message!=="正在缓冲"?s.message:"";
  if(message)notice=message;else if(notice===backendNotice)notice="";backendNotice=message;
  if(s.lyricRevision!==lyricSeen){lyricSeen=s.lyricRevision;parseLyrics(s.lyrics||"");}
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
  if(s.revision===seen)return;seen=s.revision;var k=s.kind,r=s.result||"";if(!s.message)notice="";
  if(k==="account"){var a=r.trim().split("\t");account=a[0]==="account"?a[2]:"";if(a[0]==="login"&&a[1]==="8821"){loginState=8821;notice="请继续完成安全验证";}}
  else if(k==="search"||k==="favorites"||k==="playlists"||k==="playlist"){if(k===listing && (page==="list"||page==="search")){if(k==="favorites"){try{var favorites=JSON.parse(r);rows=favorites.items||[];offset=favorites.offset||0;total=favorites.total||0;}catch(e){notice="本机收藏读取失败";}}else parseRows(r);}}
  else if(k==="cached"||k==="clear-cache"){
   try{var cache=JSON.parse(r);cachedCount=cache.total||0;cachedBytes=cache.bytes||0;if(k==="cached"&&listing==="cached"){rows=cache.items||[];total=cachedCount;offset=cache.offset||0;}if(k==="clear-cache"){if(listing==="cached"){rows=[];total=0;}notice=cache.failed?"部分缓存未能清除，请检查存储后重试":"播放缓存已清除";}}catch(e){notice="缓存列表读取失败，请重试";}
  }
  else if(k==="login"){loginPolling=page==="login"&&s.qrSize>0;loginState=801;}
  else if(k==="verify"){loginPolling=page==="login"&&s.qrSize>0;loginState=8821;}
  else if(k==="login-poll") {var c=Number(r.trim().split("\t")[1]);loginState=c;if(c===803){loginPolling=false;if(page==="login")back();action("account");}else if(c===800){loginPolling=false;notice="二维码已过期，请重新获取";}else if(c===8821){loginPolling=false;notice="需要安全验证，请点下方继续";}}
  else if(k==="logout"){account="";notice="已退出账号";}
  else if(k==="scan"&&page==="network")rows=parseDevices(r,"");
  else if(k==="scan-headphones"&&page==="headphones"){rows=parseDevices(r,s.phone||"");scanState=s.message?"error":"done";scanError=s.message||"";}
  else if(k==="select-phone")action("connect");
  else if(k==="select-headphone"&&!s.message&&page==="headphones"){back();if(page!=="audio-output")go("audio-output","音频输出");chooseOutput("pan-bluetooth");}
  
 }
 function poll(){if(polling||!visible||!api)return;polling=true;request("GET","status",null,function(code,text){polling=false;if(code===200){try{var state=JSON.parse(text);if(notice==="连接暂时中断，正在重试"||notice==="状态读取失败")notice="";receive(state);}catch(e){notice="状态读取失败";}}else notice="连接暂时中断，正在重试";});}
 
 function icon(c,name,w,h,color){c.reset();c.strokeStyle=color;c.fillStyle=color;c.lineWidth=2;c.lineCap="round";c.lineJoin="round";c.translate(w/2,h/2);c.scale(Math.min(w,h)/32,Math.min(w,h)/32);c.beginPath();
  if(name==="back"){c.moveTo(5,-9);c.lineTo(-5,0);c.lineTo(5,9);c.stroke();}
  else if(name==="more"){for(var dot=-1;dot<=1;dot++){c.beginPath();c.arc(dot*8,0,1.8,0,Math.PI*2);c.fill();}}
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
  else if(name==="settings"){c.arc(0,0,9,0,Math.PI*2);c.stroke();c.beginPath();c.arc(0,0,3,0,Math.PI*2);c.stroke();for(var i=0;i<8;i++){c.rotate(Math.PI/4);c.fillRect(-1,-13,2,5);}}
  else if(name==="queue"){for(var j=0;j<3;j++){c.fillRect(-11,-8+j*8,3,2);c.fillRect(-4,-8+j*8,15,2);}}
  else if(name==="lyrics"){c.moveTo(-11,-10);c.lineTo(11,-10);c.lineTo(11,7);c.lineTo(-2,7);c.lineTo(-7,12);c.lineTo(-7,7);c.lineTo(-11,7);c.closePath();c.stroke();c.beginPath();c.moveTo(-6,-4);c.lineTo(6,-4);c.moveTo(-6,1);c.lineTo(3,1);c.stroke();}
  else if(name==="coverflow"){c.strokeRect(-5,-10,10,20);c.moveTo(-8,-7);c.lineTo(-13,-4);c.lineTo(-13,7);c.lineTo(-8,10);c.moveTo(8,-7);c.lineTo(13,-4);c.lineTo(13,7);c.lineTo(8,10);c.stroke();}
  else if(name==="close"){c.moveTo(-7,-7);c.lineTo(7,7);c.moveTo(7,-7);c.lineTo(-7,7);c.stroke();}
  else if(name==="user"){c.arc(0,-6,5,0,Math.PI*2);c.stroke();c.beginPath();c.arc(0,13,10,Math.PI,Math.PI*2);c.stroke();}
  else if(name==="bluetooth"){c.moveTo(-7,-7);c.lineTo(7,7);c.lineTo(0,13);c.lineTo(0,-13);c.lineTo(7,-7);c.lineTo(-7,7);c.stroke();}
  else if(name==="volume"){c.moveTo(-10,-4);c.lineTo(-5,-4);c.lineTo(1,-10);c.lineTo(1,10);c.lineTo(-5,4);c.lineTo(-10,4);c.closePath();c.stroke();c.beginPath();c.arc(1,0,9,-0.8,0.8);c.stroke();}
 }
 Component {id: glyph;Canvas {property string name: parent.symbol||"music";property color ink: parent.ink||app.primary;onNameChanged:requestPaint();onInkChanged:requestPaint();onPaint:app.icon(getContext("2d"),name,width,height,ink)}}

 Item {anchors.fill:parent;clip:true
  Image {id:atmosphere;anchors.fill:parent;source:art(backgroundId);sourceSize.width:16;sourceSize.height:16;fillMode:Image.PreserveAspectCrop;smooth:true;asynchronous:true;opacity:0.7;onStatusChanged:if(status===Image.Error&&backgroundId===song.id)artDecodeError()}
  Rectangle {anchors.fill:parent;color:mediaPage?"#301b1428":"#70100e19"}
  Rectangle {anchors.fill:parent;color:mediaTint;opacity:mediaPage?0.72:0}
 }
 Item {id:coverPosition;objectName:"CloudCoverPosition";width:480;height:800;visible:mediaPage
 Canvas {id:coverFade;objectName:"CloudCoverFade";x:34*(1-playerReveal);y:capsuleOriginY*(1-playerReveal);width:480;height:480;visible:mediaPage
  transformOrigin:Item.TopLeft;scale:52/480+(1-52/480)*playerReveal
  // Retain exactly the current cover while navigating. Clearing its source on
  // hide races Canvas' asynchronous loader when the mini-player reopens it.
  property string artwork:art(song.id)
  property string loadedArtwork:""
  property string sampledArtwork:""
  function refreshCover(){if(!available)return;if(artwork&&!isImageLoaded(artwork)&&!isImageLoading(artwork))loadImage(artwork);requestPaint();}
  onArtworkChanged:{if(loadedArtwork&&loadedArtwork!==artwork)unloadImage(loadedArtwork);loadedArtwork=artwork;refreshCover();}
  onAvailableChanged:if(available)refreshCover()
  onVisibleChanged:if(visible)refreshCover()
  onImageLoaded:{if(artwork&&isImageError(artwork))artDecodeError();requestPaint();}
  onPaint:{var c=getContext("2d");c.reset();c.clearRect(0,0,width,height);if(!artwork||!isImageLoaded(artwork))return;
   // Sample only when the album changes, never during a drag or playback tick.
   // A dominant chromatic cluster avoids turning red portrait covers into grey.
   if(sampledArtwork!==artwork){c.drawImage(artwork,0,0,16,16);var pixels=c.getImageData(0,0,16,16).data,buckets={},best=null;
    for(var py=1;py<16;py+=2)for(var px=1;px<16;px+=2){var at=(py*16+px)*4,r=pixels[at],g=pixels[at+1],b=pixels[at+2],high=Math.max(r,g,b),low=Math.min(r,g,b);if(high-low<35||high<55)continue;
     var key=Math.floor(r/48)*36+Math.floor(g/48)*6+Math.floor(b/48),bucket=buckets[key]||{n:0,r:0,g:0,b:0};bucket.n++;bucket.r+=r;bucket.g+=g;bucket.b+=b;buckets[key]=bucket;if(!best||bucket.n>best.n)best=bucket;
    }
    app.mediaTint=best?Qt.rgba(best.r/best.n/255*0.8,best.g/best.n/255*0.8,best.b/best.n/255*0.8,1):"#45454b";sampledArtwork=artwork;
   }
   c.clearRect(0,0,width,height);c.drawImage(artwork,0,0,480,480);
   c.globalCompositeOperation="destination-in";var fade=c.createLinearGradient(0,300,0,480);fade.addColorStop(0,"white");fade.addColorStop(1,"transparent");c.fillStyle=fade;c.fillRect(0,0,width,height);c.globalCompositeOperation="source-over";}
 }
 }
 MouseArea {anchors.fill:parent;onClicked:{}}
 // Navigation lives above content; no live blur or full-screen offscreen textures.
 Item {id:nav;x:12;y:10;width:456;height:64;z:5
  Loader {objectName:"CloudNavBack";x:0;y:8;width:48;height:48;sourceComponent:glyph;property string symbol:history.length?(fullscreen?"down":"back"):"close";MouseArea {anchors.fill:parent;onClicked:history.length?back():closeApp()}}
  Text {objectName:"CloudNavTitle";font.family:app.uiFont;x:58;y:0;width:258;height:64;verticalAlignment:Text.AlignVCenter;visible:!mediaPage;text:page==="home"?"音乐+":pageTitle;color:primary;font.pixelSize:26;font.bold:true;elide:Text.ElideRight}
  Item {x:324;y:4;width:60;height:60
   Item {x:(parent.width-width*scale)/2;y:0;width:64;height:72;scale:cacheRing.scale;transformOrigin:Item.TopLeft
    // Match the ring's visible height and center; keep the full touch target.
    Loader {objectName:"CloudOutputGlyph";x:3;y:-2;width:58;height:58;sourceComponent:glyph;property string symbol:sessionData.audioOutput==="sony-bluetooth"||sessionData.audioOutput==="pan-bluetooth"?"bluetooth":"volume"}
    Text {objectName:"CloudOutputLabel";x:-4;y:54;width:72;font.family:app.uiFont;font.pixelSize:13;color:secondary;horizontalAlignment:Text.AlignHCenter;text:sessionData.audioOutput==="balanced"?"4.4":sessionData.audioOutput==="sony-bluetooth"||sessionData.audioOutput==="pan-bluetooth"?"蓝牙":"3.5"}
   }
   MouseArea {objectName:"CloudOutputShortcut";anchors.fill:parent;onClicked:outputMenu=!outputMenu}
  }
  Item {id:cacheRing;objectName:"ZX300CacheRing";x:388;y:4;width:64;height:72;scale:0.74;transformOrigin:Item.TopRight
   property int percent:app.cachePercent
   property real visualPercent:Math.max(0,app.cachePercent)
   Behavior on visualPercent {NumberAnimation {duration:220;easing.type:Easing.OutCubic}}
   onVisualPercentChanged:ring.requestPaint()
   property bool spinning:app.cachePending
   property real angle:0
   onPercentChanged:ring.requestPaint()
   onAngleChanged:ring.requestPaint()
   Connections {target:app;onCacheInfoChanged:ring.requestPaint()}
   NumberAnimation on angle {from:0;to:360;duration:1200;loops:Animation.Infinite;running:app.visible&&cacheRing.spinning&&!app.coverMode}
   Canvas {id:ring;x:5;y:0;width:54;height:54;onPaint:{var c=getContext("2d");c.reset();c.lineWidth=3;c.lineCap="round";c.strokeStyle="#34332f";c.beginPath();c.arc(27,27,24,0,Math.PI*2);c.stroke();
    c.strokeStyle=app.cacheInfo.phase==="failed"?"#d29da4":app.accent;var start=-Math.PI/2+(cacheRing.spinning?cacheRing.angle*Math.PI/180:0);var span=cacheRing.spinning?Math.PI*.6:Math.max(0,Math.min(100,cacheRing.visualPercent))*Math.PI*2/100;
    if(span>0){c.beginPath();c.arc(27,27,24,start,start+span);c.stroke();}
   }}
   Text {font.family:app.uiFont;x:0;y:17;width:64;text:app.cachePercent>=0?app.cachePercent+"%":app.cachePending?"…":"—";color:primary;font.pixelSize:app.cachePercent===100?16:18;horizontalAlignment:Text.AlignHCenter}
   Text {font.family:app.uiFont;x:-4;y:54;width:72;text:app.cacheInfo.phase==="retrying"?"重试中":app.cacheInfo.phase==="failed"?"缓存失败":app.sessionData.audioReconnecting?"重连中":app.sessionData.outputSwitching?"切换中":app.cachePending?"连接中":app.cacheInfo.target==="next"?"下首":"当前";color:secondary;font.pixelSize:13;horizontalAlignment:Text.AlignHCenter}
  }
 }
 Item {id:content;visible:!mediaPage&&page!=="flow";x:contentInset;y:coverList?76:96;width:480-contentInset*2;height:(coverList?800:(song.id?658:718))-y;clip:true
  SequentialAnimation {id:transition;ParallelAnimation {NumberAnimation {target:content;property:"opacity";from:0.65;to:1;duration:160} NumberAnimation {target:content;property:"x";from:app.contentInset+motion*16;to:app.contentInset;duration:180;easing.type:Easing.OutCubic}}}
  Flickable {id:homeScroll;objectName:"CloudHomeScroll";visible:page==="home";anchors.fill:parent;contentHeight:homeContent.height+16;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000;maximumFlickVelocity:2200
   Column {id:homeContent;width:432;spacing:20
    Item {width:432;height:92
     Text {font.family:app.uiFont;y:8;text:"音乐资料库";color:primary;font.pixelSize:34;font.bold:true}
     Row {y:62;spacing:8
      Rectangle {width:6;height:6;radius:3;y:8;color:sessionData.network==="connected"?accent:app.muted}
      Text {font.family:app.uiFont;text:sessionData.network==="connected"?"蓝牙网络已连接":"离线也能继续聆听";color:secondary;font.pixelSize:18}
     }
    }
    Row {spacing:16
     Repeater {model:[{name:"喜欢的歌曲",detail:"收藏你的每一份心动",symbol:"heart",kind:"favorites"},{name:"已下载音乐",detail:"无需网络，随时播放",symbol:"download",kind:"cached"}]
      Rectangle {width:208;height:170;radius:12;color:tileHit.pressed?"#30ffffff":surface;border.width:1;border.color:line
       Loader {x:20;y:20;width:32;height:32;sourceComponent:glyph;property string symbol:modelData.symbol;property color ink:accent}
       Text {font.family:app.uiFont;x:20;y:80;text:modelData.name;color:primary;font.pixelSize:26;font.bold:true}
       Text {font.family:app.uiFont;x:20;y:125;text:modelData.detail;color:secondary;font.pixelSize:16}
       MouseArea {id:tileHit;objectName:modelData.kind==="cached"?"CloudCachedEntry":"CloudFavoritesEntry";anchors.fill:parent;onClicked:load(modelData.kind,modelData.name)}
      }
     }
    }
    Item {width:432;height:28;Text {font.family:app.uiFont;text:"收藏与发现";color:secondary;font.pixelSize:18}Text {font.family:app.uiFont;anchors.right:parent.right;text:"YOUR COLLECTION";color:app.muted;font.pixelSize:12;font.letterSpacing:1}}
    Column {width:432
     Repeater {model:[{name:"播放队列",detail:"接下来想听什么",symbol:"queue",kind:"queue"},{name:"发现歌曲",detail:"搜索歌曲与歌手",symbol:"search",kind:"search"}]
      Rectangle {width:432;height:88;color:homeHit.pressed?surface:"transparent"
       Loader {x:4;y:28;width:30;height:30;sourceComponent:glyph;property string symbol:modelData.symbol}
       Text {font.family:app.uiFont;x:56;y:13;text:modelData.name;color:primary;font.pixelSize:25}
       Text {font.family:app.uiFont;x:56;y:50;text:modelData.detail;color:secondary;font.pixelSize:18}
       Loader {x:394;y:30;width:24;height:24;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
       Rectangle {x:56;y:87;width:376;height:1;color:line}
       MouseArea {id:homeHit;anchors.fill:parent;onClicked:modelData.kind==="search"?chooseTab(1):load(modelData.kind,modelData.name)}
      }
     }
    }
   }
  }
  Item {visible:page==="search";anchors.fill:parent
   Rectangle {width:432;height:58;radius:14;color:"#1b1b1b"
    Loader {x:12;y:14;width:30;height:30;sourceComponent:glyph;property string symbol:"search"}
    Text {font.family:app.uiFont;x:54;y:16;width:280;text:searchText.text||"歌曲、歌手";color:searchText.text?primary:secondary;font.pixelSize:23;elide:Text.ElideRight}
    TextInput {font.family:app.uiFont;id:searchText;visible:false;maximumLength:120}
    MouseArea {anchors.fill:parent;onClicked:keyboard=true}
    Rectangle {x:338;y:6;width:88;height:46;radius:10;color:"#eae3d6";Text {font.family:app.uiFont;anchors.centerIn:parent;text:"搜索";color:"#151413";font.pixelSize:22} MouseArea {anchors.fill:parent;onClicked:submitSearch()}}
   }
   Text {font.family:app.uiFont;visible:rows.length===0&&!sessionData.busy;x:4;y:84;width:420;text:searchText.text?"搜索结果将在这里显示":"输入歌曲或歌手名称\n也可先从“音乐来源”开始播放";color:secondary;font.pixelSize:24;lineHeight:1.5;wrapMode:Text.Wrap}
  }
  Text {font.family:app.uiFont;visible:page==="list"&&!sessionData.busy&&rows.length===0&&!notice;y:120;width:432;text:listing==="cached"?"暂无完整缓存的歌曲\n联网播放并缓存完成后，会自动保留在这里":"这里还没有内容\n可先搜索歌曲，或登录后查看收藏";color:secondary;font.pixelSize:24;wrapMode:Text.Wrap;lineHeight:1.5}
  ListView {id:results;objectName:"CloudResults";x:0;y:page==="search"?78:0;width:parent.width;height:parent.height-y;clip:true;visible:page==="list"||page==="search"||(page==="network"||page==="headphones")||page==="queue";model:rows;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:1800;maximumFlickVelocity:2000;pixelAligned:true
   spacing:page==="network"?8:0
   header:Item {width:results.width;height:page==="headphones"?166:page==="network"?100:app.coverList?54:0;visible:height>0
    Text {visible:page!=="headphones"&&page!=="network";font.family:app.uiFont;x:24;y:14;text:listing==="cached"?"离线可播放":rows.length+" 首歌曲";color:secondary;font.pixelSize:17}
    Column {visible:page==="network";x:18;width:396;spacing:10
     Text {font.family:app.uiFont;font.pixelSize:24;color:primary;text:app.networkWorking?"正在搜索手机…":rows.length?"附近的手机":"未发现手机"}
     Text {width:396;font.family:app.uiFont;font.pixelSize:17;color:secondary;wrapMode:Text.Wrap;text:"打开手机蓝牙共享，保持蓝牙设置页亮屏。选择后请在手机上确认配对。"}
    }
    Rectangle {visible:app.coverList&&listing!=="playlists";x:parent.width-130;y:2;width:108;height:44;radius:22;color:"#18ffffff";Text {font.family:app.uiFont;anchors.centerIn:parent;text:"封面浏览";color:primary;font.pixelSize:18}MouseArea {objectName:"CloudFlowEntry";anchors.fill:parent;onClicked:openFlow()}}
    Column {visible:page==="headphones";width:432;spacing:12
     Text {width:432;font.family:app.uiFont;font.pixelSize:25;font.bold:true;color:primary;text:audioScanPending?"正在准备蓝牙…":scanState==="scanning"?"正在搜索耳机…":scanState==="error"?"搜索未完成":rows.length?"附近的设备":"未发现耳机"}
     Text {width:432;font.family:app.uiFont;font.pixelSize:19;color:secondary;wrapMode:Text.Wrap;text:scanState==="error"?scanError:"请让耳机进入配对状态，并靠近播放器。搜索通常需 10–15 秒，请只选择你的耳机。";maximumLineCount:3;elide:Text.ElideRight}
     Text {width:432;font.family:app.uiFont;font.pixelSize:17;color:secondary;text:scanBusy?"正在搜索时，热点会暂时断开":"Sony 已配对耳机不会自动导入实验模式"}
    }
   }
   delegate:Rectangle {width:results.width;height:app.coverList?132:listing==="cached"?112:92;radius:page==="network"?18:0;border.width:page==="network"?1:0;border.color:menuEdge;color:rowHit.pressed?menuPressed:page==="network"?menuSurface:"#0cffffff"
    Item {x:app.coverList?-10:8;y:app.coverList?(index===0?8:-18):17;width:app.coverList?170:56;height:width;rotation:app.coverList?(index%2?-7:5):0
     Rectangle {anchors.fill:parent;radius:5;color:"#28ffffff"}
     Loader {anchors.centerIn:parent;width:30;height:30;sourceComponent:glyph;property string symbol:(page==="network"||page==="headphones")?"bluetooth":"music";property color ink:secondary}
     Image {anchors.fill:parent;visible:page!=="network"&&page!=="headphones";source:visible?art(modelData.id):"";fillMode:Image.PreserveAspectCrop;asynchronous:true;sourceSize.width:160;sourceSize.height:160;onStatusChanged:if(status===Image.Error)queueArtRetry(modelData.id)}
    }
    Text {font.family:app.uiFont;x:app.coverList?230:80;y:app.coverList?38:17;width:app.coverList?230:272;text:modelData.name;textFormat:Text.PlainText;color:primary;font.pixelSize:app.coverList?22:23;font.bold:app.coverList||modelData.id===song.id;elide:Text.ElideRight}
    Text {font.family:app.uiFont;x:app.coverList?230:80;y:app.coverList?76:54;width:app.coverList?230:272;text:page==="network"?(modelData.id===sessionData.phone?(app.networkConnected?"当前热点":"已保存的手机"):"轻点连接"):modelData.artist;color:secondary;font.pixelSize:18;elide:Text.ElideRight}
    Loader {objectName:"CloudCachedBadge"+index;visible:listing==="cached";active:visible;x:app.coverList?230:80;y:app.coverList?102:80;width:88;height:24;sourceComponent:qualityBadge;property var badgeStyle:app.sourceBadgeStyle(modelData.quality||{})}
    Rectangle {visible:page!=="network";x:app.coverList?172:80;y:parent.height-1;width:parent.width-x;height:1;color:line}
    MouseArea {id:rowHit;objectName:"CloudTrackRow"+index;anchors.fill:parent;enabled:(page!=="headphones"&&page!=="network")||(!pending&&!sessionData.busy&&!scanBusy);onClicked:{if((page==="network"||page==="headphones"))action(page==="headphones"?"select-headphone":"select-phone",modelData.id);else if(page==="queue"){action("play","",{queue:rows,index:index,offline:player.offlineOnly===true});go("player","正在播放");}else playAt(index);}onPressAndHold:{if(listing!=="playlists"&&page!=="network"&&page!=="headphones"){selectedSong=modelData;modal=true;}}}
   }
   footer:Item {width:results.width;visible:height>0;height:app.coverList?150:(page==="network"||page==="headphones")?80:(total>20?80:0)
    Text {opacity:scanAgainHit.enabled?1:0.4;font.family:app.uiFont;visible:total>20||(page==="network"||page==="headphones");anchors.horizontalCenter:parent.horizontalCenter;y:18;text:(page==="network"||page==="headphones")?(page==="headphones"?"重新扫描附近耳机":"重新扫描附近手机"):(offset+rows.length<total?"加载下一页":"返回第一页");color:accent;font.pixelSize:23}
    MouseArea {id:scanAgainHit;objectName:"CloudScanAgain";anchors.fill:parent;enabled:!pending&&!sessionData.busy&&!scanBusy&&(total>20||page==="network"||page==="headphones");onClicked:{if(page==="headphones")scanHeadphones();else if(page==="network")action("scan");else{offset=offset+rows.length<total?offset+20:0;fetchRows();}}}
   }
  }
  Flickable {objectName:"MusicPlusSources";visible:page==="library";anchors.fill:parent;contentHeight:sourceColumn.height+20;clip:true
   Column {id:sourceColumn;width:432;spacing:10
    Text {width:432;text:"音乐来源";color:primary;font.pixelSize:30;font.bold:true}
    Text {width:432;text:"勾选参与搜索的平台。Apple Music 尚缺开发者配置，完整播放未接入。";color:secondary;font.pixelSize:18;wrapMode:Text.Wrap}
    Repeater {model:app.providerCatalog
     Rectangle {width:432;height:94;radius:18;color:menuSurface;border.color:menuEdge;border.width:1
      property bool ready:modelData.id==="netease"
      Text {x:18;y:14;width:340;text:modelData.name;color:primary;font.pixelSize:23;textFormat:Text.PlainText;elide:Text.ElideRight}
      Text {x:18;y:52;width:340;text:modelData.category+" · "+app.providerStatus(modelData.id);color:secondary;font.pixelSize:16;elide:Text.ElideRight}
      Text {x:380;y:26;text:parent.ready?(sessionData.sourceEnabled===false?"□":"✓"):"—";color:parent.ready?accent:secondary;font.pixelSize:28}
      MouseArea {anchors.fill:parent;enabled:parent.ready&&!pending;onClicked:action("source-select",sessionData.sourceEnabled===false?"on":"off")}
     }
    }
   }
  }
  Flickable {objectName:"CloudSettingsScroll";visible:page==="settings";anchors.fill:parent;contentHeight:settingsColumn.height+16;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000
   Column {id:settingsColumn;width:432;spacing:12
    Repeater {model:[
     {label:"设备与服务",items:[{key:"connection",name:"蓝牙联网",detail:app.networkConnected?app.hotspotTitle+" · 已连接":app.hotspotName?app.hotspotName+" · "+app.hotspotState:"选择手机热点",symbol:"bluetooth"}]},
     {label:"聆听",items:[{key:"output",name:"音频输出",detail:outputName(sessionData.audioOutput),symbol:"volume"},{key:"quality",name:"音源与音质",detail:qualityName(sessionData.quality||"default"),symbol:"music"},{key:"cache",name:"播放缓存",detail:"已下载音乐与空间管理",symbol:"download"}]}
    ]
     Column {id:settingsGroup;width:432;spacing:8;property var group:modelData
      Text {x:18;font.family:app.uiFont;text:settingsGroup.group.label;color:secondary;font.pixelSize:18}
      Rectangle {width:432;height:settingRows.height;radius:18;color:menuSurface;border.width:1;border.color:menuEdge
       Column {id:settingRows;width:432
        Repeater {model:settingsGroup.group.items
         Item {width:432;height:64
          Rectangle {anchors.fill:parent;radius:18;color:settingHit.pressed?menuPressed:"transparent"}
          Loader {x:18;y:20;width:24;height:24;sourceComponent:glyph;property string symbol:modelData.symbol}
          Text {x:58;y:7;width:320;font.family:app.uiFont;font.pixelSize:23;color:primary;text:modelData.name}
          Text {objectName:"CloudSettingDetail_"+modelData.key;x:58;y:36;width:320;font.family:app.uiFont;font.pixelSize:16;color:secondary;text:modelData.detail;textFormat:Text.PlainText;elide:Text.ElideRight}
          Loader {x:394;y:23;width:18;height:18;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary}
          Rectangle {x:58;y:63;width:356;height:1;color:line;visible:index<settingsGroup.group.items.length-1}
          MouseArea {id:settingHit;objectName:"CloudSetting_"+modelData.key;anchors.fill:parent;onClicked:openSetting(modelData.key)}
         }
        }
       }
      }
     }
    }
    Rectangle {width:432;height:54;radius:18;color:sonyReturnHit.pressed?menuPressed:menuSurface;border.width:1;border.color:menuEdge
     Loader {x:18;y:15;width:24;height:24;sourceComponent:glyph;property string symbol:"back"}
     Text {x:58;anchors.verticalCenter:parent.verticalCenter;font.family:app.uiFont;font.pixelSize:23;color:primary;text:"返回 Sony"}
     MouseArea {id:sonyReturnHit;objectName:"CloudSetting_sony";anchors.fill:parent;onClicked:openSetting("sony")}
    }
    Text {x:18;font.family:app.uiFont;text:"实体音量键随时可用";color:secondary;font.pixelSize:16}
   }
  }
  Flickable {objectName:"CloudQualityPage";visible:page==="source-quality";anchors.fill:parent;contentHeight:qualityColumn.height+24;clip:true;boundsBehavior:Flickable.StopAtBounds
   Column {id:qualityColumn;width:432;spacing:16
    Text {width:432;font.family:app.uiFont;font.pixelSize:18;color:secondary;wrapMode:Text.Wrap;text:"当前平台支持的音质以实际音源为准；需要授权的歌曲会提示不可用。"}
    Rectangle {width:432;height:qualityModes.height;radius:18;color:menuSurface;border.width:1;border.color:menuEdge
     Column {id:qualityModes;width:432
      Repeater {model:app.qualityOptions
       Item {width:432;height:84
        Rectangle {anchors.fill:parent;radius:18;color:qualityHit.pressed?"#484650":"transparent"}
        Text {x:18;y:12;width:346;font.family:app.uiFont;font.pixelSize:24;color:primary;text:modelData.name}
        Text {x:18;y:44;width:348;font.family:app.uiFont;font.pixelSize:16;color:secondary;text:requestedQuality===modelData.id?"正在保存…":modelData.detail;wrapMode:Text.Wrap}
        Text {objectName:"CloudQualitySelected_"+modelData.id;x:386;y:23;font.family:app.uiFont;font.pixelSize:26;color:accent;text:"✓";visible:(sessionData.quality||"default")===modelData.id}
        Rectangle {x:18;y:83;width:396;height:1;color:line;visible:index<app.qualityOptions.length-1}
        MouseArea {id:qualityHit;objectName:"CloudQuality_"+modelData.id;anchors.fill:parent;enabled:!pending&&!requestedQuality;onClicked:chooseQuality(modelData.id)}
       }
      }
     }
    }
    Text {objectName:"CloudActualQuality";width:432;font.family:app.uiFont;font.pixelSize:20;color:primary;wrapMode:Text.Wrap;text:sourceQualityText()}
    Text {width:432;font.family:app.uiFont;font.pixelSize:18;color:secondary;wrapMode:Text.Wrap;lineHeight:1.3;text:"所有音质均支持边下载边播放，临近结束提前加载下一首。网络较慢时会缓冲等待；完整下载校验通过后保留缓存。离线曲库仍播放已有文件。\n蓝牙会转换为 48 kHz / 16 bit，并经蓝牙编码传输；多声道音源混合为立体声，不代表耳机端获得无损或全景声输出。"}
   }
  }
  Flickable {objectName:"CloudAudioPage";visible:page==="audio-output";anchors.fill:parent;contentHeight:audioColumn.height+24;clip:true;boundsBehavior:Flickable.StopAtBounds
  Column {id:audioColumn;width:432;spacing:14
   Text {x:16;font.family:app.uiFont;text:"输出方式";color:secondary;font.pixelSize:18}
   Rectangle {width:432;height:audioModes.height;radius:18;color:menuSurface;border.width:1;border.color:menuEdge
    Column {id:audioModes;width:432
     Repeater {model:app.outputOptions
      Item {width:432;height:78
       Rectangle {anchors.fill:parent;radius:18;color:audioHit.pressed?menuPressed:"transparent"}
       Text {x:18;y:13;width:338;font.family:app.uiFont;font.pixelSize:24;color:primary;text:modelData.name}
       Text {x:18;y:45;width:348;font.family:app.uiFont;font.pixelSize:17;color:secondary;text:requestedOutput===outputMode(modelData.mode)?"正在切换…":modelData.hint}
       Text {objectName:"CloudAudioSelected_"+modelData.mode;x:386;y:23;font.family:app.uiFont;font.pixelSize:26;color:accent;text:"✓";visible:sessionData.audioOutput===outputMode(modelData.mode)}
       Rectangle {x:18;y:77;width:396;height:1;color:line;visible:index<app.outputOptions.length-1}
       MouseArea {id:audioHit;objectName:"CloudAudioMode_"+modelData.mode;anchors.fill:parent;enabled:!pending&&(!sessionData.busy||sessionData.audioReconnecting===true);onClicked:chooseOutput(modelData.mode)}
      }
     }
    }
   }
   Text {x:16;width:400;font.family:app.uiFont;font.pixelSize:18;color:secondary;text:"切换后保留歌曲进度与暂停状态";wrapMode:Text.Wrap}
   Text {x:16;font.family:app.uiFont;text:"设备连接";color:secondary;font.pixelSize:18}
   Rectangle {width:432;height:audioDevice.height+32;radius:18;color:menuSurface;border.width:1;border.color:menuEdge
    Column {id:audioDevice;x:18;y:16;width:396;spacing:12
     Text {objectName:"CloudHeadphoneName";width:396;font.family:app.uiFont;font.pixelSize:22;color:primary;wrapMode:Text.Wrap;textFormat:Text.PlainText
      text:sessionData.audioOutput==="sony-bluetooth"?"在 Sony 中连接耳机":sessionData.audioOutput==="pan-bluetooth"?(sessionData.headphoneName||"蓝牙耳机")+" · "+headphoneStatus():"连接对应接口的有线耳机"}
     Text {width:396;font.family:app.uiFont;font.pixelSize:18;color:secondary;wrapMode:Text.Wrap;lineHeight:1.2
      text:sessionData.audioOutput==="sony-bluetooth"?"请在 Sony 蓝牙设置中配对；WiFi 可保持连接并在线播放。":sessionData.audioOutput==="pan-bluetooth"?"保持手机蓝牙共享开启。首次使用需在这里选择耳机；原厂配对记录不会在此显示。":"需要边联网边用蓝牙耳机？选择实验模式，并在下方搜索耳机。"}
     Rectangle {width:396;height:56;radius:12;color:"#47444e";visible:sessionData.audioOutput==="sony-bluetooth"
      Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:21;color:accent;text:"返回 Sony 配对耳机"}
      MouseArea {objectName:"CloudSonyPair";anchors.fill:parent;enabled:!pending&&!sessionData.busy;onClicked:closeApp()}
     }
     Rectangle {width:396;height:56;radius:12;color:"#47444e";visible:sessionData.panAudioAvailable===true&&sessionData.audioOutput!=="sony-bluetooth";opacity:scanHit.enabled?1:0.5
      Text {anchors.centerIn:parent;font.family:app.uiFont;font.pixelSize:21;color:accent;text:"搜索实验耳机"}
      MouseArea {id:scanHit;objectName:"CloudScanHeadphones";anchors.fill:parent;enabled:!pending&&!sessionData.busy&&!scanBusy;onClicked:scanHeadphones()}
     }
     Text {visible:sessionData.audioOutput==="sony-bluetooth";width:396;font.family:app.uiFont;font.pixelSize:21;color:accent;text:"打开已下载音乐";height:44;verticalAlignment:Text.AlignVCenter
      MouseArea {anchors.fill:parent;onClicked:load("cached","已下载音乐")}
     }
    }
   }
   Text {x:16;width:400;visible:sessionData.panAudioAvailable===true&&sessionData.audioOutput!=="sony-bluetooth";font.family:app.uiFont;font.pixelSize:17;color:secondary;wrapMode:Text.Wrap;text:"实验模式使用 SBC，连接稳定性因耳机而异。搜索会暂时中断热点；返回 Sony 后可能需要重新配对。"}
  }
  }
  Column {visible:page==="cache-settings";width:432;spacing:22
   Text {font.family:app.uiFont;text:"已缓存 "+cachedCount+" 首 · "+cacheSize(cachedBytes);color:primary;font.pixelSize:27}
   Text {font.family:app.uiFont;width:432;text:"完整下载并校验的歌曲会自动保留，可在无网络时播放。未完成的片段不会列入离线曲库。";color:secondary;font.pixelSize:22;wrapMode:Text.Wrap;lineHeight:1.4}
   Rectangle {width:432;height:76;radius:12;color:"#242424";Text {font.family:app.uiFont;anchors.centerIn:parent;text:"打开已下载音乐";color:primary;font.pixelSize:24}MouseArea {anchors.fill:parent;onClicked:load("cached","已下载音乐")}}
   Rectangle {width:432;height:76;radius:12;color:"#242424";Text {font.family:app.uiFont;anchors.centerIn:parent;text:"清除播放缓存";color:"#edb2b2";font.pixelSize:24}MouseArea {anchors.fill:parent;enabled:!pending&&!sessionData.busy;onClicked:clearCacheConfirm=true}}
  }
  Flickable {objectName:"CloudConnectionPage";visible:page==="connection";anchors.fill:parent;contentHeight:connectionColumn.height+24;clip:true;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:2000
   Column {id:connectionColumn;width:432;spacing:14
    Rectangle {objectName:"CloudHotspotCard";width:432;height:120;radius:18;color:menuSurface;border.width:1;border.color:menuEdge
     Text {x:18;y:14;font.family:app.uiFont;font.pixelSize:17;color:secondary;text:app.networkConnected?"当前热点":"手机热点"}
     Text {objectName:"CloudHotspotName";x:18;y:41;width:396;font.family:app.uiFont;font.pixelSize:27;font.bold:true;color:primary;text:app.hotspotTitle;textFormat:Text.PlainText;elide:Text.ElideRight}
     Rectangle {x:19;y:91;width:7;height:7;radius:4;color:app.networkConnected?"#addac4":secondary}
     Text {objectName:"CloudHotspotState";x:36;y:82;width:378;font.family:app.uiFont;font.pixelSize:17;color:secondary;text:app.hotspotState+(app.networkConnected?" · 蓝牙网络共享":"")}
    }
    Text {x:18;font.family:app.uiFont;font.pixelSize:18;color:secondary;text:"连接管理"}
    Rectangle {width:432;height:networkActions.height;radius:18;color:menuSurface;border.width:1;border.color:menuEdge
     Column {id:networkActions;width:432
      Repeater {model:[{key:"connect",name:"连接已保存的手机",detail:app.networkConnected?"当前热点已连接":sessionData.phone?"使用已保存的配对":"先选择附近手机",enabled:!!sessionData.phone&&!app.networkConnected},{key:"scan",name:"选择附近手机",detail:app.networkConnected?"断开后可搜索其他手机":"搜索开启蓝牙共享的手机",enabled:true},{key:"disconnect",name:"断开连接",detail:"已缓存的音乐仍可播放",enabled:app.networkConnected}]
       Item {width:432;height:68;opacity:networkHit.enabled?1:0.4
        Rectangle {anchors.fill:parent;radius:18;color:networkHit.pressed?menuPressed:"transparent"}
        Text {x:18;y:9;width:350;font.family:app.uiFont;font.pixelSize:23;color:modelData.key==="disconnect"?"#edb2b2":primary;text:modelData.name}
        Text {x:18;y:41;width:350;font.family:app.uiFont;font.pixelSize:16;color:secondary;text:modelData.detail;elide:Text.ElideRight}
        Loader {x:392;y:25;width:20;height:20;sourceComponent:glyph;property string symbol:"chevron";property color ink:secondary;visible:modelData.key==="scan"}
        Rectangle {x:18;y:67;width:396;height:1;color:line;visible:index<2}
        MouseArea {id:networkHit;objectName:"CloudNetwork_"+modelData.key;anchors.fill:parent;enabled:!app.networkWorking&&modelData.enabled;onClicked:app.networkAction(modelData.key)}
       }
      }
     }
    }
    Column {x:18;width:396;spacing:10
     Text {width:396;font.family:app.uiFont;font.pixelSize:18;color:primary;text:"连接前，在手机上"}
     Text {width:396;font.family:app.uiFont;font.pixelSize:17;color:secondary;wrapMode:Text.Wrap;lineHeight:1.25;text:"iPhone：打开个人热点，允许其他人加入。\n安卓：打开蓝牙网络共享。\n首次配对时保持蓝牙设置页亮屏，并确认配对请求。"}
     Text {width:396;font.family:app.uiFont;font.pixelSize:17;color:secondary;wrapMode:Text.Wrap;visible:sessionData.audioOutput==="sony-bluetooth";text:"Sony 蓝牙耳机模式支持联网播放。"}
    }
   }
  }


 }

 Item {id:immersivePlayer;objectName:"CloudPlayerContent";anchors.fill:parent;visible:mediaPage;enabled:!capsuleAnimating&&!lyricAnimating
  opacity:playerReveal;transform:Translate {y:40*(1-app.playerReveal)}
  MouseArea {objectName:"ZX300CoverHit";x:0;y:76;width:480;height:335;property real sx;property real sy;property bool held:false
   onPressed:{sx=mouse.x;sy=mouse.y;held=false;}
   onPressAndHold:{held=true;coverMode=true;}
   onReleased:{if(held)return;if(Math.abs(mouse.x-sx)<16&&Math.abs(mouse.y-sy)<16)openLyrics();else if(mouse.y-sy< -65&&page==="player")openLyrics();}
  }
  Item {id:playerMetadata;objectName:"CloudPlayerMetadata";width:480;height:520
  Text {id:playerTitle;font.family:app.uiFont;x:34;y:444;width:345;text:song.name;color:"white";font.pixelSize:29;font.bold:true;elide:Text.ElideRight}
  Text {id:playerArtist;font.family:app.uiFont;x:34;y:483;width:345;text:song.artist+(player.offline?" · 离线":"");color:"#ccffffff";font.pixelSize:21;elide:Text.ElideRight}
  Rectangle {id:playerMore;x:394;y:452;width:50;height:50;radius:25;color:"#18ffffff"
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
   Loader {objectName:"CloudSourceBadge";x:162;y:23;width:88;height:24;sourceComponent:qualityBadge;property var badgeStyle:app.sourceBadge;property int tier:badgeStyle.tier}
   Repeater {model:["heart","previous",(player.running||player.waiting)&&!player.paused?"pause":"play","next","queue"]
    Item {x:index*83-1;y:66;width:80;height:72
     Loader {anchors.centerIn:parent;width:index===0||index===4?27:44;height:44;sourceComponent:glyph;property string symbol:modelData;property color ink:index===0||index===4?"#bfffffff":"white"}
     MouseArea {objectName:"CloudTransport"+index;anchors.fill:parent;onClicked:{if(index===0)action(player.liked?"unlike":"like",song.id,{song:song});else if(index===2)action("toggle");else if(index===4){go("queue","播放队列");rows=sessionData.queue||[];}else action(modelData);}}
    }
   }
   Row {y:174;spacing:30
    Repeater {model:[{label:"歌词",symbol:"lyrics"},{label:"封面浏览",symbol:"coverflow"},{label:"音量",symbol:"volume"}]
     Rectangle {width:117;height:48;radius:24;color:smallHit.pressed?"#30ffffff":"#0dffffff";Accessible.role:Accessible.Button;Accessible.name:modelData.label
      Loader {objectName:"CloudPlayerUtilityIcon"+index;anchors.centerIn:parent;width:28;height:28;sourceComponent:glyph;property string symbol:modelData.symbol;property color ink:"#ddffffff"}
      MouseArea {id:smallHit;anchors.fill:parent;onClicked:{if(index===0)go("lyrics","歌词");else if(index===1)openFlow();else showVolume(player.volume);}}
     }
    }
   }
  }
  ListView {id:lyricList;objectName:"CloudLyrics";visible:mediaPage;enabled:page==="lyrics";opacity:0;x:34;y:480;width:412;height:322;clip:true;model:lyricRows;boundsBehavior:Flickable.StopAtBounds;flickDeceleration:1700
   highlightRangeMode:lyricFollowing?ListView.ApplyRange:ListView.NoHighlightRange
   preferredHighlightBegin:Math.max(0,(height-(currentItem?currentItem.height:94))/2)
   preferredHighlightEnd:preferredHighlightBegin+(currentItem?currentItem.height:94)
   highlightMoveDuration:page!=="lyrics"||lyricEntering||lyricAnimating?0:420;highlightMoveVelocity:-1
   header:Item {height:lyricList.height/2;width:1}
   footer:Item {height:lyricList.height/2;width:1}
   onDraggingChanged:if(dragging){lyricFollowing=false;lyricReturn.stop();}
   onMovementEnded:if(!lyricFollowing)lyricReturn.restart()
   delegate:Item {objectName:"CloudLyricRow"+index;width:412;height:Math.max(94,lyricText.implicitHeight+32)
    property bool active:index===activeLine
    opacity:active?1:0.3
    Behavior on opacity {enabled:app.visible&&page==="lyrics"&&!lyricEntering&&!lyricAnimating;NumberAnimation {duration:360;easing.type:Easing.InOutQuad}}
    Text {font.family:app.uiFont;id:lyricText;width:360;anchors.verticalCenter:parent.verticalCenter;text:modelData.text;color:"white";font.pixelSize:42;font.bold:true;wrapMode:Text.Wrap
     transform:Translate {x:active?0:8;y:active?0:6
      Behavior on x {enabled:app.visible&&page==="lyrics"&&!lyricEntering&&!lyricAnimating;NumberAnimation {duration:420;easing.type:Easing.OutCubic}}
      Behavior on y {enabled:app.visible&&page==="lyrics"&&!lyricEntering&&!lyricAnimating;NumberAnimation {duration:420;easing.type:Easing.OutCubic}}
     }
    }
    MouseArea {anchors.fill:parent;onClicked:{lyricReturn.stop();lyricFollowing=true;action("seek","",{value:Math.round(modelData.at)});}}
   }
  }
  Text {id:emptyLyrics;font.family:app.uiFont;visible:page==="lyrics"&&lyrics.length===0;x:34;y:520;width:412;text:"暂无同步歌词";color:secondary;font.pixelSize:26}
 }
 Item {visible:page==="flow";anchors.fill:parent
  PathView {id:coverFlow;objectName:"CloudCoverFlow";x:0;y:84;width:480;height:520;clip:true;model:page==="flow"?rows:[];pathItemCount:7;preferredHighlightBegin:0.5;preferredHighlightEnd:0.5;highlightRangeMode:PathView.StrictlyEnforceRange;snapMode:PathView.SnapToItem;dragMargin:200;flickDeceleration:1200;maximumFlickVelocity:1500;highlightMoveDuration:260
   path:Path {startX:app.flowVertical?240:10;startY:app.flowVertical?-20:268
    PathAttribute {name:"turn";value:80}PathAttribute {name:"size";value:0.55}PathAttribute {name:"depth";value:0}
    PathLine {x:app.flowVertical?240:66;y:app.flowVertical?90:268}PathPercent {value:0.4}PathAttribute {name:"turn";value:74}PathAttribute {name:"size";value:0.72}PathAttribute {name:"depth";value:2}
    PathLine {x:240;y:268}PathPercent {value:0.5}PathAttribute {name:"turn";value:0}PathAttribute {name:"size";value:1}PathAttribute {name:"depth";value:10}
    PathLine {x:app.flowVertical?240:414;y:app.flowVertical?446:268}PathPercent {value:0.6}PathAttribute {name:"turn";value:-74}PathAttribute {name:"size";value:0.72}PathAttribute {name:"depth";value:2}
    PathLine {x:app.flowVertical?240:470;y:app.flowVertical?556:268}PathPercent {value:1}PathAttribute {name:"turn";value:-80}PathAttribute {name:"size";value:0.55}PathAttribute {name:"depth";value:0}
   }
   delegate:Item {id:flowCard;width:304;height:318;scale:PathView.size;z:PathView.depth;rotation:(1-Math.abs(PathView.turn)/80)*(app.flowVertical?6:-5)
    transform:Rotation {origin.x:152;origin.y:152;axis.x:app.flowVertical?1:0;axis.y:app.flowVertical?0:1;axis.z:0;angle:flowCard.PathView.turn}
    Rectangle {x:3;y:7;width:304;height:306;color:"#33000000";radius:4}
    Rectangle {width:304;height:304;color:"#50464f";Loader {anchors.centerIn:parent;width:50;height:50;sourceComponent:glyph;property string symbol:"music"}}
    Image {width:304;height:304;source:art(modelData.id);fillMode:Image.PreserveAspectCrop;asynchronous:true;sourceSize.width:320;sourceSize.height:320;onStatusChanged:if(status===Image.Error)queueArtRetry(modelData.id)}
    Rectangle {y:304;width:304;height:14;color:index%3===0?"#b99066":index%3===1?"#9f687f":"#758f9d";Text {font.family:app.uiFont;anchors.centerIn:parent;width:286;text:modelData.name;color:"white";font.pixelSize:10;elide:Text.ElideRight;horizontalAlignment:Text.AlignHCenter}}
    MouseArea {objectName:"CloudFlowCard"+index;anchors.fill:parent;onClicked:{if(coverFlow.currentIndex===index)playFlow(index);else coverFlow.currentIndex=index;}}
   }
  }
  Text {font.family:app.uiFont;x:32;y:620;width:416;text:flowSong.name;color:primary;font.pixelSize:26;font.bold:true;horizontalAlignment:Text.AlignHCenter;elide:Text.ElideRight}
  Text {font.family:app.uiFont;x:32;y:658;width:416;text:flowSong.artist;color:secondary;font.pixelSize:19;horizontalAlignment:Text.AlignHCenter;elide:Text.ElideRight}
  Rectangle {x:156;y:708;width:168;height:52;radius:26;color:"#25ffffff";border.width:1;border.color:"#20ffffff";Text {font.family:app.uiFont;anchors.centerIn:parent;text:app.flowVertical?"切换横向浏览":"切换纵向浏览";color:primary;font.pixelSize:18}MouseArea {objectName:"CloudFlowOrientation";anchors.fill:parent;onClicked:app.flowVertical=!app.flowVertical}}
 }
 property bool playerMenu:false
 Rectangle {anchors.fill:parent;visible:playerMenu;z:28;color:"#66000000"
  MouseArea {anchors.fill:parent;onClicked:playerMenu=false}
  Column {x:24;y:444;width:432;spacing:8
   Repeater {model:["播放队列","歌词","封面浏览","音量","取消"]
    Rectangle {width:432;height:60;radius:18;color:"#ee46404e";Text {font.family:app.uiFont;anchors.centerIn:parent;text:modelData;color:"white";font.pixelSize:22}MouseArea {anchors.fill:parent;onClicked:{playerMenu=false;if(index===0){go("queue","播放队列");rows=sessionData.queue||[];}else if(index===1)go("lyrics","歌词");else if(index===2)openFlow();else if(index===3)showVolume(player.volume);}}}
   }
  }
 }
 // A single persistent mini-player, never duplicated in the header.
 Rectangle {id:miniPlayer;objectName:"CloudMiniPlayer";x:20;y:app.coverList?704:658;width:440;height:72;radius:36;border.width:1;border.color:"#33ffffff";color:"#ef514a5e";visible:(!fullscreen||app.coverList)&&song.id!==""
  Image {x:14;y:10;width:52;height:52;rotation:-7;source:art(song.id);fillMode:Image.PreserveAspectCrop;asynchronous:true;sourceSize.width:48;sourceSize.height:48}
  Text {font.family:app.uiFont;x:80;y:13;width:245;text:song.name;color:primary;font.pixelSize:21;elide:Text.ElideRight}
  Text {font.family:app.uiFont;x:80;y:42;width:245;text:song.artist+(player.offline?" · 离线":"");color:secondary;font.pixelSize:17;elide:Text.ElideRight}
  MouseArea {x:0;y:0;width:340;height:64;onClicked:openFromCapsule()}
  Loader {x:328;y:14;width:44;height:44;sourceComponent:glyph;property string symbol:(player.running||player.waiting)&&!player.paused?"pause":"play";MouseArea {anchors.fill:parent;onClicked:action("toggle")}}
  Loader {x:382;y:14;width:42;height:44;sourceComponent:glyph;property string symbol:"next";MouseArea {anchors.fill:parent;onClicked:action("next")}}
 }
 Rectangle {x:0;y:730;width:480;height:70;color:"#33140e20";visible:!fullscreen
  Rectangle {width:480;height:1;color:line}
  Row {anchors.fill:parent;Repeater {model:[{label:"音乐",icon:"music"},{label:"搜索",icon:"search"},{label:"来源",icon:"library"},{label:"设置",icon:"settings"}]
   Item {width:120;height:70;Rectangle {x:48;y:0;width:24;height:2;color:accent;visible:tab===index}Loader {x:44;y:6;width:32;height:32;sourceComponent:glyph;property string symbol:modelData.icon;property color ink:tab===index?primary:"#85827d"}
    Text {font.family:app.uiFont;y:43;width:120;text:modelData.label;color:tab===index?primary:"#85827d";horizontalAlignment:Text.AlignHCenter;font.pixelSize:17}
    MouseArea {anchors.fill:parent;onClicked:chooseTab(index)}
   }
  }}
 }
 Rectangle {objectName:"CloudOutputToast";x:24;y:fullscreen?110:592;width:432;height:58;radius:16;z:39;color:"#45424c";visible:outputToast!==""
  Text {anchors.centerIn:parent;width:404;horizontalAlignment:Text.AlignHCenter;font.family:app.uiFont;font.pixelSize:20;color:primary;text:outputToast;elide:Text.ElideRight}
 }
 Rectangle {x:20;y:fullscreen?102:598;width:440;height:noticeText.implicitHeight+24;radius:12;color:"#2b2b29";visible:notice!==""
  Text {font.family:app.uiFont;id:noticeText;x:14;y:12;width:412;text:notice;color:primary;font.pixelSize:20;wrapMode:Text.Wrap}
  MouseArea {anchors.fill:parent;onClicked:notice=""}
 }
 Rectangle {x:170;y:90;width:140;height:34;radius:17;color:"#33332f";visible:!!sessionData.busy&&page!=="headphones"
  Text {font.family:app.uiFont;anchors.centerIn:parent;text:"正在加载";color:primary;font.pixelSize:18}
 }
 property var selectedSong: ({})
 Rectangle {anchors.fill:parent;color:"#bb000000";visible:clearCacheConfirm;z:30
  MouseArea {anchors.fill:parent;onClicked:clearCacheConfirm=false}
  Rectangle {x:24;y:190;width:432;height:400;radius:18;color:"#1d1d1c"
   MouseArea {anchors.fill:parent}
   Text {font.family:app.uiFont;x:24;y:24;text:"清除播放缓存？";color:primary;font.pixelSize:29;font.bold:true}
   Text {font.family:app.uiFont;x:24;y:80;width:384;text:"将停止当前播放，并删除已缓存歌曲和临时音频。清除后需联网重新缓存。\n\n账号、收藏、歌词封面和蓝牙配对不会删除。";color:secondary;font.pixelSize:22;wrapMode:Text.Wrap;lineHeight:1.3}
   Row {x:24;y:306;spacing:16
    Rectangle {width:184;height:70;radius:10;color:"#33332f";Text {font.family:app.uiFont;anchors.centerIn:parent;text:"取消";color:primary;font.pixelSize:24}MouseArea {anchors.fill:parent;onClicked:clearCacheConfirm=false}}
    Rectangle {width:184;height:70;radius:10;color:"#563436";Text {font.family:app.uiFont;anchors.centerIn:parent;text:"停止并清除";color:"#ffe8e8";font.pixelSize:24}MouseArea {anchors.fill:parent;onClicked:clearPlaybackCache()}}
   }
  }
 }
 Rectangle {anchors.fill:parent;color:"#99000000";visible:modal;z:10;MouseArea {anchors.fill:parent;onClicked:modal=false}
  Column {x:12;y:460;width:456;spacing:8
   Rectangle {width:44;height:5;radius:3;color:"#86827b";anchors.horizontalCenter:parent.horizontalCenter}
   Repeater {model:["下一首播放","收藏歌曲","取消"]
    Rectangle {width:456;height:88;radius:16;color:"#20201e";Text {font.family:app.uiFont;anchors.centerIn:parent;text:modelData;color:primary;font.pixelSize:25}
     MouseArea {anchors.fill:parent;onClicked:{modal=false;if(index===0){action("enqueue","",{song:selectedSong});}else if(index===1)action("like",selectedSong.id,{song:selectedSong});}}
    }
   }
  }
 }
 // Opaque touch keyboard; composition and candidates stay above the letter rows.
 Rectangle {id:keyboardPanel;objectName:"CloudKeyboard";x:0;y:320;width:480;height:480;color:"#181a1e";visible:keyboard;z:40
  MouseArea {anchors.fill:parent;onWheel:wheel.accepted=true}
  Rectangle {width:parent.width;height:1;color:"#56595f"}
  Rectangle {x:12;y:12;width:392;height:48;radius:8;color:"#292c32"
   TextInput {font.family:app.uiFont;id:editor;objectName:"CloudKeyboardEditor";x:12;y:7;width:368;height:34;color:primary;selectionColor:"#496e97";font.pixelSize:25;text:searchText.text;maximumLength:120;clip:true;selectByMouse:true;onTextChanged:searchText.text=text;onAccepted:submitSearch()
    Keys.onPressed:{
     if(event.key===Qt.Key_Backspace){keyboardBackspace();event.accepted=true;}
     else if(event.key===Qt.Key_Space&&composing){if(candidates.length)commit(0);else finishComposition();event.accepted=true;}
     else if(event.key===Qt.Key_Escape){keyboard=false;event.accepted=true;}
     else if(event.text&&!(event.modifiers&(Qt.ControlModifier|Qt.MetaModifier|Qt.AltModifier))&&event.key!==Qt.Key_Return&&event.key!==Qt.Key_Enter){typeKey(event.text);event.accepted=true;}
    }
   }
  }
  Rectangle {x:412;y:10;width:56;height:52;radius:8;color:hideKey.pressed?"#454950":"#292c32"
   Loader {anchors.centerIn:parent;width:26;height:26;sourceComponent:glyph;property string symbol:"down"}
   MouseArea {id:hideKey;objectName:"CloudKeyboardHide";anchors.fill:parent;onClicked:keyboard=false}
  }
  Text {objectName:"CloudComposition";x:16;y:69;width:448;height:29;text:composing?composingLabel:(chinese?"输入连续拼音，轻点候选词":"英文输入");color:composing?"#ffffff":"#a6aab2";font.family:app.uiFont;font.pixelSize:22;elide:Text.ElideLeft}
  Row {objectName:"CloudCandidates";x:12;y:104;spacing:4
   Repeater {model:6
    Rectangle {width:index===0||index===5?40:89;height:60;radius:7;color:candidateHit.pressed?"#526276":"#30343b"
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
      Rectangle {width:44;height:56;radius:6;color:keyHit.pressed?"#67717f":"#353a43"
       Text {font.family:app.uiFont;anchors.centerIn:parent;text:caps?modelData.toUpperCase():modelData;color:primary;font.pixelSize:25}
       MouseArea {id:keyHit;objectName:"CloudKey_"+modelData;anchors.fill:parent;onClicked:typeKey(caps?modelData.toUpperCase():modelData)}
      }
     }
    }
   }
   Row {height:58;spacing:5;Repeater {model:["123","语言","空格","退格","搜索"]
    Rectangle {width:index===2?130:80;height:58;radius:8;color:controlHit.pressed?"#67717f":index===4?"#eae3d6":"#353a43"
     Text {font.family:app.uiFont;anchors.centerIn:parent;text:index===1?(chinese?"中 / 英":"英 / 中"):modelData;color:index===4?"#151413":primary;font.pixelSize:index===1?18:22}
     MouseArea {id:controlHit;objectName:"CloudKeyboardControl"+index;anchors.fill:parent;onClicked:{if(index===0)numbers=!numbers;else if(index===1){finishComposition();chinese=!chinese;}else if(index===2){if(composing){if(candidates.length)commit(0);else finishComposition();}else editor.insert(editor.cursorPosition," ");}else if(index===3)keyboardBackspace();else submitSearch();}}
    }
   }}
  }
  Text {x:16;y:442;text:composing?(candidatePage+1)+" / "+Math.max(1,Math.ceil(candidates.length/4))+" 页":(chinese?"中文 · 连续拼音":"English");font.family:app.uiFont;font.pixelSize:17;color:"#a6aab2"}
 }
 Rectangle {id:coverView;objectName:"ZX300FullCover";anchors.fill:parent;z:35;color:"#000000";visible:coverMode
  opacity:coverMode?1:0
  Behavior on opacity {NumberAnimation {duration:160}}
  Image {id:fullArt;anchors.fill:parent;source:art(song.id);fillMode:Image.PreserveAspectFit;asynchronous:true;sourceSize.width:480;sourceSize.height:480}
  Text {font.family:app.uiFont;anchors.centerIn:parent;visible:fullArt.status!==Image.Ready;text:sessionData.artState==="failed"?"封面暂不可用":"正在加载封面";color:secondary;font.pixelSize:24}
  MouseArea {anchors.fill:parent;onClicked:app.coverMode=false}
  Rectangle {x:140;y:630;width:200;height:56;radius:4;color:"#25272b";visible:fullArt.status===Image.Error&&sessionData.artState==="failed"
   Text {font.family:app.uiFont;anchors.centerIn:parent;text:"重试封面";color:primary;font.pixelSize:22}
   MouseArea {anchors.fill:parent;onClicked:{app.artRequested="";app.ensureArt();}}
  }
  Rectangle {x:12;y:20;width:52;height:52;radius:26;color:"#aa181b21"
   Loader {anchors.centerIn:parent;width:28;height:28;sourceComponent:glyph;property string symbol:"down"}
   MouseArea {anchors.fill:parent;onClicked:app.coverMode=false}
  }
 }
 Rectangle {id:volumePopup;objectName:"ZX300VolumePopup";x:12;y:12;width:456;height:104;z:38;radius:4;color:"#17191d";border.width:1;border.color:"#55585d"
  visible:app.volumeVisible;opacity:app.volumeVisible?1:0
  Behavior on opacity {NumberAnimation {duration:100}}
  Loader {x:18;y:17;width:28;height:28;sourceComponent:glyph;property string symbol:"volume"}
  Text {font.family:app.uiFont;x:58;y:19;text:"音量";color:primary;font.pixelSize:22}
  Text {font.family:app.uiFont;x:338;y:19;width:96;horizontalAlignment:Text.AlignRight;text:app.popupVolume+" / 120";color:primary;font.pixelSize:22}
  Rectangle {x:24;y:72;width:408;height:4;color:"#484b50";Rectangle {width:parent.width*app.popupVolume/120;height:4;color:"#f2f2f2"}}
  MouseArea {anchors.fill:parent;property double lastSend:0
   function change(x){var v=Math.round(Math.max(0,Math.min(1,(x-24)/408))*120);app.showVolume(v);app.action("volume","",{value:v});lastSend=Date.now();}
   onPressed:change(mouse.x);onPositionChanged:if(pressed&&Date.now()-lastSend>100)change(mouse.x);onReleased:change(mouse.x)
  }
 }
 Rectangle {anchors.fill:parent;z:40;color:"#bb08090b";visible:!!sessionData.hold
  MouseArea {anchors.fill:parent}
  Text {font.family:app.uiFont;anchors.centerIn:parent;text:"请关闭 HOLD 后操作";color:primary;font.pixelSize:26}
 }
 // Edge swipe is resolved once on release and never competes with list drags.
 MouseArea {x:0;y:112;width:16;height:parent.height-112;z:30;property real startX:0;onPressed:startX=mouse.x;onReleased:{if(mouse.x-startX>65)history.length?back():closeApp();}}
 Timer {interval:500;running:app.visible;repeat:true;onTriggered:poll()}
 Timer {interval:2200;running:app.visible&&loginPolling;repeat:true;onTriggered:if(!sessionData.busy&&!pending)action("login-poll")}
 Item {anchors.fill:parent;z:40;visible:outputMenu
  Rectangle {anchors.fill:parent;color:"#99000000"}
  MouseArea {anchors.fill:parent;onClicked:outputMenu=false}
  Rectangle {x:20;y:84;width:440;height:outputChoices.height+92;radius:18;color:"#222126";border.color:"#55525a"
   MouseArea {anchors.fill:parent}
   Text {x:20;y:18;font.family:app.uiFont;font.pixelSize:25;font.bold:true;color:primary;text:"音频输出"}
   Text {x:20;y:54;font.family:app.uiFont;font.pixelSize:18;color:secondary;text:"切换后自动续播 · 保留歌曲与进度"}
   Column {id:outputChoices;x:12;y:86;width:416
    Repeater {model:app.outputOptions
     Rectangle {width:416;height:78;radius:10;color:quickOutputHit.pressed?"#48444e":(sessionData.audioOutput===(modelData.mode==="bluetooth"?"sony-bluetooth":modelData.mode)?"#393640":"transparent")
      Text {x:16;y:12;width:345;font.family:app.uiFont;font.pixelSize:23;color:primary;text:modelData.name;elide:Text.ElideRight}
      Text {x:16;y:43;width:380;font.family:app.uiFont;font.pixelSize:17;color:secondary;text:modelData.hint;elide:Text.ElideRight}
      Rectangle {x:386;y:23;width:8;height:8;radius:4;color:primary;visible:sessionData.audioOutput===(modelData.mode==="bluetooth"?"sony-bluetooth":modelData.mode)}
      MouseArea {id:quickOutputHit;objectName:"CloudQuickOutput_"+modelData.mode;anchors.fill:parent;enabled:!pending&&(!sessionData.busy||sessionData.audioReconnecting===true);onClicked:chooseOutput(modelData.mode)}
     }
    }
   }
  }
 }

}

// SPDX-License-Identifier: MIT
import QtQuick 2.3
import QtTest 1.1
import "../../../resources/sony-cloud" as Cloud
Item {
 width:480;height:800
 Cloud.NativeCloud {
  id:app;visible:true
  function poll(){}
  function art(id){return id?Qt.resolvedUrl("artwork-fixture.png")+"?id="+id+"&v="+artVersion(id):"";}
  function action(command,arg,body){
   if(command==="play"&&body&&body.catalog){
    var list=spec.find("CloudResults");
    spec.rowsAtPlay=list.count;spec.readingAtPlay=!!app.catalogWindow;
   }
   spec.command=command;spec.arg=arg||"";spec.body=body||{};
  }
  function request(method,route,body,callback){
   if(method==="GET"&&route.indexOf("catalog/")===0)spec.reads.push({path:route,finish:callback});
   if(method==="GET"&&route==="analysis-health"){
    if(spec.holdHealth)spec.healthReads.push(callback);
    else callback(200,JSON.stringify(spec.health));
   }
   if(method==="POST"){spec.downloads.push(body);callback(spec.answer,"");}
  }
 }
 TestCase {
  id:spec;name:"CachedLibrary";when:windowShown
  property var reads:[]
  property var downloads:[]
  property var health:({pressure:0,dark:false})
  property bool holdHealth:false
  property var healthReads:[]
  property int answer:202
  property string command:""
  property string arg:""
  property var body:({})
  property int rowsAtPlay:-1
  property bool readingAtPlay:false
  function find(key){return findChild(app,key);}
  function tracks(start,length,hasArt){
   var a=[];
   for(var i=start;i<start+length;i++)a.push({id:String(1000+i),name:"曲目 "+i,artist:"歌手",duration:214000,artLocal:!!hasArt});
   return a;
  }
  function init(){
   holdHealth=false;healthReads=[];health={pressure:0,dark:false};
   app.visible=true;app.api="";app.history=[];app.page="home";app.listing="";
   app.pending=false;app.seen=-1;app.cacheFetchPending=false;app.cachePrompt=null;app.mediaTint="#454545";
   app.thumbnailSeen=-1;app.thumbnailVersions={};app.imageRetries={};app.imageRetryQueue=[];
   app.thumbnailPending=false;app.thumbnailTried={};app.sessionData={active:true,player:{volume:30},network:"disconnected",queue:[]};
   app.rows=[];app.load("cached","已缓存音乐");compare(command,"cached");compare(arg,"0");
   command="";arg="";body={};reads=[];downloads=[];answer=202;
  }
  function cleanup(){app.api="";app.visible=false;}
  // The desktop software backend fades the jacket into the sampled dominant
  // cover colour. Exercise its opaque endpoint even when the legacy fragment
  // shader is unavailable.
  Component {id:opaqueTint;Rectangle {x:0;y:176;width:480;height:10;color:"#685644"}}
  function checkLyricBlend(){
   app.openLyrics();tryVerify(function(){return !app.lyricAnimating;},1200);
   var pos=find("CloudCoverPosition");
   compare(pos.y,-24);wait(70);
   var frame=grabImage(app),x=12,edge=480+pos.y;
   // The jacket moves up on entry. At its bottom, only the atmosphere
   // should remain, even with a high-contrast cover or the 240px decode.
   var top=frame.red(x,150),bottom=frame.red(x,edge);
   verify(top>180&&bottom>45&&top>bottom,"visible cover and album tint");
   for(var y=edge-2;y<=edge+2;y++)
    verify(Math.abs(frame.red(x,y)-bottom)<5,"lyrics seam at "+y+": "+frame.red(x,y)+" vs "+bottom);
   verify(Math.abs(frame.red(x,edge-90)-(top+bottom)/2)<6,"linear lyric blend");
   var tint=opaqueTint.createObject(find("CloudAlbumWash").item);
   wait(60);frame=grabImage(app);tint.destroy();
   verify(Math.abs(frame.red(x,edge)-104)<3,"tint reaches full opacity");
   verify(Math.abs(frame.red(x,edge-1)-frame.red(x,edge))<3,"tint must hide the last cover row");
   compare(pos.opacity,1);
   fuzzyCompare(find("CloudCatalogCover").opacity,0.88,0.001);
   app.back();compare(app.page,"player");compare(pos.y,0);
   compare(find("CloudCatalogCover").opacity,1);
  }
  function test_player_palette_and_single_lyric_under_memory_limits(){
   app.api="http://fixture/";app.page="player";app.coverMode=false;app.rows=[];
   var track=tracks(48,1,true)[0],lrc="[ar:歌手]\n[00:01][00:06]A\n[00:03.500]B\n[00:03.500]最后一行\n[00:07]  ";
   function show(ms,rev,text,cached){
    app.consume({active:true,revision:19,network:"disconnected",artState:"ready",
     quality:"lossless",sourceQuality:{format:"flac"},queue:[track],lyricRevision:rev,lyrics:text,
     player:{song:track,elapsed:ms,volume:24,offlineOnly:!!cached,catalog:cached?"14":""}});
   }
   show(990,88,lrc,false);
   var line=find("CloudPlayerLyric"),cover=find("CloudCatalogCover");
   compare(line.text,"");compare(line.cues.length,4);var cues=line.cues;
   show(1000,88,lrc,false);compare(line.text,"A");verify(line.cues===cues);
   show(3500,88,lrc,false);compare(line.text,"最后一行");
   show(7000,88,lrc,false);compare(line.text,"A");
   show(3499,88,lrc,false);compare(line.text,"A");
   compare(app.lyrics.length,0);compare(find("CloudLyrics").count,0);
   tryCompare(cover,"status",Image.Ready);
   var wash=find("CloudAlbumWash");tryCompare(wash,"active",true);
   var palette=find("CloudAlbumPalette");verify(!!palette);
   compare(palette.sourceItem,cover);compare(palette.textureSize,Qt.size(16,16));
   verify(!find("CloudPlayerNavShade"));compare(wash.y,300);
   // The fixture is one flat orange. Probe clear pixels outside text and controls.
   // Both the GPU path and the no-shader fallback must blend straight through
   // the join without the former dark stripe or a tinted header.
   function checkFade(){
    var frame=grabImage(app),x=12,top=frame.red(x,40),before=frame.red(x,299);
    var mid=frame.red(x,390),join=frame.red(x,480),below=frame.red(x,650);
    verify(top>210&&Math.abs(top-before)<4,"unshaded header");
    verify(join>60&&join<before&&join>frame.green(x,480),"album colour retained");
    verify(Math.abs(mid-(before+join)/2)<5,"linear blend");
    verify(Math.abs(frame.red(x,478)-join)<5&&Math.abs(join-below)<5,"continuous album tint");
   }
   // Linux with the Qt software backend also enters the Linux component;
   // allow its no-compiler watchdog to select the fallback before reading pixels.
   tryVerify(function(){
    var shader=find("CloudAlbumShader");
    return !wash.item.useShader||(shader&&shader.status===ShaderEffect.Compiled);
   },2200);
   tryVerify(function(){return String(app.mediaTint).toLowerCase()!=="#454545";},2000);
   wait(300);checkFade();checkLyricBlend();
   if(wash.item.useShader){wash.item.useShader=false;wait(90);checkFade();checkLyricBlend();}
   health={pressure:2};cover.checkHealth();tryCompare(wash,"active",true);
   compare(line.text,"A");
   show(3999,89,"",true);compare(line.text,"");compare(line.cues,null);
   show(3999,90,"[00:01.00]缓存歌词",true);compare(line.text,"缓存歌词");
   health={pressure:1};cover.checkHealth();tryCompare(wash,"active",true);
   compare(cover.sourceSize.width,240);
   checkLyricBlend();
   app.openLyrics();tryCompare(find("CloudLyrics"),"count",1);compare(line.cues,null);
   tryVerify(function(){return !app.lyricAnimating;});compare(app.activeLine,0);
   compare(app.lyrics[0].text,"缓存歌词");
   app.back();compare(line.text,"缓存歌词");compare(app.lyrics.length,0);
   app.page="home";compare(line.cues,null);tryCompare(wash,"active",false);
   compare(app.color,app.baseInk);
  }
  function test_online_flac_releases_cover_and_hidden_lyrics(){
   app.api="http://fixture/";app.page="player";app.coverMode=false;app.rows=[];
   var track=tracks(80,1,true)[0];
   function snapshot(format,waiting,paused){
    return {active:true,revision:18,quality:"lossless",network:"connected",artState:"ready",
     sourceQuality:{format:format,level:"lossless"},queue:[track],lyricRevision:51,
     lyrics:"[00:01]在线歌词",player:{volume:30,song:track,waiting:waiting,paused:paused,
      phase:paused?"paused":waiting?"buffering":"playing",running:true,total:20971520,received:262144}};
   }
   app.consume(snapshot("",true,false));verify(app.streamingFlac);
   app.consume(snapshot("flac",true,false));
   var image=find("CloudCatalogCover"),line=find("CloudPlayerArtist");
   compare(line.text,"缓冲中 · 256 KiB / 20.0 MiB");
   var p=snapshot("flac",true,false).player;
   app.updateBufferRate(null,0);app.updateBufferRate(p,1000);
   p.received+=393216;app.updateBufferRate(p,4000);
   compare(line.text,"缓冲中 · 128 KiB/s · 1%");
   app.updateBufferRate(p,7000);compare(line.text,"缓冲中 · 0 KiB/s · 1%");
   p.received=0;app.updateBufferRate(p,7100);compare(app.bufferKiB,-1);
   p.received=16777216;app.updateBufferRate(p,10100);compare(app.bufferKiB,-1);
   p.received+=393216;app.updateBufferRate(p,13100);compare(app.bufferKiB,128);
   p.paused=true;app.updateBufferRate(p,13200);compare(app.bufferKiB,-1);
   tryVerify(function(){return !find("CloudCoverFade");});
   compare(find("CloudLyrics").count,0);
   tryCompare(image,"status",Image.Ready);
   health={pressure:1};image.checkHealth();tryCompare(image,"sourceSize",Qt.size(240,240));
   health={pressure:2};image.checkHealth();tryCompare(image,"status",Image.Null);
   app.consume(snapshot("flac",true,true));compare(line.text,track.artist);
   app.consume(snapshot("flac",false,false));compare(line.text,track.artist);
   app.page="lyrics";tryCompare(find("CloudLyrics"),"count",1);
   app.page="player";tryCompare(find("CloudLyrics"),"count",0);
   app.consume(snapshot("mp3",false,false));verify(!app.streamingFlac);
   tryVerify(function(){return !!find("CloudCoverFade");});
  }
  function test_retired_canvas_is_not_asked_for_context(){
   var calls=0,canvas={visible:true,available:true,parent:app,
    getContext:function(){calls++;return "context";}};
   compare(app.paintContext(canvas),"context");
   canvas.parent=null;compare(app.paintContext(canvas),null);
   canvas.parent=app;canvas.visible=false;compare(app.paintContext(canvas),null);
   canvas.visible=true;canvas.available=false;compare(app.paintContext(canvas),null);
   canvas.available=true;app.visible=false;compare(app.paintContext(canvas),null);
   compare(calls,1);
  }
  function begin(n){
   app.applyCacheResult("cached",JSON.stringify({catalog:"41",bytes:7890,total:n,offset:0}));
  }
  function reply(ready,expected){
   compare(reads.length,1,"one bounded read in flight");
   var req=reads.shift(),url=req.path.split("/"),start=Number(url[2]),limit=Number(url[3]);
   compare(url[0],"catalog");compare(url[1],app.rows.catalog);
   if(expected!==undefined)compare(start,expected);
   verify(limit>=1&&limit<=(app.catalogJob?32:8));
   var n=Math.min(limit,app.rows.length-start);
   var a=tracks(start,n,ready);
   req.finish(200,JSON.stringify({items:a,offset:start,total:app.rows.length}));
   return start;
  }
  function next(ready,expected){
   tryVerify(function(){return reads.length>0;},900);
   return reply(ready,expected);
  }
  function drain(ready,limit){
   for(var i=0;i<limit;i++){
    wait(55);
    var window=app.catalogWindow;
    if(!reads.length&&window&&(app.catalogJob||window.partial||window.wanted.length))
     tryVerify(function(){return reads.length>0||(!app.catalogJob&&!window.partial&&!window.wanted.length);},900);
    if(!reads.length)return;
    reply(ready);
   }
   wait(30);compare(reads.length,0,"reads must stop when visible slots are ready");
  }
  function test_whole_library_and_hidden_views(){
   begin(237);compare(app.rows.length,237);compare(app.total,237);compare(app.offset,0);
   next(true,0);drain(true,2);compare(app.catalogRow(0).id,"1000");
   verify(!Array.isArray(app.rows));
   var list=find("CloudResults");tryCompare(list,"count",237);verify(!find("CloudScanAgain").enabled);
   verify(!find("CloudTrackRow236"));
   list.positionViewAtIndex(232,ListView.Center);wait(60);drain(true,4);
   verify(!!find("CloudTrackRow232"));compare(app.catalogRow(232).id,"1232");
   app.openFlow();compare(app.page,"flow");
   compare(find("CloudCoverFlow").count,237);tryCompare(list,"count",0);
   var w=find("WaveLibrary");w.showWall=true;compare(find("WaveWall").count,237);
   app.back();tryCompare(list,"count",237);tryVerify(function(){return !!find("CloudTrackRow232");});
   compare(command,"");
  }
  function test_large_jump_and_eviction(){
   begin(100000);var list=find("CloudResults");tryCompare(list,"count",100000);
   next(true,0);drain(true,1);compare(app.catalogRow(0).id,"1000");
   for(var i=1;i<8;i++){
    list.positionViewAtIndex(i*8000,ListView.Beginning);
    tryVerify(function(){return reads.length>0;},900);drain(true,3);
    compare(app.catalogRow(i*8000).id,String(1000+i*8000));
    compare(list.currentIndex,-1);verify(!find("CloudTrackRow0"));
    verify(app.catalogWindow.pages.length<=3);
   }
   compare(app.catalogRow(0),null);next(true,0);
   compare(app.catalogRow(0).id,"1000");
  }
  function test_short_blocks_and_fast_jumps(){
   begin(100000);
   tryVerify(function(){return reads.length===1;});
   reads.shift().finish(200,JSON.stringify({items:tracks(0,3,true),offset:0,total:100000}));
   tryVerify(function(){return reads.length===1;});
   var tail=reads.shift();compare(tail.path,"catalog/41/3/5");
   tail.finish(200,JSON.stringify({items:tracks(3,5,true),offset:3,total:100000}));
   compare(app.catalogRow(7).id,"1007");
   var list=find("CloudResults");
   for(var i=1;i<=25;i++)list.positionViewAtIndex(i*3200,ListView.Beginning);
   wait(60);drain(true,4);
   compare(app.catalogRow(80000).id,"81000");
   verify(!find("CloudTrackRow0"));verify(app.catalogWindow.pages.length<=3);
  }
  function test_cover_retry_records_remain_bounded(){
   app.imageRetries={};app.imageRetryQueue=[];
   for(var n=0;n<500;n++){
    app.queueArtRetry(String(1000+n));
    if(n%10===9)app.retryArtwork();
   }
   verify(Object.keys(app.imageRetries).length<=128);
   compare(app.imageRetries["1499"],1);
  }
  function test_play_beyond_first_page(){
   begin(73);next(true,0);drain(true,1);
   app.playAt(68);compare(command,"","no action on an unloaded placeholder");
   next(true,64);app.playAt(68);compare(command,"play");compare(arg,"1068");compare(body.index,68);
   verify(body.offline);compare(body.catalog,"41");verify(!body.queue);compare(app.page,"player");
   app.sessionData={active:true,network:"disconnected",queue:tracks(53,20,true),player:{offlineOnly:true,song:tracks(68,1,true)[0],catalog:"41",catalogTotal:73,catalogIndex:68}};
   app.openFlow();compare(app.rows.length,73);
   compare(app.waveStartIndex,68);drain(true,5);app.playFlow(71);compare(arg,"1071");compare(body.index,71);verify(!body.queue);
  }
  function test_thumbnail_history_stays_bounded(){
   var versions=app.thumbnailVersions;
   for(var i=1;i<=211;i++){
    app.consume({active:true,player:{volume:30},network:"disconnected",revision:1,queue:[],
                 thumbnailRevision:i,thumbnailId:String(1000+i)});
   }
   verify(versions===app.thumbnailVersions);
   compare(Object.keys(versions).length,128);compare(app.thumbnailOrder.length,128);
   compare(app.artVersion("1001"),0);compare(app.artVersion("1211"),211);
  }
  function test_slots_survive_scroll_and_release_on_selection(){
   app.api="http://fixture/";
   health={pressure:1,artPressure:1,rowPixels:80,playerPixels:240,spacingMs:120};
   begin(211);next(true,0);
   var list=find("CloudResults"),pool=[];
   for(var i=0;i<7;i++)pool.push(find("CachedSlot"+i).item);
   verify(!find("CachedSlot7"));
   tryCompare(find("CloudRowArt0"),"status",Image.Ready);
   compare(find("CloudRowArt0").sourceSize.width,80);
   list.positionViewAtIndex(5,ListView.Beginning);wait(1);
   verify(find("CachedSlot0").z>find("CachedSlot6").z);
   var oldHit=find("CloudTrackRow6");
   mousePress(oldHit,240,52);
   list.positionViewAtIndex(12,ListView.Beginning);wait(1);
   verify(!oldHit.parent.samePress);
   mouseRelease(oldHit,240,52);
   verify(command!=="play");
   for(var j=0;j<88;j++){
    list.positionViewAtIndex((j*7)%200,ListView.Beginning);
    wait(1);
   }
   list.positionViewAtIndex(140,ListView.Beginning);
   wait(80);drain(true,5);
   for(i=0;i<7;i++)compare(find("CachedSlot"+i).item,pool[i]);
   verify(!find("CloudRowArt0"));
   tryCompare(find("CloudRowArt140"),"status",Image.Ready);
   health={pressure:0,artPressure:2};list.checkCoverHealth();
   tryCompare(find("CloudRowArt140"),"status",Image.Null);
   verify(find("CloudTrackRow140").enabled);
   var hit=find("CloudTrackRow140");
   fuzzyCompare(hit.mapToItem(list,0,0).y,0,1);
   mousePress(hit,240,52);
   verify(hit.pressed);compare(hit.parent.pressedIndex,140);
   mouseRelease(hit,240,52);
   compare(command,"play");compare(arg,"1140");compare(body.index,140);
   verify(!find("CachedSlot0"));compare(rowsAtPlay,0);
  }
  function test_cover_budget_in_queue_mini_and_full_view(){
   app.api="http://fixture/";begin(211);next(true,0);
   app.playFlow(0);
   var q=tracks(0,7,true);
   app.consume({active:true,revision:1,queue:q,lyricRevision:1,lyrics:"",
      player:{offlineOnly:true,song:q[0],catalog:"41",catalogIndex:0},artState:"ready"});
   var img=find("CloudCatalogCover"),full=find("CloudFullArt"),mini=find("CloudMiniArt");
   tryCompare(img,"status",Image.Ready);
   app.coverMode=true;
   compare(full.status,Image.Null);compare(img.status,Image.Ready);
   compare(img.mapToItem(app,0,0).y,160);
   health={pressure:2};img.checkHealth();
   tryCompare(img,"status",Image.Null);compare(full.status,Image.Null);
   app.back();app.go("queue","播放队列");app.rows=q;
   var list=find("CloudResults"),row=find("CloudRowArt0");
   compare(row.status,Image.Null);compare(mini.status,Image.Null);
   health={pressure:0};list.checkCoverHealth();
   tryCompare(row,"status",Image.Ready);tryCompare(mini,"status",Image.Ready);
   verify(!row.cache&&!mini.cache);
   health={pressure:0,dark:true};list.checkCoverHealth();
   tryCompare(row,"status",Image.Null);tryCompare(mini,"status",Image.Null);
   app.back();app.back();tryCompare(list,"count",211);
   compare(mini.status,Image.Null);
  }
  function test_budget_hysteresis_does_not_reload_current_jacket(){
   app.api="http://fixture/";begin(211);next(true,0);
   health={pressure:0,artPressure:0,rowPixels:96,playerPixels:240,spacingMs:68};
   app.playFlow(0);
   app.consume({active:true,revision:1,queue:[],lyricRevision:1,lyrics:"",
      player:{offlineOnly:true,song:tracks(0,1,true)[0],catalog:"41",catalogIndex:0},artState:"ready"});
   var image=find("CloudCatalogCover");
   tryCompare(image,"status",Image.Ready);compare(image.sourceSize.width,240);
   health={pressure:1,artPressure:1,rowPixels:80,playerPixels:240,spacingMs:120};
   image.checkHealth();compare(image.sourceSize.width,240);
   health={pressure:0,artPressure:2};image.checkHealth();tryCompare(image,"status",Image.Null);
   health={pressure:1,artPressure:1,rowPixels:80,playerPixels:240,spacingMs:120};
   image.checkHealth();tryCompare(image,"status",Image.Ready);compare(image.sourceSize.width,240);
  }
  function test_cached_play_after_forty_covers(){
   app.api="http://fixture/";begin(211);next(true,0);
   var list=find("CloudResults");
   for(var pos=0;pos<=40;pos+=5){
    list.positionViewAtIndex(pos,ListView.Beginning);drain(true,4);
    tryCompare(find("CloudRowArt"+pos),"status",Image.Ready,1800);
    verify(app.catalogWindow.pages.length<=3);
    if(pos>5)verify(!find("CloudRowArt"+(pos-10)));
   }
   var scroll=list.contentY-list.originY,oldWindow=app.catalogWindow;
   var tap=find("CloudTrackRow41");verify(tap&&tap.enabled);
   mouseClick(tap,240,52);
   compare(command,"play");compare(body.catalog,"41");compare(body.index,41);compare(arg,"1041");
   compare(rowsAtPlay,0,"drop delegates before the playback worker allocates its buffers");
   verify(!readingAtPlay);verify(!find("CloudRowArt41"));
   compare(oldWindow.pages.length,0);compare(oldWindow.wanted.length,0);
   compare(oldWindow.partial,null);
   app.consume({active:true,revision:1,queue:[],lyricRevision:42,lyrics:"[00:01][00:03.50]A\n[00:02]B",
      player:{offlineOnly:true,song:tracks(41,1,true)[0],catalog:"41",catalogTotal:211,catalogIndex:41},artState:"ready"});
   wait(250);
   compare(app.lyrics.length,0);
   compare(find("CloudLyrics").count,0,"no offscreen lyric layout during cached playback");
   verify(!find("CloudCoverFade"),"avoid allocating the full-size canvas");
   var image=find("CloudCatalogCover");
   tryCompare(image,"status",Image.Ready);
   verify(!image.cache);compare(image.sourceSize.width,240);
   health={pressure:1};image.checkHealth();
   tryCompare(image,"status",Image.Ready);compare(image.sourceSize.width,240);
   health={pressure:2};image.checkHealth();tryCompare(image,"status",Image.Null);
   health={pressure:0};image.checkHealth();tryCompare(image,"status",Image.Ready);
   app.openLyrics();tryCompare(find("CloudLyrics"),"count",3);
   compare(app.lyrics[1].text,"B");compare(app.lyrics[2].at,3500);
   app.back();tryCompare(find("CloudLyrics"),"count",0);
   compare(app.lyrics.length,0);compare(app.lyricRows.length,0);
   app.back();tryCompare(list,"count",211);
   tryCompare(image,"status",Image.Null);verify(Math.abs(list.contentY-list.originY-scroll)<3);
   drain(true,4);tryCompare(find("CloudRowArt41"),"status",Image.Ready,1800);
  }
  function test_reopen_from_player_uses_catalog(){
   app.chooseTab(0);app.page="player";
   app.sessionData={active:true,network:"disconnected",queue:tracks(30,20,true),player:{offlineOnly:true,catalog:"43",catalogTotal:55,catalogIndex:36}};
   app.openFlow();compare(app.page,"flow");compare(app.rows.length,55);compare(app.waveStartIndex,36);
   drain(true,4);compare(app.catalogRow(36).id,"1036");app.back();compare(app.page,"player");
  }
  function test_ignore_late_response(){
   begin(42);tryVerify(function(){return reads.length===1;});var first=reads.shift();
   app.back();first.finish(200,JSON.stringify({items:tracks(0,8,true),offset:0}));
   compare(reads.length,0);compare(app.rows.length,0);compare(app.page,"home");
  }
  function test_generation_replaced_with_one_active_request(){
   begin(888);tryVerify(function(){return reads.length===1;});
   app.applyCacheResult("cached",JSON.stringify({catalog:"77",total:11}));
   reads.shift().finish(409,"");next(false,0);
   compare(command,"");compare(app.rows.length,11);compare(app.catalogRow(3).artLocal,false);
  }
  function test_empty_range_does_not_publish_or_loop(){
   begin(41);tryVerify(function(){return reads.length===1;});
   reads.shift().finish(200,JSON.stringify({items:[],offset:0}));
   verify(!!app.notice);wait(70);compare(reads.length,0);compare(app.rows.length,0);
  }
  function test_bulk_selection_and_refresh(){
   begin(211);next(true,0);drain(true,1);
   app.selectingCache=true;app.toggleCachePage();drain(true,10);compare(app.selectedCacheIds.length,211);
   verify(app.selectedPage);app.toggleCachePage();compare(app.selectedCacheIds.length,0);
   app.toggleCacheId("1001");app.toggleCacheId("1204");app.requestRemoval(null);app.confirmCachePrompt();
   compare(command,"delete-cache");compare(body.ids,["1001","1204"]);compare(body.offset,0);verify(body.confirm);
   app.applyCacheResult(command,JSON.stringify({catalog:"42",total:209,removed:2}));
   next(true,0);compare(app.rows.length,209);verify(!app.selectingCache);verify(app.notice.indexOf("已删除 2")===0);
  }
  function test_cancel_bulk_is_atomic(){
   begin(211);next(true,0);app.selectingCache=true;app.toggleCacheId("1100");app.toggleCachePage();
   next(true);app.requestRemoval(null);verify(!app.cachePrompt);app.exitCacheSelection();drain(true,2);
   compare(app.selectedCacheIds.length,0);verify(!app.catalogJob);
  }
  function test_only_missing_visible_art(){
   begin(22);tryVerify(function(){return reads.length===1;});
   var partial=tracks(0,8,false);partial[0].artLocal=true;
   reads.shift().finish(200,JSON.stringify({items:partial,offset:0,total:22}));
   app.sessionData={active:true,network:"connected",player:{volume:30}};app.api="http://fixture/";
   app.fetchVisibleArtwork();compare(downloads.length,1);compare(downloads[0].arg,"1001");
   compare(downloads[0].command,"thumbnail");app.fetchVisibleArtwork();compare(downloads[1].arg,"1002");
   compare(app.cachedArt(app.catalogRow(1)),"");verify(!!app.cachedArt(app.catalogRow(0)));
   app.consume({active:true,network:"connected",player:{volume:30},revision:1,lyricRevision:0,thumbnailRevision:3,thumbnailId:"1001"});
   verify(!!app.cachedArt(app.catalogRow(1)));
   app.sessionData={active:true,network:"connected",player:{waiting:true}};app.fetchVisibleArtwork();compare(downloads.length,2);
   app.sessionData={active:true,network:"connected",player:{},batch:{running:true}};app.fetchVisibleArtwork();compare(downloads.length,2);
  }
  function test_flow_prefers_current_cover_and_retries_safely(){
   begin(50);next(false,0);app.openFlow();
   var w=find("WaveLibrary");find("CloudCoverFlow").settle(37,.25);wait(340);drain(false,7);
   app.sessionData={active:true,network:"connected",player:{}};app.api="http://fixture/";
   answer=409;app.fetchVisibleArtwork();compare(downloads.length,1);compare(downloads[0].arg,"1037");
   app.fetchVisibleArtwork();verify(downloads.length<2||downloads[1].arg!=="1037");
   w.screenOff=true;var n=downloads.length;app.fetchVisibleArtwork();compare(downloads.length,n);
  }
  function test_stale_ticket_refresh_is_bounded(){
   begin(21);tryVerify(function(){return reads.length===1;});reads.shift().finish(409,"");
   compare(command,"cached");compare(arg,"0");command="";
   begin(21);tryVerify(function(){return reads.length===1;});reads.shift().finish(409,"");
   compare(command,"");verify(!!app.notice);compare(reads.length,0);
  }
  function test_queue_tap_keeps_logical_position(){
   var window=tracks(35,7,true);
   app.page="queue";app.rows=window;
   app.sessionData={active:true,network:"disconnected",queue:window,player:{offlineOnly:true,catalog:"99999999990123999",catalogIndex:38,index:3,catalogTotal:500}};
   wait(55);mouseClick(find("CloudTrackRow2"),235,56);compare(command,"play");
   compare(arg,"1037");compare(body.catalog,"99999999990123999");compare(body.index,37);verify(!body.queue);
  }
  function test_hidden_app_releases_index(){
   begin(27);next(true,0);app.openFlow();compare(app.history.length,2);
   app.visible=false;tryCompare(find("CloudResults"),"count",0);compare(app.rows.length,0);compare(app.history.length,0);
  }
  function test_large_selection_is_bounded_and_reversible(){
   begin(517);next(true,0);
   app.selectingCache=true;app.toggleCacheId("1514");app.toggleCachePage();drain(true,19);compare(app.selectedCacheIds.length,500);verify(app.selectedCacheIds.indexOf("1514")>=0);
   verify(app.selectedPage);app.toggleCachePage();compare(app.selectedCacheIds.length,0);
  }
  function test_stationary_missing_covers_never_walk_the_catalog(){
   app.api="http://fixture/";begin(211);next(false,0);
   app.sessionData={active:true,network:"connected",player:{}};
   for(var n=0;n<300;n++)app.fetchVisibleArtwork();
   wait(60);compare(reads.length,0,"idle art must not load another page");
   verify(downloads.length>0&&downloads.length<=6);
   for(var i=0;i<downloads.length;i++){
    var tile=find("CloudRowArt"+(Number(downloads[i].arg)-1000));
    verify(!!tile&&tile.visible,"off-screen cover requested");
   }
   var list=find("CloudResults");
   app.sessionData={active:true,network:"disconnected",player:{}};
   list.positionViewAtIndex(41,ListView.Beginning);
   tryVerify(function(){return reads.length===1;});drain(false,4);
   tryVerify(function(){return !!app.peekCatalogRow(41)&&find("CloudTrackRow41").enabled;});
   app.sessionData={active:true,network:"connected",player:{}};
   downloads=[];app.fetchVisibleArtwork();
   compare(downloads.length,1,"settled row "+list.firstVisible+", moving="+list.moving+", reading="+app.catalogReading+", pressure="+list.artPressure);
   compare(downloads[0].arg,"1041");
  }
  function test_hot_catalog_hits_never_move_array_elements(){
   begin(211);next(true,0);
   app.catalogRow(8);next(true,8);app.catalogRow(16);next(true,16);
   var bank=app.catalogWindow,pages=bank.pages;
   var a=pages[0],b=pages[1],c=pages[2];
   for(var n=0;n<10000;n++){
    app.catalogRow(7,true);app.catalogRow(8,true);
   }
   verify(app.catalogRow(7,true).id==="1007");
   verify(bank.pages===pages&&pages[0]===a&&pages[1]===b&&pages[2]===c);
   compare(pages.length,3);compare(reads.length,0);
   app.catalogRow(24);next(true,24);
   verify(!!app.peekCatalogRow(7)&&!!app.peekCatalogRow(8));
   compare(app.peekCatalogRow(16),null,"evict only the least recently used page");
   compare(pages.length,3);
  }
  function test_repeated_viewport_requests_are_bounded(){
   begin(211);next(true,0);
   var list=find("CloudResults");list.positionViewAtIndex(39,ListView.Beginning);
   tryVerify(function(){return reads.length===1;},900);drain(true,4);
   var bank=app.catalogWindow,wanted=bank.wanted;
   for(var n=0;n<500;n++)app.requestViewport();
   verify(wanted===bank.wanted);compare(wanted.length,0);
   compare(reads.length,0);verify(!!app.peekCatalogRow(41));
   mouseClick(find("CloudTrackRow41"),230,50);
   compare(body.index,41);compare(arg,"1041");compare(bank.pages.length,0);
  }
  function test_wave_does_not_scan_for_offscreen_repairs(){
   app.api="http://fixture/";begin(211);next(true,0);app.openFlow();drain(true,6);
   app.sessionData={active:true,network:"connected",player:{}};
   var w=find("WaveLibrary"),bank=app.catalogWindow;
   w.pressure=1;app.fetchVisibleArtwork();wait(45);compare(reads.length,0);
   w.pressure=0;drain(true,4);
   for(var n=0;n<80;n++)app.fetchVisibleArtwork();
   wait(50);compare(reads.length,0);compare(downloads.length,0);verify(!bank.failed);
   w.screenOff=true;app.fetchVisibleArtwork();compare(downloads.length,0);
  }
  function test_indexed_flow_limits_jackets_but_keeps_navigation(){
   app.api="http://fixture/";begin(211);next(true,0);app.openFlow();drain(true,6);
   var w=find("WaveLibrary"),strip=find("CloudCoverFlow"),mini=find("WaveMiniArt");
   strip.position=114;w.selected=114;drain(true,6);
   function active(){
    var n=0;
    for(var i=111;i<=117;i++){
     var art=find("WaveArt"+i);
     verify(!!art,"keep the delegate for navigation");
     if(String(art.source)!=="")n++;
    }
    return n;
   }
   tryCompare(find("WaveArt114"),"status",Image.Ready);
   compare(active(),5);compare(mini.sourceSize.width,56);verify(!mini.cache);
   w.pressure=1;compare(w.visibleArtIds().length,5);
   w.wide=true;tryVerify(function(){return !w.turning;},950);
   compare(active(),7);compare(w.visibleArtIds().length,7);
   w.screenOff=true;compare(active(),0);
   w.screenOff=false;tryCompare(find("WaveArt114"),"status",Image.Ready);
   compare(active(),7);compare(w.selected,114);
  }
  function test_current_211_in_player_and_queue(){
   app.chooseTab(0);app.page="player";app.total=211;
   var slice=tracks(207,4,true);
   app.sessionData={active:true,network:"disconnected",queue:slice,player:{
    song:slice[3],running:true,offlineOnly:true,catalog:"94824130919827315",catalogTotal:211,catalogIndex:210,index:3
   }};
   app.openFlow();
   drain(true,6);
   compare(find("WaveLibrary").selected,210);compare(find("CloudCoverFlow").position,210);
   compare(find("WaveLibrary").chosen.id,"1210");
   app.back();compare(app.page,"player");app.go("queue","播放队列");app.rows=slice;
   verify(!find("CloudScanAgain").enabled,"queue has no next page even when an earlier cache list had 211 rows");
  }
  function test_playlist_pagination_remains_available(){
   app.listing="favorites";app.total=78;app.rows=tracks(0,20,true);
   var button=find("CloudScanAgain");tryCompare(button,"enabled",true);
  }
  function test_open_cached_before_first_status(){
   app.chooseTab(0);app.firstStatus=true;
   app.load("cached","已缓存音乐");
   var early=command,waiting=app.cacheFetchPending;
   var baseline={active:true,busy:false,network:"disconnected",player:{volume:30},
                 revision:7,lyricRevision:0,kind:"cached",result:JSON.stringify({catalog:"40",total:12})};
   app.consume(baseline);
   compare(early,"","the first status must establish the revision before a scan");
   verify(waiting);compare(command,"cached");compare(arg,"0");verify(!app.cacheFetchPending);
   compare(app.rows.length,0,"do not replay an earlier session's catalog");
   command="";app.consume(baseline);compare(command,"");
   app.consume({active:true,busy:false,network:"disconnected",player:{volume:30},
                revision:8,lyricRevision:0,kind:"cached",result:JSON.stringify({catalog:"41",total:211})});
   compare(app.rows.catalog,"41");compare(app.rows.length,211);
   next(true,0);compare(app.catalogRow(0).id,"1000");
  }
  function test_indexed_text_first_then_serial_art(){
   holdHealth=true;app.api="http://fixture/";begin(211);next(true,0);
   tryVerify(function(){return !!find("CloudTrackRow0");});
   verify(find("CloudTrackRow0").enabled,"text and taps need no images");
   compare(find("CloudCachedBadge0Text").text,"音源待确认");
   var a=find("CloudRowArt0"),b=find("CloudRowArt1");
   compare(String(a.source),"");compare(String(b.source),"");
   compare(healthReads.length,1);
   // A busy test runner can return from tryCompare after the next timer tick.
   // Observe the second request at the actual first Image.Ready edge.
   var secondAtReady=null;
   function recordReady(){
    if(a.status===Image.Ready&&secondAtReady===null)secondAtReady=String(b.source);
   }
   a.statusChanged.connect(recordReady);
   holdHealth=false;healthReads.shift()(200,JSON.stringify(health));
   tryCompare(a,"status",Image.Ready);
   a.statusChanged.disconnect(recordReady);
   compare(secondAtReady,"","the second cover must wait for another render tick");
   tryCompare(b,"status",Image.Ready);
   verify(!a.cache&&!b.cache);
   app.thumbnailVersions={"1000":42};
   tryVerify(function(){return String(a.source).indexOf("v=42")!==-1;});
  }
  function test_timeout_does_not_force_repeated_decoding(){
   app.api="http://fixture/";begin(211);next(true,0);
   var list=find("CloudResults"),a=find("CloudRowArt0");
   tryCompare(a,"status",Image.Ready);
   holdHealth=true;list.checkCoverHealth();healthReads.shift()(0,"");
   verify(list.healthStalled);compare(a.status,Image.Ready);
   list.checkCoverHealth();healthReads.shift()(200,JSON.stringify(health));
   verify(!list.healthStalled);compare(a.status,Image.Ready);
   list.checkCoverHealth();healthReads.shift()(0,"");
   list.checkCoverHealth();healthReads.shift()(0,"");
   tryCompare(a,"status",Image.Null);
   list.checkCoverHealth();healthReads.shift()(200,JSON.stringify(health));
   tryCompare(a,"status",Image.Ready);
   list.checkCoverHealth();healthReads.shift()(0,"");
   list.checkCoverHealth();healthReads.shift()(200,JSON.stringify({pressure:0,dark:true}));
   tryCompare(a,"status",Image.Null);
  }
  function test_indexed_pressure_and_screen_pause_art(){
   health={pressure:2};app.api="http://fixture/";begin(211);next(true,0);
   var list=find("CloudResults"),a=find("CloudRowArt0");
   app.sessionData={active:true,network:"connected",player:{}};
   wait(100);compare(String(a.source),"");app.fetchVisibleArtwork();compare(reads.length,0);
   health={pressure:0,dark:true};list.checkCoverHealth();wait(80);
   compare(String(a.source),"");verify(find("CloudTrackRow0").enabled);
   health={pressure:0};list.checkCoverHealth();tryCompare(a,"status",Image.Ready);
   health={pressure:1};list.checkCoverHealth();compare(a.status,Image.Ready);
   app.fetchVisibleArtwork();wait(60);compare(reads.length,0,"defer offscreen repairs under mild pressure");
   health={pressure:2};list.checkCoverHealth();tryCompare(a,"status",Image.Null);
   health={pressure:1};list.checkCoverHealth();tryCompare(a,"status",Image.Ready);
   compare(list.count,211);app.toggleCacheId("1000");compare(app.selectedCacheIds,["1000"]);
  }
  function test_indexed_missing_art_paused_while_dark(){
   health={pressure:0,dark:true};app.api="http://fixture/";begin(211);next(false,0);
   app.sessionData={active:true,network:"connected",player:{}};
   app.fetchVisibleArtwork();compare(downloads.length,0);
   health={pressure:0};find("CloudResults").checkCoverHealth();
   app.fetchVisibleArtwork();compare(downloads.length,1);compare(downloads[0].arg,"1000");
  }
  function test_indexed_late_health_does_not_reactivate_art(){
   holdHealth=true;app.api="http://fixture/";begin(211);next(true,0);
   compare(healthReads.length,1);var old=healthReads.shift();
   app.applyCacheResult("cached",JSON.stringify({catalog:"42",total:211}));
   next(true,0);compare(healthReads.length,1);
   old(200,JSON.stringify(health));wait(100);compare(String(find("CloudRowArt0").source),"");
   healthReads.shift()(200,JSON.stringify(health));tryCompare(find("CloudRowArt0"),"status",Image.Ready);
  }
  function test_indexed_jump_text_and_cover_resume(){
   health={pressure:1};app.api="http://fixture/";begin(211);next(true,0);
   var list=find("CloudResults");
   list.positionViewAtIndex(210,ListView.End);drain(true,4);
   tryVerify(function(){var tap=find("CloudTrackRow210");return tap&&tap.enabled;});
   tryCompare(find("CloudRowArt210"),"status",Image.Ready,2000);
   verify(!find("CloudRowArt0"));
   list.positionViewAtBeginning();drain(true,4);
   tryCompare(find("CloudRowArt0"),"status",Image.Ready);
   verify(!find("CloudRowArt210"));
   app.openFlow();drain(true,4);app.back();
   // The ListView and its viewport timer can settle on separate frames.
   // Wait for the mock request or a cache hit before servicing the queue.
   tryVerify(function(){return reads.length>0||!!app.peekCatalogRow(0);},900);
   drain(true,4);
   verify(find("CloudTrackRow0").enabled,"re-enter the first viewport without scrolling");
   tryCompare(find("CloudRowArt0"),"status",Image.Ready);
  }
 }
}

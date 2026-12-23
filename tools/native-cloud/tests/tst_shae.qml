import QtQuick 2.3
import QtTest 1.1
import "../../../resources/sony-cloud" as Cloud
Item {
 width:480;height:800
 Cloud.NativeCloud {id:app;visible:true;function action(cmd,arg,extra){test.command=cmd;test.body=extra||{};}function poll(){}function art(id){return "";}function request(method,route,body,callback){test.requests.push(body);} }
 TestCase {
  id:test;name:"ImmersiveCoverTouch";when:windowShown
  property string command:""
  property var body:({})
  property var requests:[]
  function init(){app.api="";requests=[];app.volumeSeen=-1;app.volumeVisible=false;app.imageRetries=({});app.imageRetryQueue=[];app.deferredSession=null;app.thumbnailVersions=({});app.thumbnailTried=({});app.thumbnailPending=false;app.thumbnailSeen=-1;app.visible=true;app.playerMenu=false;app.coverMode=false;app.flowVertical=false;app.history=[];app.page="list";app.listing="cached";var q=[];for(var i=0;i<10;i++)q.push({id:String(i+1),name:"歌曲 "+i,artist:"歌手",duration:180000});app.rows=q;app.sessionData={active:true,network:"disconnected",player:{volume:31,song:q[0],offlineOnly:true},queue:q};command="";body={};wait(300);}
  function test_flow_entry_and_orientation(){app.openFlow();compare(app.page,"flow");mouseClick(findChild(app,"CloudFlowOrientation"),80,25);verify(app.waveWide);app.back();verify(!app.waveWide);compare(app.page,"flow");compare(command,"");}
  function test_horizontal_drag_no_play(){app.openFlow();wait(300);var flow=findChild(app,"CloudCoverFlow");var before=flow.currentIndex;mousePress(flow,290,268);for(var i=1;i<=8;i++)mouseMove(flow,290-i*28,268,25);mouseRelease(flow,66,268);tryVerify(function(){return flow.currentIndex!==before;},1500);compare(command,"");}
  function test_landscape_drag_no_play(){
   app.openFlow();wait(300);mouseClick(findChild(app,"CloudFlowOrientation"));
   tryVerify(function(){return findChild(app,"WavePortrait").visible;},850);
   var flow=findChild(app,"CloudCoverFlow"),before=flow.currentIndex;
   mousePress(app,210,528);for(var i=1;i<=8;i++)mouseMove(app,210,528-i*28,25);
   mouseRelease(app,210,304);tryVerify(function(){return flow.currentIndex!==before;},1500);compare(command,"");
  }
  function test_flow_play_keeps_offline(){app.openFlow();app.playFlow(2);compare(command,"play");verify(body.offline);compare(body.index,2);compare(app.page,"player");}
  function test_more_queue(){app.page="player";wait(80);mouseClick(findChild(app,"CloudPlayerMore"),25,25);verify(app.playerMenu);app.back();verify(!app.playerMenu);compare(app.page,"player");}
  function test_playlist_flow_guard(){app.listing="playlists";app.openFlow();compare(app.page,"list");compare(command,"");}
  function test_queue_flow_offline(){app.page="queue";app.listing="favorites";app.openFlow();app.playFlow(1);verify(body.offline);}
  function test_thumbnail_request_gates(){app.listing="favorites";app.api="http://fixture/";app.sessionData={network:"connected",player:{song:app.rows[0],waiting:true}};app.fetchVisibleArtwork();compare(requests.length,0);app.sessionData={network:"connected",thumbnailBusy:true,player:{song:app.rows[0]}};app.fetchVisibleArtwork();compare(requests.length,0);app.sessionData={network:"connected",player:{song:app.rows[0]}};app.fetchVisibleArtwork();compare(requests.length,1);compare(requests[0].command,"thumbnail");compare(requests[0].arg,"s2");app.fetchVisibleArtwork();compare(requests.length,1);app.api="";}
  function test_thumbnail_revision_is_per_song(){app.consume({active:true,revision:10,lyricRevision:0,artRevision:3,thumbnailRevision:4,thumbnailId:"2",player:{song:app.rows[0]},queue:app.rows});compare(app.artVersion("1"),3);compare(app.artVersion("2"),4);compare(app.artVersion("3"),0);}

  function test_art_retry_is_bounded_and_does_not_delete_cache(){app.visible=false;app.queueArtRetry("12");app.queueArtRetry("12");app.queueArtRetry("../bad");compare(app.imageRetryQueue.length,1);app.retryArtwork();compare(app.imageRetries["12"],1);app.queueArtRetry("12");app.retryArtwork();compare(app.imageRetries["12"],2);app.queueArtRetry("12");compare(app.imageRetryQueue.length,0);compare(requests.length,0);}
  function test_motion_defers_status_and_flushes_latest(){app.openFlow();wait(300);var flow=findChild(app,"CloudCoverFlow");app.volumeSeen=4;app.sessionData={active:true,hold:false,volumeRevision:4,player:{volume:31,song:app.rows[0]},queue:app.rows};mousePress(flow,290,268);for(var j=1;j<=4;j++)mouseMove(flow,290-j*24,268,30);verify(app.sceneMoving,"drag should be active");var next={active:true,hold:false,volumeRevision:4,revision:100,lyricRevision:0,player:{volume:31,song:app.rows[0],elapsed:1234},queue:app.rows};app.receive(next);verify(app.deferredSession!==null);verify(app.player.elapsed!==1234);mouseRelease(flow,200,268);tryVerify(function(){return !app.sceneMoving;},3000);compare(app.player.elapsed,1234);compare(app.deferredSession,null);}
  function test_motion_does_not_delay_volume_or_close(){app.openFlow();wait(300);var flow=findChild(app,"CloudCoverFlow");app.volumeSeen=4;app.sessionData={active:true,hold:false,volumeRevision:4,player:{volume:31,song:app.rows[0]},queue:app.rows};mousePress(flow,290,268);for(var j=1;j<=4;j++)mouseMove(flow,290-j*24,268,30);verify(app.sceneMoving,"drag should be active");app.receive({active:true,hold:false,volumeRevision:5,revision:101,lyricRevision:0,player:{volume:32,song:app.rows[0]},queue:app.rows});compare(app.player.volume,32);verify(app.volumeVisible);app.receive({active:false,volumeRevision:5,revision:102,lyricRevision:0,player:{volume:32},queue:[]});verify(!app.visible);mouseRelease(app,200,268);tryVerify(function(){return !findChild(app,"WaveLibrary");});}
  function test_seek(){app.page="player";wait(80);mouseClick(findChild(app,"CloudPlayerSeek"),206,22);compare(command,"seek");compare(body.value,90000);}
  function test_player_buttons(){app.page="player";wait(80);mouseClick(findChild(app,"CloudTransport1"),40,36);compare(command,"previous");mouseClick(findChild(app,"CloudTransport3"),40,36);compare(command,"next");mouseClick(findChild(app,"CloudTransport2"),40,36);compare(command,"toggle");}
  function test_play_mode_and_queue(){app.page="player";app.sessionData.playMode="sequence";wait(80);mouseClick(findChild(app,"CloudTransport4"),40,36);compare(command,"play-mode");compare(body.arg,"loop");mouseClick(findChild(app,"CloudPlayerQueue"),36,24);compare(app.page,"queue");compare(app.rows.length,10);}
 }
}

import QtQuick 2.3
import QtTest 1.1
import "../../../resources/sony-cloud" as Cloud
Item {
 width:480;height:800
 Cloud.NativeCloud {
  id:app;visible:false
  function createRequest(){var r={readyState:0,status:0,responseText:"",onreadystatechange:null,aborts:0,open:function(method,url){this.url=url;if(test.throwOpen)throw new Error("transport unavailable");},setRequestHeader:function(){},send:function(body){this.body=body||"";},abort:function(){this.aborts++;},complete:function(code,text){this.status=code;this.responseText=text;this.readyState=4;if(this.onreadystatechange)this.onreadystatechange();}};test.requests.push(r);return r;}
  function ensureArt(){}
 }
 TestCase {
  id:test;name:"RequestRecovery";when:windowShown
  property var requests:[]
  property bool throwOpen:false
  function init(){app.visible=false;app.actionQueue=[];app.expireRequests(Date.now()+60000);app.actionQueue=[];requests=[];throwOpen=false;app.polling=false;app.pending=false;app.opening=false;app.api="http://fixture/";app.notice="";app.backendNotice="";app.seen=1;app.lyricSeen=1;app.accountAfterConnect=false;app.sessionData={active:true,network:"disconnected",player:{volume:24},queue:[]};}
  function status(){return {active:true,revision:1,lyricRevision:1,network:"disconnected",message:"",player:{volume:24,running:true,elapsed:1500,song:{id:"12",name:"缓存歌曲",artist:"歌手",duration:10000}},queue:[]};}
  function frame(rev,lrc){
   var s=status();s.statusDelta=1;s.revision=rev;s.lyricRevision=lrc;
   s.hold=false;s.volumeRevision=0;return s;
  }
  function reply(path,s){
   var before=requests.length;app.poll();compare(requests.length,before+1);
   var r=requests[before];compare(r.url,"http://fixture/"+path);
   r.complete(200,JSON.stringify(s));
  }
  function seedStatus(){
   app.visible=true;app.firstStatus=true;
   var s=frame(2,3);s.result="first";s.lyrics="[00:01]old";
   reply("status",s);
  }
  function test_old_server_keeps_full_route(){
   app.visible=true;reply("status",status());reply("status",status());
  }
  function seedQueue(){
   app.visible=true;app.firstStatus=true;
   var s=frame(2,3);s.result="first";s.lyrics="[00:01]old";
   s.queueRevision=8;s.queue=[s.player.song,{id:"14",name:"second"}];
   s.player.index=0;s.queueCount=2;reply("status",s);
  }
  function pulse(gen,slot,id){
   var s=frame(2,3);delete s.player.song;delete s.queue;
   s.queueRevision=gen;s.queueCount=2;s.pulseSong=id;s.player.index=slot;
   return s;
  }
  function test_pulse_reuses_queue_on_progress_and_track_change(){
   seedQueue();var q=app.sessionData.queue;
   var s=pulse(8,0,"12");s.player.elapsed=1700;reply("pulse/2/3/8",s);
   verify(q===app.sessionData.queue);compare(app.player.elapsed,1700);
   reply("pulse/2/3/8",pulse(8,1,"14"));compare(app.song.name,"second");
   verify(q===app.sessionData.queue);compare(app.sessionData.lyrics,"[00:01]old");
   s=pulse(9,1,"16");s.queue=[{id:"14"},{id:"16",name:"new"}];
   reply("pulse/2/3/8",s);compare(app.song.name,"new");verify(q!==app.sessionData.queue);
   s=pulse(10,0,"");s.queueCount=0;reply("pulse/2/3/9",s);
   compare(app.sessionData.queue.length,0);verify(!app.song.id);
  }
  function test_indexed_lyrics_match_unicode_and_release_hidden_rows(){
   app.visible=true;app.page="player";app.firstStatus=true;
   var s=frame(2,3);s.result="";s.lyrics="[00:03.25][00:01]🌊夜\n[00:02]风";
   var k=s.lyrics.length+1,b=s.lyrics.indexOf("[00:02]");
   s.lyricCues=[1000*k,2000*k+b,3250*k];
   reply("status",s);
   var line=findChild(app,"CloudPlayerLyric"),original=line.cues;
   compare(line.text,"🌊夜");compare(app.lyrics.length,0);
   var next=frame(2,3);next.player.elapsed=2000;reply("status/2/3",next);
   verify(line.cues===original);compare(line.text,"风");
   app.openLyrics();tryCompare(app,"lyricEntering",false);
   compare(app.lyrics.length,3);compare(app.lyrics[2].at,3250);compare(app.lyrics[2].text,"🌊夜");
   app.back();compare(app.lyrics.length,0);
   next=frame(2,4);next.lyrics="[00:01]new";next.lyricCues=[4];
   reply("status/2/3",next);verify(!app.indexedLyrics);compare(line.text,"new");
   app.page="home";
  }
  function test_pulse_rejects_missing_generation_or_conflicting_song(){
   seedQueue();reply("pulse/2/3/8",pulse(9,0,"12"));
   verify(app.resyncStatus);compare(app.sessionData.queueRevision,8);
   seedQueue();reply("pulse/2/3/8",pulse(8,1,"12"));
   verify(app.resyncStatus);compare(app.song.id,"12");
   seedQueue();app.poll();app.expireRequests(Date.now()+3100);
   verify(!app.polling);verify(app.resyncStatus);
  }
  function test_pulse_queue_edits_while_dragging(){
   seedQueue();app.page="queue";app.rows=app.sessionData.queue;app.lyricTransitionPending=true;
   try{
    var s=pulse(9,0,"22");s.queue=[{id:"22"},{id:"23"}];
    reply("pulse/2/3/8",s);reply("pulse/2/3/9",pulse(9,1,"23"));
    compare(app.song.id,"12");
   }finally{app.lyricTransitionPending=false;}
   compare(app.song.id,"23");compare(app.rows[1].id,"23");
   var previous=app.rows;
   reply("pulse/2/3/9",pulse(9,1,"23"));verify(app.rows===previous);
   app.page="home";
  }
  function test_revision_data_and_track_changes(){
   seedStatus();
   var s=frame(2,3);s.player.paused=true;s.queue=[{id:"13"}];reply("status/2/3",s);
   verify(app.player.paused);compare(app.sessionData.queue[0].id,"13");
   compare(app.sessionData.result,"first");compare(app.sessionData.lyrics,"[00:01]old");
   s=frame(3,3);s.result="second";reply("status/2/3",s);
   compare(app.sessionData.result,"second");compare(app.sessionData.lyrics,"[00:01]old");
   s=frame(3,4);s.player.song.id="15";s.lyrics="";reply("status/3/3",s);
   compare(app.song.id,"15");compare(app.sessionData.lyrics,"");compare(app.lyrics.length,0);
   s=frame(4,5);s.result="";s.lyrics="[00:03]new";reply("status/3/4",s);
   compare(app.sessionData.result,"");compare(app.sessionData.lyrics,"[00:03]new");
  }
  function test_drag_retains_unconsumed_changes(){
   seedStatus();app.lyricTransitionPending=true;
   try {
    var s=frame(3,4);s.result="changed";s.lyrics="[00:01]changed";reply("status/2/3",s);
    compare(app.sessionData.revision,2);verify(!!app.deferredSession);
    s=frame(3,4);s.player.elapsed=3200;reply("status/3/4",s);
   } finally {app.lyricTransitionPending=false;}
   compare(app.sessionData.result,"changed");compare(app.sessionData.lyrics,"[00:01]changed");
   compare(app.player.elapsed,3200);compare(app.seen,3);
  }
  function test_delta_failure_resyncs_without_replaying(){
   seedStatus();reply("status/2/3",frame(2,4)); // Missing new lyrics must never reuse the old song.
   compare(app.sessionData.lyricRevision,3);
   var s=frame(2,4);s.result="first";s.lyrics="";reply("status",s);
   app.poll();var timed=requests[requests.length-1];compare(timed.url,"http://fixture/status/2/4");
   app.expireRequests(Date.now()+4000);compare(timed.aborts,1);
   reply("status",s);compare(app.sessionData.lyrics,"");
  }
  function test_reopen_ignores_old_poll(){
   seedStatus();app.poll();var stale=requests[requests.length-1];
   app.openApp();requests[requests.length-1].complete(202,"");
   var current=requests[requests.length-1];compare(current.url,"http://fixture/status");
   var s=frame(2,3);s.lyrics="fresh";s.result="current";current.complete(200,JSON.stringify(s));
   stale.complete(200,JSON.stringify(frame(2,3)));
   compare(app.sessionData.lyrics,"fresh");compare(app.sessionData.result,"current");
  }
  function test_close_requires_full_release_confirmation(){
   seedStatus();app.poll();var stale=requests[requests.length-1];app.closeApp();
   requests[requests.length-1].complete(202,"");
   var current=requests[requests.length-1];compare(current.url,"http://fixture/status");
   stale.complete(200,JSON.stringify({active:false,player:{running:false}}));
   verify(app.visible);verify(app.closing);
   current.complete(200,JSON.stringify({active:false,pcm4Open:false,player:{running:false}}));
   verify(!app.visible);verify(!app.closing);
  }
  function test_abort_without_done_releases_poll(){app.visible=true;app.poll();verify(app.polling);var stalled=requests[0];app.expireRequests(Date.now()+4000);verify(!app.polling);compare(stalled.aborts,1);compare(app.inflight.length,0);app.poll();requests[1].complete(200,JSON.stringify(status()));compare(app.song.id,"12");compare(app.player.elapsed,1500);compare(app.notice,"");verify(!app.polling);}
  function test_hidden_guard_request_times_out(){var calls=0;app.request("GET","status",null,function(code){calls++;compare(code,0);});app.expireRequests(Date.now()+4000);compare(calls,1);compare(app.inflight.length,0);requests[0].complete(200,"{}");compare(calls,1);}
  function test_send_exception_releases_open(){throwOpen=true;app.openApp();verify(!app.opening);compare(app.inflight.length,0);}
  function test_close_keeps_sony_covered_until_decoder_released(){
   app.visible=true;app.closeApp();app.closeApp();compare(requests.length,1);
   requests[0].complete(409,"");verify(app.visible);
   app.closeApp();requests[1].complete(202,"");verify(app.visible);
   requests[2].complete(200,JSON.stringify({active:false,pcm4Open:true,player:{running:false}}));verify(app.visible);
   app.closeApp();requests[3].complete(202,"");
   requests[4].complete(200,JSON.stringify({active:false,pcm4Open:false,player:{running:false}}));verify(!app.visible);
  }
  function test_close_failure_keeps_retry_available(){
   app.visible=true;app.closeApp();app.expireRequests(Date.now()+15000);
   verify(app.visible);verify(!app.closing);verify(!!app.notice);
   app.closeApp();requests[1].complete(202,"");
   requests[2].complete(200,"not-json");verify(app.visible);verify(!app.closing);
  }
  function test_action_timeout_releases_pending(){app.action("play","",{queue:[],index:0});verify(app.pending);app.expireRequests(Date.now()+13000);verify(!app.pending);compare(app.inflight.length,0);}
  function test_action_queue_serializes_and_preserves_order(){
   app.action("play","",{queue:[],index:0});compare(requests.length,1);verify(app.pending);
   app.action("toggle","");compare(requests.length,1);compare(app.actionQueue.length,1);
   requests[0].complete(202,"");compare(requests.length,2);verify(app.pending);
   compare(JSON.parse(requests[1].body).command,"toggle");
   requests[1].complete(202,"");verify(!app.pending);compare(app.actionQueue.length,0);
  }
  function test_queued_high_rate_actions_coalesce(){
   app.action("play","",{queue:[],index:0});
   app.action("volume","",{value:1});app.action("volume","",{value:2});
   app.action("seek","",{value:10});app.action("seek","",{value:20});
   compare(app.actionQueue.length,2);
   requests[0].complete(202,"");compare(requests.length,2);
   var volume=JSON.parse(requests[1].body);compare(volume.command,"volume");compare(volume.value,2);
   requests[1].complete(202,"");compare(requests.length,3);
   var seek=JSON.parse(requests[2].body);compare(seek.command,"seek");compare(seek.value,20);
   requests[2].complete(202,"");verify(!app.pending);compare(app.actionQueue.length,0);
  }
  function test_action_timeout_advances_queue(){
   app.action("play","",{queue:[],index:0});app.action("toggle","");
   app.expireRequests(Date.now()+13000);compare(requests.length,2);verify(app.pending);
   compare(JSON.parse(requests[1].body).command,"toggle");
   requests[1].complete(202,"");verify(!app.pending);
  }
  function test_error_clears_without_revision_change(){var s=status();s.message="音频输出失败，请返回后重试";app.consume(s);compare(app.notice,s.message);app.consume(status());compare(app.notice,"");compare(app.song.id,"12");app.notice="本地操作提示";app.consume(status());compare(app.notice,"本地操作提示");}
 }
}

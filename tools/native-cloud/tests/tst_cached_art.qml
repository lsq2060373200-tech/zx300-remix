// SPDX-License-Identifier: MIT
import QtQuick 2.3
import QtTest 1.1
import "../../../resources/sony-cloud" as Cloud
Item {
 width:480;height:800
 Cloud.NativeCloud {
  id:app;visible:true
  property string fixture:Qt.resolvedUrl("artwork-fixture.png")
  function art(id){return id?fixture+"?id="+id+"&v="+artVersion(id):"";}
  function poll(){}
  function request(method,route,body,callback){if(body)spec.fail("unexpected action "+body.command);}
 }
 TestCase {
  id:spec;name:"CachedArtwork";when:windowShown
  function item(n){return findChild(app,n);}
  function init(){
   app.api="";app.visible=true;app.history=[];app.page="list";app.listing="cached";
   app.artRequested="";app.imageRetryQueue=[];app.imageRetries=({});app.thumbnailSeen=-1;app.lyricSeen=-1;app.notice="";
   app.thumbnailVersions=({});app.sessionData={active:true,network:"disconnected",player:{volume:22},queue:[]};
   var rows=[];for(var i=0;i<12;i++)rows.push({id:String(i+1),name:"Track "+i,artist:"Artist"});
   app.rows=rows;
   tryVerify(function(){return !!item("CloudRowArt0");});
  }
  function cleanup(){app.api="";app.visible=false;}
  function test_cache_completion_refreshes_without_new_command(){
   app.api="http://fixture/";app.firstStatus=false;app.seen=7;
   var player={song:app.rows[0],offlineOnly:true,elapsed:3000,volume:22};
   app.consume({active:true,revision:7,player:player,network:"disconnected",savedAccount:false,
                artState:"failed",artRevision:2,lyricRevision:2,lyrics:"",queue:[]});
   var current=item("CloudRowArt0"),next=item("CloudRowArt1"),other=item("CloudRowArt2");
   var before=String(current.source),second=String(next.source),third=String(other.source);
   compare(app.lyricRows.length,0);
   app.queueArtRetry("1");app.queueArtRetry("2");app.queueArtRetry("3");
   app.consume({active:true,revision:7,player:player,network:"disconnected",savedAccount:false,
                artState:"ready",artRevision:3,lyricRevision:3,lyrics:"[00:01.00]First\n[00:02.50]Second",
                thumbnailRevision:9,thumbnailId:"2",queue:[]});
   compare(app.notice,"");compare(app.activeLine,1);compare(app.lyricRows[1].text,"Second");
   verify(String(current.source)!==before);verify(String(next.source)!==second);compare(String(other.source),third);
   compare(app.imageRetryQueue,["3"]);tryCompare(current,"status",Image.Ready);tryCompare(next,"status",Image.Ready);
  }
  function test_no_duplicate_background_requests(){
   app.api="http://fixture/";app.listing="playlist";
   var player={song:app.rows[0],offlineOnly:true};
   app.sessionData={active:true,network:"connected",artState:"loading",player:player};
   app.ensureArt(true);
   app.sessionData={active:true,network:"connected",artState:"failed",player:player};
   app.ensureArt();
   app.sessionData={active:true,network:"connected",artState:"ready",player:player,batch:{running:true}};
   app.ensureArt(true);app.fetchVisibleArtwork();
  }
  function test_same_artwork_url_across_views(){
   var list=item("CloudRowArt0");tryCompare(list,"status",Image.Ready);
   var url=String(list.source),size=list.sourceSize.width;
   verify(list.cache);compare(size,128);compare(list.sourceSize.height,size);app.openFlow();
   var jacket=item("WaveArt0");verify(!!jacket);verify(jacket.cache);
   compare(String(jacket.source),url);verify(jacket.sourceSize.width>=200);
   verify(jacket.sourceSize.height>=200);tryCompare(jacket,"status",Image.Ready);
   compare(app.backgroundId,"");
   var mini=item("WaveMiniArt");verify(mini.cache);compare(mini.sourceSize.width,size);compare(String(mini.source),url);
   var w=item("WaveLibrary");w.showWall=true;
   // The five-lane wall still needs 800 / 5 pixels per tile in landscape.
   var tile=item("WaveTileArt0");verify(!!tile);verify(tile.cache);compare(tile.sourceSize.width,160);
   tryCompare(tile,"status",Image.Ready);
   compare(tile.parent.color.a,0,"do not paint the placeholder behind a decoded cover");
   compare(tile.sourceSize.height,160);compare(String(tile.source),url);
   app.thumbnailVersions={"1":3};tryVerify(function(){return String(tile.source)!==url;});tryCompare(tile,"status",Image.Ready);
  }
  function test_large_online_flow_releases_offscreen_images(){
   var queue=[];
   for(var i=0;i<100;i++)queue.push({id:String(i+1),name:"Song "+i,artist:"Artist"});
   app.rows=queue;app.listing="favorites";app.openFlow();
   var flow=item("CloudCoverFlow");compare(flow.count,100);
   var first=item("CloudQueueArt0");tryCompare(first,"status",Image.Ready);
   verify(!first.cache);compare(first.sourceSize.width,256);compare(first.sourceSize.height,256);
   flow.currentIndex=58;
   tryVerify(function(){return !item("CloudQueueArt0")&&!!item("CloudQueueArt58");});
   tryCompare(item("CloudQueueArt58"),"status",Image.Ready);
   app.visible=false;tryCompare(flow,"count",0);
   tryVerify(function(){return !item("CloudQueueArt58");});
  }
  function test_long_array_viewport_releases_art(){
   // Legacy cached queues can use an ordinary array instead of the
   // indexed catalog. A current delegate may be retained by ListView.
   var songs=[];
   for(var n=0;n<211;n++)songs.push({id:String(n+1),name:"Album "+n});
   var list=item("CloudResults");app.rows=songs;list.currentIndex=0;
   var first=item("CloudRowArt0");tryCompare(first,"status",Image.Ready);
   verify(!first.cache);
   list.positionViewAtIndex(119,ListView.Beginning);
   tryVerify(function(){var r=item("CloudRowArt119");return !!r&&r.status===Image.Ready;});
   tryVerify(function(){var r=item("CloudRowArt0");return !r||String(r.source)==="";});
   list.positionViewAtBeginning();tryCompare(item("CloudRowArt0"),"status",Image.Ready);
  }
  function test_long_flow_keeps_only_projected_sleeves(){
   var songs=[];
   for(var n=0;n<211;n++)songs.push({id:String(n+1),name:"Album "+n});
   app.rows=songs;app.openFlow();
   var w=item("WaveLibrary"),strip=item("CloudCoverFlow"),mini=item("WaveMiniArt");
   function sources(prefix){
    var count=0;
    function scan(p){
     if(p.objectName.indexOf(prefix)===0&&String(p.source)!=="")count++;
     for(var i=0;i<p.children.length;i++)scan(p.children[i]);
    }
    scan(w);return count;
   }
   tryCompare(item("WaveArt0"),"status",Image.Ready);
   compare(sources("WaveArt"),5);
   verify(!item("WaveArt0").cache);verify(!mini.cache);compare(mini.sourceSize.width,56);
   strip.position=117;w.selected=117;
   tryCompare(item("WaveArt117"),"status",Image.Ready);compare(sources("WaveArt"),5);
   w.wide=true;tryVerify(function(){return !w.turning;},950);
   compare(sources("WaveArt"),7);compare(String(mini.source),"");
   w.screenOff=true;compare(sources("WaveArt"),0);
   w.screenOff=false;tryCompare(item("WaveArt117"),"status",Image.Ready);
   w.wide=false;tryVerify(function(){return !w.turning;},950);
   compare(sources("WaveArt"),5);
   w.showWall=true;tryVerify(function(){return sources("WaveTileArt")===12;});
   w.screenOff=true;compare(sources("WaveTileArt"),0);compare(String(mini.source),"");
   w.screenOff=false;tryVerify(function(){return sources("WaveTileArt")===12;});
   compare(w.selected,117);
  }
  function test_landscape_detail_during_motion(){
   app.openFlow();var w=item("WaveLibrary");
   w.wide=true;tryCompare(item("WaveBody"),"rotation",90);
   var strip=item("CloudCoverFlow"),center=item("WaveArt0"),next=item("WaveArt1");
   tryCompare(center,"status",Image.Ready);tryCompare(next,"status",Image.Ready);
   strip.settle(1,.36);verify(strip.moving);
   verify(center.sourceSize.height>=264&&next.sourceSize.height>=264,"both covers must fill 264 display pixels while moving");
   tryCompare(strip,"moving",false);compare(next.status,Image.Ready);verify(next.sourceSize.width>=264);
  }
  function test_small_library_is_not_a_stretched_thumbnail(){
   app.rows=app.rows.slice(0,2);app.openFlow();
   var w=item("WaveLibrary");w.pressure=1;w.showWall=true;
   var tile=item("WaveTileArt0");tryCompare(tile,"status",Image.Ready);verify(tile.sourceSize.width>=230);
   w.wide=true;tryCompare(item("WaveBody"),"rotation",90);
   tile=item("WaveTileArt0");tryCompare(tile,"status",Image.Ready);verify(tile.sourceSize.height>=396);
  }
  function test_wall_rotation_reuses_decoded_page(){
   app.openFlow();var w=item("WaveLibrary");w.pressure=1;w.showWall=true;
   var tile=item("WaveTileArt0");tryCompare(tile,"status",Image.Ready);var url=String(tile.source);
   w.wide=true;tryVerify(function(){return !w.turning;},900);
   compare(tile.status,Image.Ready);compare(String(tile.source),url);
   for(var j=0;j<12;j++)tryCompare(item("WaveTileArt"+j),"status",Image.Ready);
  }
  function test_large_wall_turn_preserves_visible_covers(){
   var songs=[];
   for(var n=0;n<24;n++)songs.push({id:String(n+1),name:"Album "+n});
   app.rows=songs;app.openFlow();
   var w=item("WaveLibrary");w.pressure=1;w.showWall=true;
   var center=item("WaveColumn1"),rows=[];
   for(var i=0;i<4;i++){
    rows.push(center.songAt(i-1));
    tryCompare(item("WaveTileArt"+rows[i]),"status",Image.Ready);
   }
   w.wide=true;tryVerify(function(){return !w.turning;},900);
   compare(item("WaveColumn2"),center,"rotation must retain the middle column");
   for(var j=0;j<4;j++){
    compare(center.songAt(j-1),rows[j]);
    compare(item("WaveTileArt"+rows[j]).status,Image.Ready);
   }
   tryVerify(function(){return item("WaveBody").rotation===90;},900);
   w.wide=false;tryVerify(function(){return !w.turning&&item("WaveBody").rotation===0;},900);
   compare(item("WaveColumn1"),center);
   var found={};
   for(var k=0;k<24;k++)found[center.songAt(k)]=true;
   for(var m=0;m<24;m++)verify(found[m],"unreachable row "+m);
  }
  function test_wall_bounded_downloads_and_all_tracks(){
   var songs=[];
   for(var n=0;n<211;n++)songs.push({id:String(n+1),name:"Album "+n});
   app.rows=songs;app.openFlow();var w=item("WaveLibrary");w.pressure=1;
   var strip=item("CloudCoverFlow");strip.position=210;w.selected=210;
   verify(w.visibleArtIds().indexOf("211")>=0);
   w.showWall=true;
   var wall=item("WaveWall"),center=item("WaveColumn1");
   compare(wall.count,211);verify(w.visibleArtIds().indexOf("211")>=0);
   function stats(){
    var counts=[0,0,0];
    function walk(p){
     if(p.objectName.indexOf("WaveTileArt")===0){
      if(String(p.source)!=="")counts[0]++;
      if(p.status===Image.Loading)counts[1]++;
      if(p.status===Image.Ready)counts[2]++;
     }
     for(var j=0;j<p.children.length;j++)walk(p.children[j]);
    }
    walk(wall);return counts;
   }
   verify(stats()[0]<=1,"a cold wall must not start all requests at once");
   tryVerify(function(){return stats()[2]===12;},2500);
   w.wide=true;
   verify(!!item("WaveSpare0")&&item("WaveSpare0").tileAt(0)!==null,"start outer images before layout change");
   compare(item("WaveBody").rotation,0);
   tryVerify(function(){return !w.turning;},950);
   tryVerify(function(){return stats()[2]===20;},2000);
   w.wide=false;tryVerify(function(){return !w.turning;},950);
   tryVerify(function(){return stats()[0]===12;},750);
   compare(item("WaveColumn1"),center);compare(center.songAt(210),210);
   w.pressure=2;tryVerify(function(){return !item("WaveWall");});
   compare(w.visibleArtIds().length,0);
  }
  function test_memory_backoff(){
   app.openFlow();
   var w=item("WaveLibrary");w.pressure=1;
   var center=item("WaveArt0");tryCompare(center,"status",Image.Ready);
   verify(!center.cache);verify(center.sourceSize.width>=200);
   w.wide=true;tryCompare(item("WaveBody"),"rotation",90);verify(center.sourceSize.width>=264);
   w.showWall=true;verify(item("WaveTileArt0").sourceSize.width>=156);
   w.pressure=2;tryVerify(function(){return !item("WaveWall");});
   compare(String(item("WaveMiniArt").source),"");
   w.pressure=0;tryVerify(function(){return !!item("WaveWall");});
   tryCompare(item("WaveTileArt0"),"status",Image.Ready);
  }
  function test_catalog_list_background_keeps_online_cover_target(){
   app.listing="cached";app.rows.catalog="ticket";app.rows.catalogTotal=app.rows.length;
   app.sessionData={active:true,network:"connected",player:{song:app.rows[0],offline:true},queue:[],artState:"ready"};
   app.api="http://fixture/";app.page="player";wait(80);
   compare(app.boundedArtwork,true);verify(!app.player.catalog);
   var cover=item("CloudCatalogCover");verify(!!cover);
   verify(String(cover.targetArt).indexOf("id="+app.rows[0].id)>=0);
  }
  function test_art_retry_accepts_thumbnail_keys(){
   app.imageRetries={};app.imageRetryQueue=[];
   app.queueArtRetry("a123");app.queueArtRetry("s456");
   compare(app.imageRetryQueue.length,2);
  }
 }
}

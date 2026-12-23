import QtQuick 2.3
import QtTest 1.1
import "../../../resources/sony-cloud" as Cloud
Item {
 id:root;width:480;height:800
 Cloud.NativeCloud {id:app;visible:true;function action(cmd,arg,extra){test.command=cmd;test.arg=arg;}function poll(){}function request(method,path,data,done){} }
 Item {id:sony;objectName:"BluetoothConnect";width:480;height:800;visible:false
  property bool bluetoothStatus:true
  property var modelList:({})
  property int offCalls:0
  function bluetoothStatusToggled(){offCalls++;}
 }
 Cloud.SonyBluetoothGuard {id:guard;rootItem:root;nativeApp:app;page:sony}
 TestCase {
  id:test;name:"BluetoothAudioUI";when:windowShown
  property string command:""
  property string arg:""
  function init(){app.visible=true;app.outputMenu=false;app.volumeVisible=false;app.page="audio-output";app.pending=false;app.sessionData={active:true,busy:false,player:{volume:24},queue:[]};command="";arg="";wait(50);}
  function test_quick_balanced_selection(){app.page="home";app.volumeVisible=false;wait(30);mouseClick(findChild(app,"CloudVolumeDockHit"),20,20);verify(app.volumeVisible);wait(30);mouseClick(findChild(app,"CloudOutputShortcut"),30,30);verify(app.outputMenu);mouseClick(findChild(app,"CloudQuickOutput_balanced"),120,30);compare(command,"audio-output");compare(arg,"balanced");verify(!app.outputMenu);}
  function test_quick_switch_busy_and_back(){app.outputMenu=true;app.sessionData={busy:true,player:{volume:24},queue:[]};wait(10);verify(!findChild(app,"CloudQuickOutput_balanced").enabled);app.back();verify(!app.outputMenu);compare(command,"");}
  function test_balanced_label_and_experimental_option(){compare(app.outputName("balanced"),"4.4 mm 平衡耳机");verify(findChild(app,"CloudQuickOutput_pan-bluetooth")===null);app.sessionData={panAudioAvailable:true,audioOutput:"balanced",player:{volume:24},queue:[]};wait(10);verify(findChild(app,"CloudQuickOutput_pan-bluetooth")!==null);}
  function test_rf_off_is_requested_once(){sony.visible=true;sony.bluetoothStatus=true;sony.offCalls=0;guard.prepareOff(false);guard.prepareOff(true);guard.prepareOff(true);compare(sony.offCalls,1);guard.prepareOff(false);sony.visible=false;}
  function test_only_own_handoff_errors_appear_in_sony_panel(){
   guard.consumeStatus({revision:1,panOwned:true,kind:"scan-headphones",message:"耳机搜索失败"});
   compare(guard.message,"");guard.handoffRevision=1;
   guard.consumeStatus({revision:1,panOwned:true,busy:true,kind:"scan",message:"手机搜索失败"});
   compare(guard.message,"");
   guard.consumeStatus({revision:2,panOwned:true,kind:"audio-output",message:"切换失败"});
   compare(guard.message,"切换失败");
   guard.consumeStatus({revision:3,panOwned:false,kind:"scan",message:"手机搜索失败"});
   compare(guard.message,"");
  }
  function test_output_selection(){mouseClick(findChild(app,"CloudAudioMode_bluetooth"),120,30);compare(command,"audio-output");compare(arg,"bluetooth");mouseClick(findChild(app,"CloudAudioMode_wired"),120,30);compare(arg,"wired");}
  function test_switch_is_disabled_during_handoff(){app.sessionData={active:true,busy:true,player:{volume:24},queue:[]};wait(20);verify(!findChild(app,"CloudAudioMode_bluetooth").enabled);}
  function test_experimental_backend_is_opt_in(){verify(findChild(app,"CloudAudioMode_pan-bluetooth")===null);app.sessionData={active:true,busy:false,panAudioAvailable:true,player:{volume:24},queue:[]};wait(20);verify(findChild(app,"CloudAudioMode_pan-bluetooth")!==null);}
  function test_headphone_list_selects_audio_peer(){app.page="headphones";app.rows=[{id:"00:11:22:33:44:55",name:"Test headphones",artist:"",duration:0}];wait(20);mouseClick(findChild(app,"CloudTrackRow0"),120,30);compare(command,"select-headphone");compare(arg,"00:11:22:33:44:55");}
  function test_connected_name_and_reconnect_state(){app.sessionData={active:true,audioOutput:"pan-bluetooth",headphoneName:"HUAWEI FreeBuds 5",panAudioStatus:"ready",player:{},queue:[]};compare(findChild(app,"CloudHeadphoneName").text,"HUAWEI FreeBuds 5 · 已连接");app.sessionData={active:true,audioOutput:"pan-bluetooth",headphoneName:"HUAWEI FreeBuds 5",panAudioStatus:"reconnecting",player:{},queue:[]};compare(findChild(app,"CloudHeadphoneName").text,"HUAWEI FreeBuds 5 · 正在连接…");}
  function test_guard_tracks_page_and_removes_overlay(){guard.owned=true;sony.visible=true;app.visible=false;wait(20);var panel=findChild(sony,"SonyBluetoothOwnershipPanel");verify(panel!==null&&panel.visible);guard.owned=false;wait(20);verify(!panel.visible);sony.visible=false;}
 }
}

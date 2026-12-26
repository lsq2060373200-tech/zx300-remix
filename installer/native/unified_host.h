/* One entry in the Sony SFX. A route is an exact, build-bound observation.
 * No firmware is selected by an editable version string on removable media. */
typedef struct {const wchar_t *folder;const char *request,*receipt;} rx_prior;
typedef struct {
    int stock;
    const wchar_t *id,*witness;
    const char *witness_hash;
    const rx_prior *history;
    unsigned count;
} rx_route;
#include RX_ROUTE_TABLE

static int rx_folder(const wchar_t *path){
    DWORD a=GetFileAttributesW(path);
    return a!=INVALID_FILE_ATTRIBUTES&&(a&FILE_ATTRIBUTE_DIRECTORY)&&!(a&FILE_ATTRIBUTE_REPARSE_POINT);
}
static int rx_snapshot(const wchar_t *root,const rx_route *rule){
    wchar_t path[MAX_PATH],file[MAX_PATH];WIN32_FIND_DATAW entry;
    unsigned count=0;HANDLE search;
    if(!join(path,root,L"RX*"))return 0;
    search=FindFirstFileW(path,&entry);
    if(search==INVALID_HANDLE_VALUE){
        if(GetLastError()!=ERROR_FILE_NOT_FOUND)return 0;
    }else{
        do{
            unsigned i;
            for(i=0;i<rule->count;i++)if(!wcscmp(entry.cFileName,rule->history[i].folder))break;
            if(i==rule->count||!join(path,root,entry.cFileName)||!rx_folder(path)||
               !join(file,path,L"request.txt")||!matches(file,rule->history[i].request)||
               !join(file,path,L"result.txt")||!matches(file,rule->history[i].receipt)||
               !join(file,path,L"host-confirmed.txt")||!matches(file,rule->history[i].receipt)||
               !join(file,path,L"state")||!matches(file,RX_COMMITTED_HASH)){
                FindClose(search);return 0;
            }
            count++;
        }while(FindNextFileW(search,&entry));
        DWORD error=GetLastError();FindClose(search);
        if(error!=ERROR_NO_MORE_FILES)return 0;
    }
    if(count!=rule->count)return 0;
    /* Every retained request, including the original unversioned one, must
       belong to an acknowledged transaction. Never remove it for admission. */
    if(!join(path,root,L"ZX300-Remix.request*"))return 0;
    search=FindFirstFileW(path,&entry);
    if(search==INVALID_HANDLE_VALUE){
        if(GetLastError()!=ERROR_FILE_NOT_FOUND)return 0;
    }else{
        do{
            unsigned i;
            if(!join(path,root,entry.cFileName)){FindClose(search);return 0;}
            for(i=0;i<rule->count;i++){
                wchar_t key[64];
                if(RX_W(key,64,L"ZX300-Remix.request.",rule->history[i].folder+2)<0)continue;
                if((!wcscmp(entry.cFileName,key)||!wcscmp(entry.cFileName,L"ZX300-Remix.request"))&&
                   matches(path,rule->history[i].request))break;
            }
            if(i==rule->count){FindClose(search);return 0;}
        }while(FindNextFileW(search,&entry));
        DWORD error=GetLastError();FindClose(search);
        if(error!=ERROR_NO_MORE_FILES)return 0;
    }
    if(rule->stock){
        const wchar_t *markers[]={L".astrapod-zx300",L"ZX300-Remix-Backups",
            L"ZX300-Remix-Bootstrap-Backup",L"NW_WM_FW.UPG",L"NW_WM_FW.UPG.remix-part"};
        for(unsigned i=0;i<sizeof(markers)/sizeof(*markers);i++)
            if(!join(path,root,markers[i])||!absent(path))return 0;
        if(!join(path,root,L"ZX300-FIRST-*"))return 0;
        search=FindFirstFileW(path,&entry);
        if(search!=INVALID_HANDLE_VALUE){FindClose(search);return 0;}
        return GetLastError()==ERROR_FILE_NOT_FOUND;
    }
    if(*rule->witness){
        if(!join(path,root,rule->witness)||!rx_folder(path)||
           !join(file,path,L"bootstrap.UPG")||!matches(file,rule->witness_hash)||
           !join(file,path,L"stage2-committed")||!regular(file))return 0;
    }
    return rule->count||*rule->witness;
}

static int rx_select(const wchar_t *root){
    int selected=-1;
    for(unsigned i=0;i<RX_COUNT;i++){
        if(!rx_snapshot(root,&rx_routes[i]))continue;
        if(selected>=0)return -1;
        selected=(int)i;
    }
    return selected;
}

#ifdef RX_ROUTER_FIXTURE
/* A fixture binary has no installation branch. */
void __cdecl rx_entry(void){
    int count=0,rc=99;LPWSTR *argv=CommandLineToArgvW(GetCommandLineW(),&count);
    if(argv&&count==2){int selected=rx_select(argv[1]);rc=selected<0?99:(10+selected);}
    if(argv)LocalFree(argv);ExitProcess((UINT)rc);
}
#else
static const wchar_t *rx_router_error(int code){
    if(code>=80&&code<=85)return rx_host_message(code);
    switch(code){
    case 30:return L"请确认已授予管理员权限，并检查用户目录和安装路径。";
    case 31:case 32:case 35:return L"无法访问本机安装记录。请检查路径和权限，保留现有记录。";
    case 33:return L"无法锁定安装记录。请检查是否已有更新程序正在运行。";
    case 34:return L"安装文件保护、组件校验或 USB 检测工具解包失败，请检查临时目录和安装包。";
    case 36:return L"本机存在冲突的更新请求，请保留原始记录，勿重复刷写。";
    case 37:return sony_usb_error;
    case 38:return L"播放器的安装历史与此包不匹配。请核对系统版本和安装包，保留所有旧事务和备份。";
    case 39:case 42:case 43:case 44:return L"安装组件或路径不完整，请检查安装包和临时目录。";
    case 41:return L"无法确认 Windows 环境或校验内置运行库。尚未发送更新。";
    case 45:return L"无法启动更新助手，请检查安装目录和执行权限。";
    case 46:return L"安装目录权限恢复失败，请保留目录用于诊断。";
    default:return L"安装尚未通过核验。请保留本机和播放器记录及备份，勿重复刷写。";
    }
}
static int rx_run(int *bridge_reported){
    wchar_t base[MAX_PATH],file[MAX_PATH],sub[MAX_PATH],work[MAX_PATH],command[1024],locks[MAX_PATH];
    DWORD n=GetModuleFileNameW(NULL,base,MAX_PATH),code=99;
    int chosen=-1,resume=0,err;STARTUPINFOW start;PROCESS_INFORMATION child;
    instance=GetModuleHandleW(NULL);
    if(!n||n>=MAX_PATH||!IsUserAnAdmin()||!initialize_paths()){home[0]=0;return 30;}
    while(n&&base[n-1]!=L'\\')n--;
    if(!n)return 31;
    base[n-1]=0;
    if((err=rx_check_host(base))!=0)return err;
    if(!join(locks,home,L"router.lock"))return 32;
    if(!absent(locks)&&!regular(locks))return 32;
    host_lock=CreateFileW(locks,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(host_lock==INVALID_HANDLE_VALUE)return 33;
    if(!sony_protect(base)||!extract_tool())return 34;
    /* The original local journal takes priority over every fresh route.
       Children validate the full journal and never re-issue an intent. */
    for(unsigned i=0;i<RX_COUNT;i++){
        const rx_route *r=rx_routes+i;
        wchar_t local[MAX_PATH];
        if(!join(local,home,r->id))return 35;
        if(!r->stock){
            wchar_t parent[MAX_PATH];
            if(FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,SHGFP_TYPE_CURRENT,parent))||
               !join(sub,parent,L"ZX300-Remix")||!join(local,sub,r->id))return 35;
        }
        if(!absent(local)&&!rx_folder(local))return 35;
        if(!join(file,local,r->stock?L"journal.json":L"sony-launch-intent.txt"))return 35;
        if(!absent(file)){
            if(!regular(file)||chosen>=0)return 36;
            chosen=(int)i;resume=1;
        }
    }
    if(!resume){
        if(!find_device(drive,serial_hash))return 37;
        chosen=rx_select(drive);
        if(chosen<0)return 38;
    }
    const rx_route *route=&rx_routes[chosen];
    if(!join(sub,base,route->id)||!rx_folder(sub))return 39;
    if(route->stock){
        OSVERSIONINFOW os={0};SYSTEM_INFO info;
        os.dwOSVersionInfoSize=sizeof(os);GetNativeSystemInfo(&info);
        if(!GetVersionExW(&os))return 41;
        const wchar_t *runtime=rx_use_compat_runtime(os.dwMajorVersion,info.wProcessorArchitecture)
            ?L"runtime\\compat\\python\\python.exe":L"runtime\\python\\python.exe";
        if(!join(work,home,route->id)||!join(file,sub,runtime))return 42;
        wchar_t args[768];char output[4096];
        if(RX_W(args,768,L"-I -B \"",sub,L"\\installer\\firmware\\stock_host.py\" --work \"",
                work,L"\" --sony-transfer --check-package")<0||!run_helper(file,sub,args,output,sizeof(output),180000)){
            status(L"内置首装运行库、ADB 或文件检查未通过，未发送更新。请检查 Windows 运行库和系统组件。",0);
            return 41;
        }
        if(RX_W(command,1024,L"\"",file,L"\" -I -B \"",sub,L"\\installer\\firmware\\stock_host.py\" --work \"",
                work,L"\" --sony-transfer",RX_STOCK_POLICY,resume?L"--resume":L"--apply")<0)return 42;
    }else{
        if(!join(file,sub,L"RemixBridge.exe")||RX_W(command,1024,L"\"",file,L"\"")<0)return 43;
    }
    if(!regular(file))return 44;
    ZeroMemory(&start,sizeof(start));start.cb=sizeof(start);ZeroMemory(&child,sizeof(child));
    if(!CreateProcessW(file,command,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,sub,&start,&child))return 45;
    CloseHandle(child.hThread);sony_wait_for_exit(child.hProcess);
    if(!GetExitCodeProcess(child.hProcess,&code))code=99;
    CloseHandle(child.hProcess);
    /* Native children report their own launch errors. A hidden stock process
     * or an abnormal child exit must still surface a router warning. */
    if(!route->stock&&(code==2||code==30||code==31||code==40||
        code==42||code==43||(code>=80&&code<=85)))*bridge_reported=1;
    return (int)code;
}
void __cdecl rx_entry(void){
    int count=0,result=2;LPWSTR *argv=CommandLineToArgvW(GetCommandLineW(),&count);
    if(argv&&count==2&&!wcscmp(argv[1],L"--self-test"))result=self_test();
    else if(argv&&count==2&&!wcscmp(argv[1],L"--host-check"))result=rx_check_host(NULL);
    else if(argv&&count==1){
        int bridge_reported=0;
        result=rx_run(&bridge_reported);
        if(!sony_release()){result=46;bridge_reported=0;}
        if(host_lock!=INVALID_HANDLE_VALUE)CloseHandle(host_lock);
        if(result&&!bridge_reported){
            const wchar_t *reason=rx_router_error(result);
            status(reason,0);
            sony_warn(result,reason);
        }
    }
    if(argv)LocalFree(argv);ExitProcess((UINT)result);
}
#endif

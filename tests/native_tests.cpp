#define MINITOMATO_TEST
#include "../src/main.cpp"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

static void Check(bool ok,const char* message) {
    if (!ok) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); }
}
static void PumpUntil(const std::function<bool()>& done,DWORD timeout=2000) {
    auto end=GetTickCount64()+timeout;
    while (!done() && GetTickCount64()<end) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        Sleep(1);
    }
    Check(done(),"message loop completed before timeout");
}
static void Capture(HWND w,const wchar_t* path) {
    RECT r{}; GetClientRect(w,&r); int width=r.right,height=r.bottom;
    auto dc=GetDC(w), mem=CreateCompatibleDC(dc); auto bitmap=CreateCompatibleBitmap(dc,width,height); auto old=SelectObject(mem,bitmap);
    Check(PrintWindow(w,mem,PW_CLIENTONLY)!=FALSE,"render window for visual QA");
    SelectObject(mem,old);
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    std::vector<unsigned char> pixels(width*height*4);
    Check(GetDIBits(mem,bitmap,0,height,pixels.data(),&info,DIB_RGB_COLORS)!=0,"read screenshot pixels");
    BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+static_cast<DWORD>(pixels.size());
    FILE* file=nullptr; _wfopen_s(&file,path,L"wb"); Check(file!=nullptr,"open screenshot");
    fwrite(&header,sizeof(header),1,file); fwrite(&info.bmiHeader,sizeof(info.bmiHeader),1,file); fwrite(pixels.data(),pixels.size(),1,file); fclose(file);
    DeleteObject(bitmap); DeleteDC(mem); ReleaseDC(w,dc);
}
static BOOL CALLBACK CheckMonitor(HMONITOR monitor,HDC,LPRECT,LPARAM) {
    MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(monitor,&mi);
    RECT r{mi.rcWork.left+10,mi.rcWork.top+10,mi.rcWork.left+210,mi.rcWork.top+110};
    auto c=tomato::Constrain(r); Check(EqualRect(&r,&c)!=FALSE,"preserve valid coordinates on every monitor");
    r={mi.rcWork.right-5,mi.rcWork.bottom-5,mi.rcWork.right+195,mi.rcWork.bottom+95};
    c=tomato::Constrain(r); Check(c.right<=mi.rcWork.right && c.bottom<=mi.rcWork.bottom,"clamp to monitor work area"); return TRUE;
}
static tomato::Application* activeApp=nullptr;
static int reminders=0;
static bool menuObserved=false;
static ULONGLONG menuWaitEnd=0;
static VOID CALLBACK Dismiss(HWND,UINT,UINT_PTR,DWORD) {
    if (activeApp->dialog) { ++reminders; SendMessageW(activeApp->dialog,WM_COMMAND,tomato::DialogOK,0); }
}
int main() {
    using namespace tomato;
    CreateDirectoryW(L"build",nullptr);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto s=ParseSettings(R"({"focus_minutes":45,"break_minutes":12,"root_position":{"x":-1000,"y":20},"float_position":{"x":50,"y":-200},"extra":[true,null,{"a":1.5}]})");
    Check(s.focusMinutes==45 && s.breakMinutes==12 && s.root.x==-1000 && s.floating.y==-200,"load legacy Python JSON including negative positions");
    Check(ParseSettings(SerializeSettings(s)).root.x==-1000,"JSON round trip");
    auto appearance=ParseSettings(R"({"float_scale":150,"float_opacity":40})");
    Check(appearance.floatScale==150 && appearance.floatOpacity==40,"read float appearance");
    appearance=ParseSettings(SerializeSettings(appearance));
    Check(appearance.floatScale==150 && appearance.floatOpacity==40,"persist float appearance");
    appearance=ParseSettings(R"({"float_scale":201,"float_opacity":0})");
    Check(appearance.floatScale==100 && appearance.floatOpacity==75,"invalid appearance uses defaults");
    for (auto bad : {"", "[]", "null", "{", "{\"focus_minutes\":12,}", "{\"focus_minutes\":12}garbage"}) Check(ParseSettings(bad).focusMinutes==25,"corrupt config falls back");
    for (auto bad : {"0", "-1", "1000", "true", "1.5", "999999999999999999999999999999", "\"25\""}) {
        Check(ParseSettings(std::string("{\"focus_minutes\":")+bad+"}").focusMinutes==25,"validate duration type and bounds");
    }
    Check(ParseSettings("{\"focus_minutes\":999,\"break_minutes\":1}").focusMinutes==999,"maximum duration");
    Timer clock; clock.Start(false,100,60000); Check(clock.Remaining(100)==60 && clock.Remaining(101)==60,"ceil seconds");
    Check(!clock.Expired(60099) && clock.Expired(60100) && clock.Remaining(900000)==0,"deadline and sleep resume");
    clock.Stop(); Check(!clock.Expired(900000),"stopped timer cannot expire");
    wchar_t temp[MAX_PATH]{}; GetTempPathW(MAX_PATH,temp);
    std::wstring path=std::wstring(temp)+L"MiniTomato-test-"+std::to_wstring(GetCurrentProcessId())+L".json";
    Check(SaveSettings(path,s),"atomic settings write"); Check(LoadSettings(path).floating.y==-200,"read atomic settings");
    Check(!SaveSettings(L"",s),"unavailable persistence fails safely");
    {
        Application app; app.path=path; app.settings=s;
        auto began=GetTickCount64(); Check(app.Initialize(GetModuleHandleW(nullptr)),"initialize native application");
        std::printf("Native initialization including first paint: %llu ms\n",GetTickCount64()-began);
        Check(IsWindowVisible(app.main) && app.trayAdded,"main window and tray ready");
        RECT mainRect{}; GetWindowRect(app.main,&mainRect);
        Check(mainRect.right-mainRect.left==mainRect.bottom-mainRect.top,"main window including caption is square");
        EnumDisplayMonitors(nullptr,nullptr,CheckMonitor,0);
        for (UINT dpi : {96u,120u,144u,192u}) {
            auto dc=GetDC(app.main); auto font=Font(48,dpi,true); auto old=SelectObject(dc,font); SIZE size{};
            GetTextExtentPoint32W(dc,L"999:00",6,&size);
            Check(size.cx<=Scale(200,dpi) && size.cy<=Scale(100,dpi),"maximum countdown text fits at 100/125/150/200 percent DPI");
            SelectObject(dc,old); DeleteObject(font); ReleaseDC(app.main,dc);
        }
        SetWindowTextW(app.focusEdit,L"999"); SetWindowTextW(app.breakEdit,L"1"); app.Start(false);
        Check(app.timer.active && !app.timer.isBreak && app.settings.focusMinutes==999,"start maximum focus duration");
        BYTE alpha=0; DWORD flags=0; GetLayeredWindowAttributes(app.floating,nullptr,&alpha,&flags);
        Check(alpha==191 && (GetWindowLongW(app.floating,GWL_EXSTYLE)&WS_EX_TOPMOST),"translucent topmost float");
        auto region=CreateRectRgn(0,0,0,0);
        Check(GetWindowRgn(app.floating,region)!=ERROR && !PtInRegion(region,0,0) && PtInRegion(region,20,20),"float has rounded transparent corners");
        DeleteObject(region);
        // All size presets update the existing window without resetting its deadline.
        auto deadline=app.timer.deadline; auto floating=app.floating;
        for (int i=0;i<5;++i) {
            app.Command(SizeFirst+i); RECT r{}; GetWindowRect(app.floating,&r);
            Check(r.right-r.left==app.FloatPixels(200,Dpi(app.floating)) && r.bottom-r.top==app.FloatPixels(100,Dpi(app.floating)),"apply size preset");
            Check(app.floating==floating && app.timer.deadline==deadline,"appearance changes preserve running timer");
            Check(LoadSettings(path).floatScale==FloatSizes[i],"size preset saved");
            app.Command(OpacityFirst+i); GetLayeredWindowAttributes(app.floating,nullptr,&alpha,&flags);
            Check(alpha==MulDiv(FloatOpacities[i],255,100),"apply opacity preset");
            Check(LoadSettings(path).floatOpacity==FloatOpacities[i],"opacity preset saved");
        }
        app.Command(ResetAppearance);
        Check(app.settings.floatScale==100 && app.settings.floatOpacity==75,"restore default appearance");
        SetFocus(app.start); UpdateWindow(app.main); UpdateWindow(app.floating);
        Capture(app.main,L"build/main.bmp"); Capture(app.floating,L"build/float.bmp");
        // Borderless dragging uses non-client hit testing: exercise its right click.
        menuWaitEnd=GetTickCount64()+2000;
        UINT_PTR menuCloser=SetTimer(nullptr,0,20,[](HWND,UINT,UINT_PTR id,DWORD) {
            GUITHREADINFO info{sizeof(info)}; GetGUIThreadInfo(GetCurrentThreadId(),&info);
            menuObserved=(info.flags & GUI_INMENUMODE)!=0;
            // Foreground activation can dispatch this timer before the menu opens.
            if (!menuObserved && GetTickCount64()<menuWaitEnd) return;
            EndMenu(); KillTimer(nullptr,id);
        });
        SendMessageW(app.floating,WM_NCRBUTTONUP,HTCAPTION,0);
        KillTimer(nullptr,menuCloser); Check(menuObserved,"floating window right click opens menu");
        deadline=app.timer.deadline;
        SendMessageW(app.main,WM_CLOSE,0,0);
        Check(!IsWindowVisible(app.main) && app.timer.active && !app.dialog && app.timer.deadline==deadline,"close hides directly to tray without dialog or resetting timer");
        app.ShowMain(); Check(IsWindowVisible(app.main),"restore from tray");
        app.Start(true); Check(app.timer.isBreak,"tray break command replaces current timer");
        app.Stop(); Check(!app.timer.active && !app.floating,"stop destroys float");
        SetWindowTextW(app.focusEdit,L"0"); SetWindowTextW(app.breakEdit,L""); app.ReadDurations();
        Check(app.settings.focusMinutes==25 && app.settings.breakMinutes==5,"empty and zero inputs use defaults");
        // Exercise actual WM_TIMER, modal reminders and both automatic transitions.
        app.testDuration=30; activeApp=&app; UINT_PTR closer=SetTimer(nullptr,0,10,Dismiss); app.Start(false);
        PumpUntil([&] { return reminders>=1 && app.timer.active && app.timer.isBreak; });
        PumpUntil([&] { return reminders>=2 && app.timer.active && !app.timer.isBreak; });
        app.Stop(); KillTimer(nullptr,closer);
        Check(!app.timer.active,"stop after repeated phase transitions");
        auto openAbout=[&]() {
            // A one-shot message triggers the dialog button once its HWND exists.
            activeApp=&app;
            UINT_PTR id=SetTimer(nullptr,0,10,[](HWND,UINT,UINT_PTR id,DWORD) {
                if (activeApp->dialog) {
                    KillTimer(nullptr,id);
                    UpdateWindow(activeApp->dialog);
                    Capture(activeApp->dialog,L"build/about.bmp");
                    SendMessageW(activeApp->dialog,WM_COMMAND,DialogOK,0);
                }
            });
            int result=app.ShowDialog(2,L"桌面番茄钟"); KillTimer(nullptr,id); Check(result==DialogOK,"close about dialog");
        };
        openAbout();
        app.Exit(); Check(!IsWindow(app.main) && !app.trayAdded,"exit cleans native resources and tray");
    }
    DeleteFileW(path.c_str());
    std::puts("PASS: settings, timing, native windows, tray, reminders and automatic cycles");
    return 0;
}

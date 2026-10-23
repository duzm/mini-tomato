#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commctrl.h>
#include <algorithm>
#include <string>
#include <map>
#include "settings.h"
#include "timer.h"
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comctl32.lib")

namespace tomato {
constexpr wchar_t MainClass[] = L"MiniTomato.Native.Main";
constexpr wchar_t FloatClass[] = L"MiniTomato.Native.Float";
constexpr wchar_t DialogClass[] = L"MiniTomato.Native.Dialog";
constexpr wchar_t AppName[] = L"迷你番茄钟";
constexpr wchar_t ProjectUrl[] = L"https://github.com/duzm/mini-tomato";
constexpr UINT TrayMessage = WM_APP + 1;
constexpr UINT TickId = 1, SaveId = 2;
enum { FocusEdit = 100, BreakEdit, StartButton, AboutButton, ToggleWindow = 200, StartFocus, StartBreak, StopTimer, Quit, DialogOK = 300, DialogLink = 303 };
constexpr int SizeFirst=400, OpacityFirst=420, ResetAppearance=440;
constexpr int FloatSizes[] = {75,100,125,150,200};
constexpr int FloatOpacities[] = {40,60,75,90,100};
constexpr COLORREF Ink = RGB(51,51,51);
constexpr COLORREF MainBackground = RGB(244,248,245), CardBackground = RGB(255,255,255);
constexpr COLORREF FloatBackground = RGB(246,247,249), FloatBorder = RGB(205,210,217);
constexpr int MainSide = 360;

int Scale(int value, UINT dpi) { return MulDiv(value, static_cast<int>(dpi), 96); }
UINT Dpi(HWND w) { return GetDpiForWindow(w); }
RECT Constrain(RECT rect) {
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST), &info);
    int width = rect.right-rect.left, height = rect.bottom-rect.top;
    rect.left = std::clamp(rect.left, info.rcWork.left, std::max(info.rcWork.left, info.rcWork.right-width));
    rect.top = std::clamp(rect.top, info.rcWork.top, std::max(info.rcWork.top, info.rcWork.bottom-height));
    rect.right = rect.left+width; rect.bottom = rect.top+height;
    return rect;
}
HFONT Font(int size, UINT dpi, bool bold = false) {
    return CreateFontW(-Scale(size,dpi),0,0,0,bold ? FW_BOLD : FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
}
void Text(HDC dc, const wchar_t* text, RECT rect, HFONT font, UINT flags = DT_CENTER | DT_VCENTER | DT_SINGLELINE, COLORREF color = Ink) {
    auto old = SelectObject(dc,font); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color);
    DrawTextW(dc,text,-1,&rect,flags); SelectObject(dc,old);
}

class Application {
public:
    HINSTANCE instance = nullptr;
    HWND main = nullptr, floating = nullptr, dialog = nullptr, focusEdit = nullptr, breakEdit = nullptr, start = nullptr, about = nullptr;
    HFONT labelFont = nullptr, inputFont = nullptr, buttonFont = nullptr, linkFont = nullptr;
    HBRUSH mainBackground = CreateSolidBrush(MainBackground), cardBackground = CreateSolidBrush(CardBackground);
    HICON icon = nullptr;
    HICON trayIcon = nullptr;
    std::map<int,HICON> icons;
    Settings settings;
    Timer timer;
    std::wstring path;
    NOTIFYICONDATAW tray{sizeof(tray)};
    UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    int sessionFocus = 25, sessionBreak = 5;
    bool trayAdded = false, ready = false, quitting = false;
    int dialogKind = 0, dialogResult = 0;
    std::wstring dialogText;
    UINT dialogDpi = 96;
    // Only the test harness changes this to accelerate real WM_TIMER transitions.
    std::uint64_t testDuration = 0;

    ~Application() {
        RemoveTray();
        for (auto font : {labelFont,inputFont,buttonFont,linkFont}) if (font) DeleteObject(font);
        DeleteObject(mainBackground); DeleteObject(cardBackground);
        for (auto& item : icons) DestroyIcon(item.second);
    }
    HICON IconForSize(int size) {
        auto found=icons.find(size);
        if (found!=icons.end()) return found->second;
        auto loaded=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(1),IMAGE_ICON,size,size,0));
        if (loaded) icons.emplace(size,loaded);
        return loaded;
    }
    void UpdateWindowIcons(HWND w) {
        UINT dpi=Dpi(w);
        SendMessageW(w,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(IconForSize(GetSystemMetricsForDpi(SM_CXSMICON,dpi))));
        SendMessageW(w,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(IconForSize(GetSystemMetricsForDpi(SM_CXICON,dpi))));
    }
    void Save() { if (!path.empty()) SaveSettings(path,settings); }
    void SavePosition(HWND w, Position& position) {
        if (!w || IsIconic(w)) return;
        RECT r{}; GetWindowRect(w,&r); position = {r.left,r.top,true}; Save();
    }
    void MoveIntoWorkArea(HWND w) {
        RECT r{}; GetWindowRect(w,&r); auto c = Constrain(r);
        SetWindowPos(w,nullptr,c.left,c.top,0,0,SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    HWND Control(HWND parent, const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
        return CreateWindowExW(0,cls,text,WS_CHILD | WS_VISIBLE | style,0,0,1,1,parent,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);
    }
    void Layout() {
        UINT dpi = Dpi(main);
        RECT client{}; GetClientRect(main,&client);
        int width=MulDiv(client.right,96,dpi), height=MulDiv(client.bottom,96,dpi);
        int cardWidth=(width-64)/2;
        for (auto f : {labelFont,inputFont,buttonFont}) if (f) DeleteObject(f);
        labelFont = Font(15,dpi); inputFont = Font(35,dpi,true); buttonFont = Font(20,dpi);
        auto place = [&](HWND w,int x,int y,int width,int height,HFONT f) {
            SetWindowPos(w,nullptr,Scale(x,dpi),Scale(y,dpi),Scale(width,dpi),Scale(height,dpi),SWP_NOZORDER | SWP_NOACTIVATE);
            SendMessageW(w,WM_SETFONT,reinterpret_cast<WPARAM>(f),TRUE);
        };
        place(focusEdit,24+(cardWidth-110)/2,98,110,46,inputFont);
        place(breakEdit,40+cardWidth+(cardWidth-110)/2,98,110,46,inputFont);
        place(start,24,height-83,width-48,46,buttonFont); place(about,width-64,height-29,40,22,labelFont);
        InvalidateRect(main,nullptr,TRUE);
    }
    void RoundFloat(HWND w) {
        RECT r{}; GetClientRect(w,&r); int radius=FloatPixels(24,Dpi(w));
        auto region=CreateRoundRectRgn(0,0,r.right+1,r.bottom+1,radius,radius);
        if (region && !SetWindowRgn(w,region,TRUE)) DeleteObject(region);
    }
    int FloatPixels(int value,UINT dpi) const { return MulDiv(Scale(value,dpi),settings.floatScale,100); }
    void ApplyFloatAppearance() {
        if (!floating) return;
        UINT dpi=Dpi(floating);
        SetWindowPos(floating,nullptr,0,0,FloatPixels(200,dpi),FloatPixels(100,dpi),SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        RoundFloat(floating); MoveIntoWorkArea(floating);
        SetLayeredWindowAttributes(floating,0,static_cast<BYTE>(MulDiv(settings.floatOpacity,255,100)),LWA_ALPHA);
        InvalidateRect(floating,nullptr,FALSE);
    }
    static LRESULT CALLBACK EditProc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
        if (msg == WM_CHAR && wp >= 32 && (wp < '0' || wp > '9')) return 0;
        if (msg == WM_PASTE) {
            if (!OpenClipboard(w)) return 0;
            auto data = GetClipboardData(CF_UNICODETEXT);
            auto text = data ? static_cast<const wchar_t*>(GlobalLock(data)) : nullptr;
            bool valid = text != nullptr;
            if (text) { for (auto p=text; *p; ++p) if (*p < L'0' || *p > L'9') valid=false; GlobalUnlock(data); }
            CloseClipboard(); if (!valid) return 0;
        }
        return DefSubclassProc(w,msg,wp,lp);
    }
    int ReadMinutes(HWND edit,int fallback) {
        wchar_t text[16]{}; GetWindowTextW(edit,text,16);
        wchar_t* end = nullptr; long n = wcstol(text,&end,10);
        return end != text && *end == 0 && n >= 1 && n <= 999 ? static_cast<int>(n) : fallback;
    }
    void ReadDurations() {
        settings.focusMinutes=ReadMinutes(focusEdit,25); settings.breakMinutes=ReadMinutes(breakEdit,5);
        SetWindowTextW(focusEdit,std::to_wstring(settings.focusMinutes).c_str());
        SetWindowTextW(breakEdit,std::to_wstring(settings.breakMinutes).c_str());
        Save();
    }
    bool AddTray() {
        tray.hWnd=main; tray.uID=1; tray.uFlags=NIF_MESSAGE | NIF_ICON | NIF_TIP;
        trayIcon=IconForSize(GetSystemMetricsForDpi(SM_CXSMICON,GetDpiForSystem()));
        tray.uCallbackMessage=TrayMessage; tray.hIcon=trayIcon; wcscpy_s(tray.szTip,AppName);
        trayAdded=Shell_NotifyIconW(NIM_ADD,&tray) != FALSE;
        return trayAdded;
    }
    void RemoveTray() { if (trayAdded) { Shell_NotifyIconW(NIM_DELETE,&tray); trayAdded=false; } }
    void ShowMain() { ShowWindow(main,SW_RESTORE); MoveIntoWorkArea(main); SetForegroundWindow(main); }
    void HideMain() {
        // Never strand the application if Explorer cannot create its tray icon.
        if (!trayAdded && !AddTray()) { ShowMain(); return; }
        SavePosition(main,settings.root); ShowWindow(main,SW_HIDE);
    }
    void TrayMenu() {
        if (dialog) { SetForegroundWindow(dialog); return; }
        auto menu=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING,ToggleWindow,IsWindowVisible(main) ? L"最小化窗口" : L"显示窗口");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,StartFocus,L"开始专注"); AppendMenuW(menu,MF_STRING,StartBreak,L"开始休息");
        if (timer.active) AppendMenuW(menu,MF_STRING,StopTimer,L"停止计时");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        auto sizes=CreatePopupMenu(), opacity=CreatePopupMenu();
        for (int i=0;i<5;++i) {
            auto label=std::to_wstring(FloatSizes[i])+L"%";
            AppendMenuW(sizes,MF_STRING | (settings.floatScale==FloatSizes[i] ? MF_CHECKED : 0),SizeFirst+i,label.c_str());
            label=std::to_wstring(FloatOpacities[i])+L"%"+(FloatOpacities[i]==100 ? L"（不透明）" : L"");
            AppendMenuW(opacity,MF_STRING | (settings.floatOpacity==FloatOpacities[i] ? MF_CHECKED : 0),OpacityFirst+i,label.c_str());
        }
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(sizes),L"倒计时大小");
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(opacity),L"不透明度");
        AppendMenuW(menu,MF_STRING,ResetAppearance,L"恢复默认外观");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr); AppendMenuW(menu,MF_STRING,Quit,L"退出");
        POINT point{}; GetCursorPos(&point); SetForegroundWindow(main);
        int command=TrackPopupMenu(menu,TPM_RETURNCMD | TPM_RIGHTBUTTON,point.x,point.y,0,main,nullptr);
        DestroyMenu(menu); PostMessageW(main,WM_NULL,0,0);
        if (command) Command(command);
    }
    void Stop() {
        timer.Stop(); KillTimer(main,TickId);
        if (floating) { SavePosition(floating,settings.floating); DestroyWindow(floating); floating=nullptr; }
        if (start) SetWindowTextW(start,L"开始");
    }
    void BeginPhase(bool rest) {
        timer.Start(rest,GetTickCount64(),testDuration ? testDuration : static_cast<std::uint64_t>(rest ? sessionBreak : sessionFocus)*60000);
        if (!floating) {
            MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromWindow(main,MONITOR_DEFAULTTONEAREST),&mi);
            int x=settings.floating.saved ? settings.floating.x : mi.rcWork.right-250;
            int y=settings.floating.saved ? settings.floating.y : mi.rcWork.bottom-150;
            floating=CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW,FloatClass,L"倒计时",WS_POPUP,x,y,200,100,nullptr,nullptr,instance,this);
            if (!floating) { timer.Stop(); MessageBoxW(main,L"无法创建倒计时窗口。",AppName,MB_OK | MB_ICONERROR); return; }
            ApplyFloatAppearance();
            ShowWindow(floating,SW_SHOWNOACTIVATE);
        }
        SetWindowTextW(start,L"停止"); InvalidateRect(floating,nullptr,FALSE);
        SetTimer(main,TickId,100,nullptr);
    }
    void Start(bool rest) {
        ReadDurations(); sessionFocus=settings.focusMinutes; sessionBreak=settings.breakMinutes;
        Stop(); BeginPhase(rest);
    }
    void Tick() {
        // Defer completion while the about dialog is active. This avoids
        // nesting modal loops or losing the completion reminder.
        if (!timer.active || dialog) return;
        if (timer.Expired(GetTickCount64())) {
            bool rest=timer.isBreak; Stop();
            MessageBeep(MB_ICONINFORMATION);
            ShowDialog(1,rest ? L"准备开始专注" : L"准备开始休息");
            if (!quitting) BeginPhase(!rest);
        } else if (floating) InvalidateRect(floating,nullptr,FALSE);
    }
    void Exit() {
        quitting=true; ReadDurations(); SavePosition(main,settings.root); Stop(); RemoveTray(); DestroyWindow(main);
    }
    void Command(int id) {
        if (dialog) { SetForegroundWindow(dialog); return; }
        if ((id>=SizeFirst && id<SizeFirst+5) || (id>=OpacityFirst && id<OpacityFirst+5) || id==ResetAppearance) {
            if (id>=SizeFirst && id<SizeFirst+5) settings.floatScale=FloatSizes[id-SizeFirst];
            else if (id>=OpacityFirst && id<OpacityFirst+5) settings.floatOpacity=FloatOpacities[id-OpacityFirst];
            else { settings.floatScale=100; settings.floatOpacity=75; }
            ApplyFloatAppearance();
            if (floating) SavePosition(floating,settings.floating); else Save();
            return;
        }
        switch (id) {
        case StartButton: if (timer.active) Stop(); else Start(false); break;
        case StartFocus: Start(false); break; case StartBreak: Start(true); break;
        case StopTimer: Stop(); break; case Quit: Exit(); break;
        case ToggleWindow: if (IsWindowVisible(main)) HideMain(); else ShowMain(); break;
        case AboutButton: ShowDialog(2,L"桌面番茄钟"); break;
        }
    }
    void DrawButton(const DRAWITEMSTRUCT& item) {
        bool help=item.CtlID==AboutButton, primary=!help;
        {
            FillRect(item.hDC,&item.rcItem,mainBackground);
            if (!help) {
                COLORREF color=(item.itemState & ODS_SELECTED) ? RGB(39,85,61) : RGB(53,111,79);
                auto brush=CreateSolidBrush(color);
                auto oldBrush=SelectObject(item.hDC,brush), oldPen=SelectObject(item.hDC,GetStockObject(NULL_PEN));
                int radius=Scale(16,Dpi(item.hwndItem));
                RoundRect(item.hDC,item.rcItem.left,item.rcItem.top,item.rcItem.right,item.rcItem.bottom,radius,radius);
                SelectObject(item.hDC,oldPen); SelectObject(item.hDC,oldBrush); DeleteObject(brush);
            }
            wchar_t text[64]{}; GetWindowTextW(item.hwndItem,text,64);
            auto font=Font(help ? 12 : (item.CtlID==StartButton || (item.CtlID==DialogOK && dialogKind==1)) ? 18 : 15,Dpi(item.hwndItem),primary);
            auto old=SelectObject(item.hDC,font); SetBkMode(item.hDC,TRANSPARENT);
            SetTextColor(item.hDC,primary ? RGB(255,255,255) : RGB(108,129,116));
            auto rect=item.rcItem; DrawTextW(item.hDC,text,-1,&rect,DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(item.hDC,old); DeleteObject(font);
            return;
        }
    }
    int ShowDialog(int kind,const wchar_t* message) {
        if (dialog) return 0;
        dialogKind=kind; dialogResult=0; dialogText=message;
        HWND reference=floating ? floating : main;
        MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromWindow(reference,MONITOR_DEFAULTTONEAREST),&mi);
        if (kind==1 && settings.floating.saved) {
            POINT point{settings.floating.x,settings.floating.y};
            GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&mi);
        }
        dialogDpi=Dpi(reference); int width=Scale(MainSide,dialogDpi), height=Scale(kind==2 ? MainSide : 260,dialogDpi);
        RECT parent{}; GetWindowRect(main,&parent);
        int x=IsWindowVisible(main) ? (parent.left+parent.right-width)/2 : (mi.rcWork.left+mi.rcWork.right-width)/2;
        int y=IsWindowVisible(main) ? (parent.top+parent.bottom-height)/2 : (mi.rcWork.top+mi.rcWork.bottom-height)/2;
        dialog=CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME,DialogClass,kind==2 ? L"关于" : L"时间到",WS_CAPTION | WS_SYSMENU,x,y,width,height,main,nullptr,instance,this);
        if (!dialog) return 0;
        UpdateWindowIcons(dialog);
        EnableWindow(main,FALSE); MoveIntoWorkArea(dialog); ShowWindow(dialog,SW_SHOW); SetForegroundWindow(dialog);
        MSG msg{};
        while (dialog) {
            int result=GetMessageW(&msg,nullptr,0,0);
            if (result<=0) { quitting=true; if (result==0) PostQuitMessage(static_cast<int>(msg.wParam)); break; }
            if (!IsDialogMessageW(dialog,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        }
        EnableWindow(main,TRUE); if (IsWindowVisible(main)) SetForegroundWindow(main);
        return dialogResult;
    }
    void LayoutDialog(HWND w) {
        RECT r{}; GetClientRect(w,&r); UINT dpi=Dpi(w);
        if (dialogKind==2) {
            SetWindowPos(GetDlgItem(w,DialogOK),nullptr,Scale(24,dpi),r.bottom-Scale(70,dpi),r.right-Scale(48,dpi),Scale(46,dpi),SWP_NOZORDER);
            auto link=GetDlgItem(w,DialogLink);
            if (linkFont) DeleteObject(linkFont);
            linkFont=Font(14,dpi);
            SendMessageW(link,WM_SETFONT,reinterpret_cast<WPARAM>(linkFont),TRUE);
            SetWindowPos(link,nullptr,Scale(24,dpi),Scale(211,dpi),r.right-Scale(48,dpi),Scale(24,dpi),SWP_NOZORDER);
        } else SetWindowPos(GetDlgItem(w,DialogOK),nullptr,Scale(24,dpi),r.bottom-Scale(70,dpi),r.right-Scale(48,dpi),Scale(46,dpi),SWP_NOZORDER);
        InvalidateRect(w,nullptr,TRUE);
    }
    LRESULT Handle(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        if (msg==taskbarCreated) { trayAdded=false; if (!AddTray()) ShowMain(); return 0; }
        switch (msg) {
        case WM_CREATE:
            focusEdit=Control(w,L"EDIT",std::to_wstring(settings.focusMinutes).c_str(),ES_CENTER | ES_NUMBER | WS_TABSTOP,FocusEdit);
            breakEdit=Control(w,L"EDIT",std::to_wstring(settings.breakMinutes).c_str(),ES_CENTER | ES_NUMBER | WS_TABSTOP,BreakEdit);
            for (auto e : {focusEdit,breakEdit}) { SendMessageW(e,EM_SETLIMITTEXT,3,0); SetWindowSubclass(e,EditProc,1,0); }
            start=Control(w,L"BUTTON",L"开始",BS_OWNERDRAW | WS_TABSTOP,StartButton);
            about=Control(w,L"BUTTON",L"关于",BS_OWNERDRAW | WS_TABSTOP,AboutButton);
            return 0;
        case WM_COMMAND:
            if ((LOWORD(wp)==FocusEdit || LOWORD(wp)==BreakEdit) && HIWORD(wp)==EN_KILLFOCUS && ready && !quitting) {
                settings.focusMinutes=ReadMinutes(focusEdit,25); settings.breakMinutes=ReadMinutes(breakEdit,5); Save();
            } else if (HIWORD(wp)==BN_CLICKED) Command(LOWORD(wp));
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{}; auto dc=BeginPaint(w,&ps); RECT r{}; GetClientRect(w,&r); FillRect(dc,&r,mainBackground);
            UINT dpi=Dpi(w); int width=MulDiv(r.right,96,dpi), cardWidth=(width-64)/2;
            for (int i=0;i<2;++i) {
                int left=24+i*(cardWidth+16);
                auto pen=CreatePen(PS_SOLID,1,RGB(224,233,226));
                auto oldPen=SelectObject(dc,pen), oldBrush=SelectObject(dc,cardBackground);
                RoundRect(dc,Scale(left,dpi),Scale(24,dpi),Scale(left+cardWidth,dpi),Scale(216,dpi),Scale(18,dpi),Scale(18,dpi));
                SelectObject(dc,oldBrush); SelectObject(dc,oldPen); DeleteObject(pen);
                RECT label{Scale(left,dpi),Scale(47,dpi),Scale(left+cardWidth,dpi),Scale(70,dpi)};
                Text(dc,i==0 ? L"专注" : L"休息",label,labelFont);
                label.top=Scale(168,dpi); label.bottom=Scale(191,dpi); Text(dc,L"分钟",label,labelFont);
            }
            EndPaint(w,&ps); return 0;
        }
        case WM_CTLCOLOREDIT: SetTextColor(reinterpret_cast<HDC>(wp),Ink); SetBkColor(reinterpret_cast<HDC>(wp),CardBackground); return reinterpret_cast<LRESULT>(cardBackground);
        case WM_DRAWITEM: DrawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
        case WM_LBUTTONDOWN: SetFocus(w); return 0;
        case WM_SIZE: if (wp==SIZE_MINIMIZED && ready) HideMain(); return 0;
        case WM_EXITSIZEMOVE: MoveIntoWorkArea(w); SavePosition(w,settings.root); return 0;
        case WM_MOVE: if (ready && !IsIconic(w) && IsWindowVisible(w)) SetTimer(w,SaveId,200,nullptr); return 0;
        case WM_TIMER: if (wp==TickId) Tick(); else if (wp==SaveId) { KillTimer(w,SaveId); SavePosition(w,settings.root); } return 0;
        case WM_DPICHANGED: {
            auto rect=reinterpret_cast<RECT*>(lp); int side=Scale(MainSide,HIWORD(wp));
            SetWindowPos(w,nullptr,rect->left,rect->top,side,side,SWP_NOZORDER | SWP_NOACTIVATE); UpdateWindowIcons(w); Layout(); return 0;
        }
        case WM_DISPLAYCHANGE: MoveIntoWorkArea(w); if (floating) MoveIntoWorkArea(floating); return 0;
        case TrayMessage:
            if (lp==WM_LBUTTONUP) { if (dialog) SetForegroundWindow(dialog); else Command(ToggleWindow); }
            else if (lp==WM_RBUTTONUP || lp==WM_CONTEXTMENU) TrayMenu(); return 0;
        case WM_CLOSE: {
            if (dialog) { SetForegroundWindow(dialog); return 0; }
            HideMain(); return 0;
        }
        case WM_QUERYENDSESSION: ReadDurations(); SavePosition(main,settings.root); if (floating) SavePosition(floating,settings.floating); return TRUE;
        case WM_ENDSESSION: if (wp) RemoveTray(); return 0;
        case WM_DESTROY: RemoveTray(); PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(w,msg,wp,lp);
    }
    LRESULT HandleFloat(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{}; auto dc=BeginPaint(w,&ps); RECT r{}; GetClientRect(w,&r);
            // Paint into a buffer so the 100 ms timer never flashes a blank frame.
            auto buffer=CreateCompatibleDC(dc); auto bitmap=CreateCompatibleBitmap(dc,r.right,r.bottom); auto old=SelectObject(buffer,bitmap);
            auto fill=CreateSolidBrush(FloatBackground); FillRect(buffer,&r,fill);
            auto pen=CreatePen(PS_SOLID,Scale(1,Dpi(w)),FloatBorder);
            auto oldBrush=SelectObject(buffer,fill), oldPen=SelectObject(buffer,pen);
            int radius=FloatPixels(24,Dpi(w)); RoundRect(buffer,0,0,r.right,r.bottom,radius,radius);
            SelectObject(buffer,oldPen); SelectObject(buffer,oldBrush); DeleteObject(pen); DeleteObject(fill);
            auto seconds=timer.Remaining(GetTickCount64()); wchar_t text[32]{};
            swprintf_s(text,L"%02llu:%02llu",seconds/60,seconds%60);
            int size=MulDiv(seconds/60 >= 100 ? 48 : 58,settings.floatScale,100); auto font=Font(size,Dpi(w),true); Text(buffer,text,r,font); DeleteObject(font);
            BitBlt(dc,0,0,r.right,r.bottom,buffer,0,0,SRCCOPY); SelectObject(buffer,old); DeleteObject(bitmap); DeleteDC(buffer); EndPaint(w,&ps); return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_NCHITTEST: return HTCAPTION;
        case WM_EXITSIZEMOVE: MoveIntoWorkArea(w); SavePosition(w,settings.floating); return 0;
        case WM_CONTEXTMENU: TrayMenu(); return 0;
        case WM_NCRBUTTONUP: TrayMenu(); return 0;
        case WM_DPICHANGED: {
            auto r=reinterpret_cast<RECT*>(lp); auto dpi=HIWORD(wp);
            SetWindowPos(w,nullptr,r->left,r->top,FloatPixels(200,dpi),FloatPixels(100,dpi),SWP_NOZORDER | SWP_NOACTIVATE); RoundFloat(w); MoveIntoWorkArea(w); return 0;
        }
        case WM_CLOSE: Stop(); return 0;
        }
        return DefWindowProcW(w,msg,wp,lp);
    }
    LRESULT HandleDialog(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        switch (msg) {
        case WM_CREATE:
            if (dialogKind==2) Control(w,WC_LINK,L"<a href=\"https://github.com/duzm/mini-tomato\">github.com/duzm/mini-tomato</a>",LWS_TRANSPARENT | WS_TABSTOP,DialogLink);
            Control(w,L"BUTTON",dialogKind==1 ? (timer.isBreak ? L"开始专注" : L"开始休息") : L"确定",BS_OWNERDRAW | WS_TABSTOP,DialogOK);
            LayoutDialog(w); return 0;
        case WM_NOTIFY: {
            auto notification=reinterpret_cast<NMHDR*>(lp);
            if (notification->idFrom==DialogLink && notification->code==NM_CUSTOMDRAW) {
                auto draw=reinterpret_cast<NMCUSTOMDRAW*>(lp);
                if (draw->dwDrawStage==CDDS_PREPAINT) {
                    RECT rect{}; GetClientRect(notification->hwndFrom,&rect); FillRect(draw->hdc,&rect,mainBackground);
                    SetBkMode(draw->hdc,TRANSPARENT); SetBkColor(draw->hdc,MainBackground);
                }
                return CDRF_DODEFAULT;
            }
            if (notification->idFrom==DialogLink && (notification->code==NM_CLICK || notification->code==NM_RETURN)) {
                auto result=ShellExecuteW(w,L"open",ProjectUrl,nullptr,nullptr,SW_SHOWNORMAL);
                if (reinterpret_cast<INT_PTR>(result)<=32) MessageBoxW(w,L"无法打开默认浏览器，请稍后重试。",AppName,MB_OK | MB_ICONINFORMATION);
                return 0;
            }
            break;
        }
        case WM_CTLCOLORSTATIC:
            SetBkMode(reinterpret_cast<HDC>(wp),TRANSPARENT);
            SetBkColor(reinterpret_cast<HDC>(wp),MainBackground);
            return reinterpret_cast<LRESULT>(mainBackground);
        case WM_SHOWWINDOW: if (wp) SetFocus(GetDlgItem(w,DialogOK)); return 0;
        case WM_COMMAND:
            if (LOWORD(wp)==IDOK) dialogResult=DialogOK;
            else if (LOWORD(wp)==IDCANCEL) dialogResult=0;
            else dialogResult=LOWORD(wp);
            DestroyWindow(w); return 0;
        case WM_CLOSE: DestroyWindow(w); return 0;
        case WM_DESTROY: dialog=nullptr; return 0;
        case WM_DRAWITEM: DrawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
        case WM_PAINT: {
            PAINTSTRUCT ps{}; auto dc=BeginPaint(w,&ps); RECT r{}; GetClientRect(w,&r);
            if (dialogKind==2) {
                FillRect(dc,&r,mainBackground); UINT dpi=Dpi(w);
                auto line=[&](const wchar_t* text,int top,int bottom,int size,bool bold=false) {
                    RECT rect{Scale(24,dpi),Scale(top,dpi),r.right-Scale(24,dpi),Scale(bottom,dpi)};
                    auto font=Font(size,dpi,bold); Text(dc,text,rect,font,DT_LEFT | DT_VCENTER | DT_SINGLELINE); DeleteObject(font);
                };
                line(AppName,24,60,25,true);
                line(L"版本 2.0.0",66,88,14);
                RECT description{Scale(24,dpi),Scale(111,dpi),r.right-Scale(24,dpi),Scale(161,dpi)};
                auto font=Font(15,dpi); Text(dc,dialogText.c_str(),description,font,DT_LEFT | DT_WORDBREAK); DeleteObject(font);
                line(L"作者  duzm",181,204,14);
                EndPaint(w,&ps); return 0;
            }
            FillRect(dc,&r,mainBackground); UINT dpi=Dpi(w);
            RECT title{Scale(24,dpi),Scale(28,dpi),r.right-Scale(24,dpi),Scale(70,dpi)};
            auto font=Font(28,dpi,true); Text(dc,timer.isBreak ? L"休息结束" : L"专注结束",title,font); DeleteObject(font);
            RECT description{Scale(24,dpi),Scale(80,dpi),r.right-Scale(24,dpi),Scale(108,dpi)};
            font=Font(16,dpi); Text(dc,dialogText.c_str(),description,font,DT_CENTER | DT_VCENTER | DT_SINGLELINE,RGB(108,121,112)); DeleteObject(font);
            EndPaint(w,&ps); return 0;
        }
        case WM_DPICHANGED: {
            auto r=reinterpret_cast<RECT*>(lp); int side=Scale(MainSide,HIWORD(wp));
            SetWindowPos(w,nullptr,r->left,r->top,dialogKind==2 ? side : r->right-r->left,dialogKind==2 ? side : r->bottom-r->top,SWP_NOZORDER);
            UpdateWindowIcons(w); LayoutDialog(w); return 0;
        }
        }
        return DefWindowProcW(w,msg,wp,lp);
    }
    template<int Kind> static LRESULT CALLBACK Proc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        auto app=reinterpret_cast<Application*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if (msg==WM_NCCREATE) { app=static_cast<Application*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams); SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app)); }
        if (!app) return DefWindowProcW(w,msg,wp,lp);
        if constexpr (Kind==0) return app->Handle(w,msg,wp,lp);
        else if constexpr (Kind==1) return app->HandleFloat(w,msg,wp,lp);
        else return app->HandleDialog(w,msg,wp,lp);
    }
    bool Initialize(HINSTANCE inst) {
        instance=inst; UINT systemDpi=GetDpiForSystem();
        icon=IconForSize(GetSystemMetricsForDpi(SM_CXICON,systemDpi));
        INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES | ICC_LINK_CLASS}; InitCommonControlsEx(&controls);
        WNDCLASSEXW cls{sizeof(cls)}; cls.hInstance=instance; cls.hIcon=icon; cls.hIconSm=IconForSize(GetSystemMetricsForDpi(SM_CXSMICON,systemDpi)); cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        cls.lpszClassName=MainClass; cls.lpfnWndProc=Proc<0>; if (!RegisterClassExW(&cls)) return false;
        cls.lpszClassName=FloatClass; cls.lpfnWndProc=Proc<1>; if (!RegisterClassExW(&cls)) return false;
        cls.lpszClassName=DialogClass; cls.lpfnWndProc=Proc<2>; if (!RegisterClassExW(&cls)) return false;
        MONITORINFO mi{sizeof(mi)}; GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&mi);
        int x=settings.root.saved ? settings.root.x : (mi.rcWork.left+mi.rcWork.right-360)/2;
        int y=settings.root.saved ? settings.root.y : (mi.rcWork.top+mi.rcWork.bottom-MainSide)/2;
        DWORD style=WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        main=CreateWindowExW(0,MainClass,AppName,style,x,y,360,400,nullptr,nullptr,instance,this);
        if (!main) return false;
        UINT dpi=Dpi(main); int side=Scale(MainSide,dpi);
        SetWindowPos(main,nullptr,0,0,side,side,SWP_NOMOVE | SWP_NOZORDER); UpdateWindowIcons(main); Layout(); MoveIntoWorkArea(main);
        AddTray(); ready=true; ShowWindow(main,SW_SHOW); UpdateWindow(main); return true;
    }
};
}

#ifndef MINITOMATO_TEST
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // The mutex is deliberately independent of the working directory / exe name.
    HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\MiniTomato.Native.SingleInstance");
    if (!mutex) return 1;
    if (GetLastError()==ERROR_ALREADY_EXISTS) {
        auto existing=FindWindowW(tomato::MainClass,nullptr);
        if (existing) { ShowWindow(existing,SW_RESTORE); SetForegroundWindow(GetLastActivePopup(existing)); }
        CloseHandle(mutex); return 0;
    }
    int result=0;
    {
        tomato::Application app; app.path=tomato::SettingsPath(); app.settings=tomato::LoadSettings(app.path);
        if (!app.Initialize(instance)) { MessageBoxW(nullptr,L"无法初始化程序窗口。",tomato::AppName,MB_OK | MB_ICONERROR); result=1; }
        else {
            MSG msg{}; int status;
            while ((status=GetMessageW(&msg,nullptr,0,0))>0) {
                if (!IsDialogMessageW(app.main,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            }
            result=status<0 ? 1 : static_cast<int>(msg.wParam);
        }
    }
    CloseHandle(mutex); return result;
}
#endif

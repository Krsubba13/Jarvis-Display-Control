#define NOMINMAX
#define UNICODE
#define _UNICODE
#include "device_manager.hpp"
#include "island_pipe.hpp"
#include "startup.hpp"
#include <shellapi.h>
#include <dwmapi.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace panel {
using namespace webos;
using namespace Gdiplus;
constexpr int width = 392, height = 592;
constexpr UINT trayEvent = WM_APP + 1;
const UINT explorerStarted = RegisterWindowMessageW(L"TaskbarCreated");
HWND window{}, address{};
HFONT font{};
HBRUSH field{};
NOTIFYICONDATAW icon{};

display::IslandPipe islandPipe;
Snapshot view;
float scale = 1;
bool picturePanel = false;
bool dark = false, menuOpen = false, startup = false;
int drag = 0, preview = 0;
bool animate=true;
Color background, surface, ink, muted, accent, tint, line;

// Размеры заданы для 96 DPI. Все области ввода и отрисовка масштабируются
// одинаково, включая перемещение панели между мониторами.
int px(int n) { return int(n * scale + .5f); }
void theme() {
    DWORD light = 1, bytes = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &bytes);
    dark = !light;
    BOOL animation=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animation,0);
    background = Color(dark ? 0xff000000 : 0xffeaf4fa);
    surface = Color(dark ? 0xff0e1116 : 0xffffffff);
    ink = Color(dark ? 0xfff4f6fb : 0xff192236);
    muted = Color(dark ? 0xffaab5c9 : 0xff526079);
    accent = Color(dark ? 0xff4fe8ff : 0xff346799);
    tint = Color(dark ? 0xff102529 : 0xffdbeaf6);
    line = Color(dark ? 0xff282d35 : 0xffdbe1ec);
    animate=animation!=FALSE;
    if (field) DeleteObject(field);
    field = CreateSolidBrush(surface.ToCOLORREF());
    BOOL enabled = dark;
    DwmSetWindowAttribute(window, 20, &enabled, sizeof(enabled));
    InvalidateRect(window, nullptr, TRUE);
}

void box(Graphics& g, int x, int y, int w, int h, int r, Color color) {
    if (w <= 0) return;
    GraphicsPath path;
    int d = std::min({w,h,2*r});
    path.AddArc(x,y,d,d,180,90);
    path.AddArc(x+w-d,y,d,d,270,90);
    path.AddArc(x+w-d,y+h-d,d,d,0,90);
    path.AddArc(x,y+h-d,d,d,90,90);
    path.CloseFigure();
    SolidBrush fill(color);
    g.FillPath(&fill,&path);
}

void label(Graphics& g, Text text, int x, int y, int w, int h, Color color,
    int size = 14, bool bold = false, bool center = false, bool symbol = false) {
    Font face(symbol ? L"Segoe Fluent Icons" : bold ? L"Segoe UI Semibold" : L"Segoe UI",
        float(size), FontStyleRegular, UnitPixel);
    SolidBrush brush(color);
    StringFormat format;
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetAlignment(center ? StringAlignmentCenter : StringAlignmentNear);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    format.SetTrimming(StringTrimmingEllipsisCharacter);
    g.DrawString(text.c_str(), -1, &face, RectF(float(x),float(y),float(w),float(h)), &format, &brush);
}

void moveSlider(int x);
#include "display_ui.hpp"
#include "google_panel.hpp"

bool allowed(Action action) { return view.online && !view.denied.contains(action); }
bool sliderEnabled(int which) {
    return which == 1 ? allowed(Action::volume) && view.state.volume.has_value()
        : view.writable && allowed(Action::brightness) && view.state.brightness.has_value();
}
bool powerEnabled() {
    return view.online ? allowed(Action::off) && !view.state.power.empty() : view.canWake;
}

// Панель пульта занимает место звуковых регуляторов и не меняет габариты
// окна. Раскладка общая для отрисовки и обработки нажатий.
struct PictureButton { int x,y,w; const wchar_t* title; const wchar_t* key; };
constexpr PictureButton pictureButtons[] {
    {32,258,102,L"Меню",L"MENU"}, {142,258,108,L"↑",L"UP"}, {258,258,100,L"Назад",L"BACK"},
    {32,297,102,L"←",L"LEFT"}, {142,297,108,L"OK",L"ENTER"}, {258,297,100,L"→",L"RIGHT"},
    {32,336,102,L"Проверить",L"VERIFY"}, {142,336,108,L"↓",L"DOWN"}, {258,336,100,L"Закрыть",L"CLOSE"}
};
void drawPicture(Graphics& g) {
    auto number = [](std::optional<int> value) { return value ? std::to_wstring(*value) : Text(L"—"); };
    label(g,L"Яркость  " + number(view.state.brightness) + L"      Подсветка  " + number(view.state.backlight),
        30,206,332,26,ink,15,true,true);
    label(g,view.brightnessReason.empty() ? L"Выберите параметр на экране ТВ" :
        L"Запись · " + view.brightnessReason,30,232,332,22,muted,13,false,true);
    for (auto& b : pictureButtons) {
        bool navigation = b.w == 108 || b.y == 297;
        box(g,b.x,b.y,b.w,33,10,navigation ? tint : background);
        label(g,b.title,b.x,b.y,b.w,33,navigation ? accent : ink,14,true,true);
    }
    label(g,L"Стрелки управляют меню на экране ТВ",28,369,336,21,muted,12,false,true);
}

// Рисуем в памяти, чтобы периодический опрос не вызывал мерцания панели.
void paint() {
    PAINTSTRUCT paintInfo{};
    HDC dc = BeginPaint(window,&paintInfo);
    Bitmap image(px(width),px(height));
    {
        Graphics g(&image);
        g.ScaleTransform(scale,scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        LinearGradientBrush wash(Point(0,0),Point(210,height),blend(background,accent,dark?0:4),background);
        wash.SetWrapMode(WrapModeTileFlipXY);
        g.FillRectangle(&wash,0,0,width,height);
        auto link=currentLink();
        Text summary=linkText(link);
        if(googleMode())summary=devices.android.id==currentId()?devices.android.detail:L"Google TV · подключение";
        else if(monitorMode() && !monitorMessage.empty()) summary=monitorMessage;
        else if(!monitorMode() && !view.status.empty() && (view.online || view.failed)) summary=view.status;
        if(noPanel())summary=L"Выберите устройство";
        if(settingsPage) summary=L"Настройки устройств";
        if(sheet!=Sheet::none) summary=L"Выбор параметров";
        titleBar(g,link,summary,!noPanel() && !monitorMode() && !settingsPage && sheet==Sheet::none && (googleMode()?googleKeyEnabled(26):powerEnabled()));
        if(sheet!=Sheet::none) drawSheet(g);
        else {
            tabs(g);
            if(settingsPage) drawSettings(g);
            else {
                deviceCard(g);
                if(noPanel())button(g,18,212,356,42,L"Автопоиск ТВ");
                else if(googleMode()) drawGoogle(g);
                else if(monitorMode()) drawMonitor(g);
                else {
                    card(g,18,198,214,38,false,10);
                    label(g,L"IPv4",30,198,48,38,muted,13,true);
                    button(g,240,198,134,38,L"Подключить");
                    card(g,18,250,356,190);
                    if(picturePanel && ready()) {
                        auto saved=g.Save();
                        g.TranslateTransform(0,float(offset));
                        drawPicture(g);
                        g.Restore(saved);
                    } else if(ready()) {
                        if(view.state.volume) sliderRow(g,262,L"\xE767",L"Громкость",drag==1?preview:*view.state.volume,sliderEnabled(1),drag==1);
                        sliderRow(g,327,L"\xE706",L"Яркость",drag==2?preview:view.state.brightness.value_or(-1),sliderEnabled(2),drag==2,true);
                        if(view.state.muted) button(g,32,391,328,37,*view.state.muted?L"Включить звук":L"Отключить звук",allowed(Action::mute));
                    } else {
                        symbol(g,L"\xE7F5",168,269,56,52,muted,32);
                        label(g,linkText(link),28,330,336,32,ink,16,true,true);
                        label(g,L"Проверьте питание и подключение к сети",22,365,348,30,muted,13,false,true);
                    }
                    if(!view.state.inputs.empty()) {
                        Text active=view.state.activeInput;
                        std::replace(active.begin(),active.end(),L'_',L' ');
                        sourceBar(g,454,active.empty()?L"Выбрать HDMI":active,ready() && allowed(Action::input));
                    }
                }
            }
            footer(g,startup);
        }
    }
    Graphics output(dc);
    output.DrawImage(&image,0,0,px(width),px(height));
    EndPaint(window,&paintInfo);
}

void hide() { sheet=Sheet::none; cursorX=cursorY=pressX=pressY=-1; picturePanel = false; ShowWindow(window,SW_HIDE); worker.show(false); }
void show() {
    POINT point{};
    GetCursorPos(&point);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&monitor);
    auto work = monitor.rcWork;
    SetWindowPos(window,HWND_TOPMOST,work.right-30,work.bottom-30,1,1,SWP_NOACTIVATE);
    scale = std::min(GetDpiForWindow(window)/96.f, float(work.bottom-work.top-24)/height);
    SetWindowPos(window,HWND_TOPMOST,work.right-px(width)-12,work.bottom-px(height)-12,
        px(width),px(height),SWP_SHOWWINDOW);
    // Скруглённый силуэт окна масштабируется вместе с капсулой Jarvis Island.
    auto region=CreateRoundRectRgn(0,0,px(width)+1,px(height)+1,px(56),px(56));
    if(region && !SetWindowRgn(window,region,TRUE))DeleteObject(region);
    auto previous = font;
    font = CreateFontW(-px(15),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    SendMessageW(address,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    if (previous) DeleteObject(previous);
    SetForegroundWindow(window);
    SetFocus(window);
    syncField();
    beginTransition();
    if(monitorMode()) devices.ddc.post({monitor::Operation::poll,preferences.panel});
    worker.show(true);
}

void change(Action action, int value = 0, Text argument = {}) {
    worker.post({Task::change,view.device,action,value,argument});
}

void manual() {
    if(googleMode()){connectGoogle();return;}
    wchar_t text[32]{};
    GetWindowTextW(address,text,32);
    worker.post({Task::manual,{},Action{},0,text});
}

void moveSlider(int x) {
    preview = std::clamp(((x-40)*100+156)/312,0,100);
    InvalidateRect(window,nullptr,FALSE);
}
void click(int x, int y) {
    if (x < 18 || x > 372) return;
    if(sheet!=Sheet::none) {sheetClick(x,y);return;}
    if(y>=79 && y<=119) {
        settingsPage=x>=138;
        beginTransition();
        picturePanel=false;
        syncField();
        return;
    }
    if(y<offset+84) {
        if(noPanel())return;
        if(googleMode()){
            if(!settingsPage && y>=18 && y<=64 && x>=326 && googleKeyEnabled(26)){
                auto id=currentId();menuOpen=true;
                auto answer=MessageBoxW(window,L"Переключить питание Google TV?",launcher::name,MB_YESNO|MB_DEFBUTTON2);
                menuOpen=false;
                if(answer==IDYES && currentId()==id)devices.google.send(id,26);
            }
            return;
        }
        if(!settingsPage && !monitorMode() && y>=18 && y<=64 && x>=326 && powerEnabled()) {
            if(!view.online) worker.post({Task::wake,view.device});
            else {
                menuOpen=true;
                auto answer=MessageBoxW(window,L"Выключить выбранный телевизор?",launcher::name,MB_YESNO|MB_DEFBUTTON2);
                menuOpen=false;
                if(answer==IDYES) change(Action::off);
            }
        }
        return;
    }
    y-=offset;
    if(y>=462 && y<=496) {
        if(!launcher::change(!startup)) MessageBoxW(window,L"Не удалось изменить автозапуск.",launcher::name,MB_ICONERROR);
        startup=launcher::enabled();
        InvalidateRect(window,nullptr,FALSE);
        return;
    }
    if(y>=499 && y<=532) {DestroyWindow(window); return;}
    if(settingsPage) {settingsClick(y);return;}
    if(y>=84 && y<=142) {
        if(x>=326) rescan();
        else openSheet(Sheet::devices);
        return;
    }
    if(noPanel()){if(y>=164 && y<=206)startSearch();return;}
    if(googleMode()){googleClick(x,y+offset);return;}
    if(monitorMode()) {monitorClick(x,y);return;}
    if (picturePanel && y >= 202 && y <= 392) {
        for (auto& b : pictureButtons) {
            if (x < b.x || x >= b.x+b.w || y < b.y || y >= b.y+33) continue;
            Text key(b.key);
            if (key == L"CLOSE") { picturePanel = false; InvalidateRect(window,nullptr,FALSE); }
            else if (key == L"VERIFY") {
                menuOpen = true;
                int answer = MessageBoxW(window,L"Проверить запись текущего значения яркости на телевизоре?",
                    launcher::name,MB_YESNO|MB_DEFBUTTON2);
                menuOpen = false;
                if (answer == IDYES) worker.post({Task::verify,view.device});
            } else worker.post({Task::button,view.device,Action{},0,key});
            return;
        }
        return;
    }
    if (view.online && ((y >= 279 && y <= 307) || (abs(y-324) <= 14 && !sliderEnabled(2)))) {
        picturePanel = true;
        InvalidateRect(window,nullptr,FALSE);
        return;
    }
    if (y >= 150 && y <= 188 && x >= 240) manual();
    else if (abs(y-259) <= 14 || abs(y-324) <= 14) {
        int which = y < 290 ? 1 : 2;
        if (sliderEnabled(which)) { drag = which; SetCapture(window); moveSlider(x); }
    } else if (y >= 343 && y <= 380 && allowed(Action::mute) && view.state.muted)
        change(Action::mute,!*view.state.muted);
    else if (y >= 404 && y <= 452 && allowed(Action::input) && !view.state.inputs.empty()) openSheet(Sheet::input);

}

// После перезапуска Проводника Windows теряет зарегистрированные значки.
LRESULT CALLBACK procedure(HWND handle, UINT message, WPARAM w, LPARAM l) {
    if(message==display::IslandPipe::request){
        if(islandPipe.dispatch(devices,w)){show();startSearch();}
        else if(!IsWindowVisible(handle))islandPipe.refresh(devices);
        return 0;
    }
    if (message == explorerStarted) { Shell_NotifyIconW(NIM_ADD,&icon); return 0; }
    int x = int(short(LOWORD(l))/scale), y = int(short(HIWORD(l))/scale);
    switch (message) {
    case WM_INPUT:
        hotkeys.input(l,media);
        return DefWindowProcW(handle,message,w,l);
    case WM_HOTKEY: hotkeys.volume(w,media); return 0;
    case google_tv::updated: googleUpdate();return 0;
    case google_tv::forgetResult:case webos::forgetResult: removalFinished(w!=0);return 0;
    case monitor::updated: monitorUpdate(); return 0;
    case mediaResult: return 0;
    case WM_POWERBROADCAST:
        hotkeys.reset();
        if(w==PBT_APMRESUMEAUTOMATIC) SetTimer(handle,3,1000,nullptr);
        return TRUE;
    case WM_INPUT_DEVICE_CHANGE: hotkeys.reset(); return 0;
    case WM_DISPLAYCHANGE:
        devices.scanning=true;
        hotkeys.reset();
        InvalidateRect(handle,nullptr,FALSE);
        SetTimer(handle,3,750,nullptr);
        break;
    case WM_DPICHANGED:
        if(window && IsWindowVisible(handle)) PostMessageW(handle,WM_APP+20,0,0);
        return 0;
    case WM_APP+20: if(IsWindowVisible(handle)) show(); return 0;
    case WM_DEVICECHANGE:
        SetTimer(handle,3,1000,nullptr);
        break;
    case WM_TIMER:
        if(w==9) updateTransition();
        if(w==7) hotkeys.tick(media);
        if(w==3) {KillTimer(handle,3); devices.scanning=true; devices.ddc.post({monitor::Operation::scan});}
        if(w==4 && sheet==Sheet::search)finishSearch();
        if(w==4 && IsWindowVisible(handle) && !monitorDrag && !hotkeys.held() && !devices.scanning) {
            if(sheet!=Sheet::none || settingsPage) devices.ddc.post({monitor::Operation::poll});
            else if(monitorMode()) devices.ddc.post({monitor::Operation::poll,preferences.panel});
            if(sheet!=Sheet::none && sheet!=Sheet::search && !view.connecting && GetTickCount64()-view.discoveryTime>30000) worker.post({Task::scan});
        }
        if(w==5 && !hotkeys.held() && ((monitorMode() && (!selectedScreen() || selectedScreen()->values.empty())) ||
            (display::isMonitor(preferences.brightness) && !devices.screen(preferences.brightness)) ||
            (display::isMonitor(preferences.volume) && !devices.screen(preferences.volume))))
            devices.ddc.post({monitor::Operation::scan});
        return 0;
    case trayEvent:
        if (LOWORD(l)==WM_LBUTTONUP) show();
        else if (!menuOpen && (LOWORD(l)==WM_RBUTTONUP || LOWORD(l)==WM_CONTEXTMENU)) {
            POINT pt{}; GetCursorPos(&pt);
            auto popup=CreatePopupMenu();
            if(!popup)return 0;
            AppendMenuW(popup,MF_STRING,1,L"Открыть Display Control");
            AppendMenuW(popup,MF_STRING,2,L"Выход");
            menuOpen=true;
            SetForegroundWindow(handle);
            int command=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,handle,nullptr);
            DestroyMenu(popup);
            menuOpen=false;
            PostMessageW(handle,WM_NULL,0,0);
            if(command==1)show();
            if(command==2)PostMessageW(handle,WM_APP+73,0,0);
        }
        return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && !menuOpen && window) hide(); break;
    case WM_SETTINGCHANGE: case WM_THEMECHANGED: if (window) theme(); break;
    case WM_CTLCOLOREDIT:
        SetTextColor(reinterpret_cast<HDC>(w),ink.ToCOLORREF());
        SetBkColor(reinterpret_cast<HDC>(w),surface.ToCOLORREF());
        return reinterpret_cast<LRESULT>(field);
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: if (window) { paint(); return 0; } break;
    case updated: {
        auto next = worker.read();
        if (!next.online || next.device.uuid != view.device.uuid) {
            picturePanel = false;
            if (drag) { drag = 0; ReleaseCapture(); }
        }
        view = std::move(next);
        devices.television=view;
        if(view.online)devices.dismissed.erase(view.device.uuid);
        finishSearch();
        devices.rememberNames();
        InvalidateRect(window,nullptr,FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN:
        pressX=cursorX=x; pressY=cursorY=y;
        if(!noPanel() && sheet==Sheet::none && !settingsPage && ((monitorMode() && y>=236 && y<=408) ||
            (!googleMode() && !monitorMode() && !picturePanel && (abs(y-307)<=14 || abs(y-372)<=14) && (y<340 || sliderEnabled(2))))) {
            click(x,y);
            if(drag || monitorDrag) return 0;
        }
        SetCapture(handle);
        InvalidateRect(handle,nullptr,FALSE);
        return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,handle,0};
        TrackMouseEvent(&track);
        cursorX=x;cursorY=y;
        if (drag || monitorDrag) moveSlider(x);
        else InvalidateRect(handle,nullptr,FALSE);
        return 0;
    }
    case WM_MOUSELEAVE:
        cursorX=cursorY=-1;
        InvalidateRect(handle,nullptr,FALSE);
        return 0;
    case WM_MOUSEWHEEL:
        if(sheet!=Sheet::none) sheetScroll(GET_WHEEL_DELTA_WPARAM(w)>0?-1:1);
        return 0;
    case WM_KEYDOWN:
        if(sheet!=Sheet::none) {
            if(w==VK_DOWN || w==VK_UP) sheetScroll(w==VK_DOWN?1:-1,true);
            if(w==VK_RETURN) pick(focusRow);
            if(w==VK_DELETE && sheet==Sheet::devices)askRemoval(focusRow);
        }
        return 0;
    case WM_LBUTTONUP:
        if(!drag && !monitorDrag) {
            bool tapped=pressX>=0 && abs(pressX-x)<8 && abs(pressY-y)<8;
            pressX=pressY=-1;
            ReleaseCapture();
            InvalidateRect(handle,nullptr,FALSE);
            if(tapped) click(x,y);
            return 0;
        }
        if(monitorDrag) {
            Feature key=Feature(monitorDrag);
            monitorDrag=0;
            ReleaseCapture();
            if(ready() && dragId==preferences.panel) devices.submit(dragId,key,preview);
            InvalidateRect(window,nullptr,FALSE);
        }
        if (drag) {
            int which = drag;
            drag = 0;
            ReleaseCapture();
            if (sliderEnabled(which)) change(which == 1 ? Action::volume : Action::brightness,preview);
        }
        return 0;
    case WM_CAPTURECHANGED: pressX=pressY=-1; monitorDrag=0; drag = 0; return 0;
    // Установщик просит завершить экземпляр штатно. Закрытие панели
    // пользователем сохраняет прежнее поведение — скрытие в трей.
    case WM_APP+73:
        DestroyWindow(handle);
        return 0;
    case WM_CLOSE: hide(); return 0;
    case WM_DESTROY: hotkeys.release(); Shell_NotifyIconW(NIM_DELETE,&icon); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(handle,message,w,l);
}

// Для трея загружаем подходящий размер того же ресурса, что у EXE.
HICON makeIcon() {
    int side=GetSystemMetrics(SM_CXSMICON);
    auto iconHandle=LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1),
                                IMAGE_ICON,side,side,LR_DEFAULTCOLOR);
    if(iconHandle)return static_cast<HICON>(iconHandle);
    // Запасной вариант для локальной сборки без ресурсов.
    Bitmap bitmap(64,64);
    Graphics g(&bitmap);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    box(g,1,7,62,44,10,Color(0xff9caabd));
    box(g,4,10,56,38,8,Color(0xff141923));
    box(g,8,14,48,30,5,Color(0xff39485c));
    box(g,18,54,28,6,3,Color(0xff8999ad));
    HICON result{};
    bitmap.GetHICON(&result);
    return result;
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR options,int) {
    using namespace panel;
    HANDLE single = CreateMutexW(nullptr,FALSE,L"Local\\Jarvis.Display.Control");
    if (!single || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (auto existing = FindWindowW(L"JarvisDisplayPanel",nullptr)) PostMessageW(existing,trayEvent,0,WM_LBUTTONUP);
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GdiplusStartupInput input;
    ULONG_PTR token{};
    if (GdiplusStartup(&token,&input,nullptr) != Ok) return 1;
    WNDCLASSW type{};
    type.lpfnWndProc = procedure;
    type.hInstance = instance;
    type.hIcon = LoadIconW(instance,MAKEINTRESOURCEW(1));
    type.lpszClassName = L"JarvisDisplayPanel";
    type.hCursor = LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&type)) return 2;
    window = CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,type.lpszClassName,launcher::name,
        WS_POPUP|WS_CLIPCHILDREN,0,0,width,height,nullptr,nullptr,instance,nullptr);
    if (!window) return 3;
    DWORD corner = 2;
    DwmSetWindowAttribute(window,33,&corner,sizeof(corner));
    theme();
    launcher::migrate();
    startup = launcher::enabled();
    address = CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,
        0,0,1,1,window,nullptr,instance,nullptr);
    SendMessageW(address,EM_SETLIMITTEXT,15,0);
    SendMessageW(address,0x1501,TRUE,reinterpret_cast<LPARAM>(L"Ввести адрес"));
    icon.cbSize = sizeof(icon);
    icon.hWnd = window;
    icon.uID = 1;
    icon.uFlags = NIF_ICON|NIF_TIP|NIF_MESSAGE;
    icon.uCallbackMessage = trayEvent;
    icon.hIcon = makeIcon();
    wcscpy_s(icon.szTip,launcher::name);
    if (!Shell_NotifyIconW(NIM_ADD,&icon)) return 4;
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    config=std::make_unique<display::Configuration>(storageDirectory().parent_path()/L"DisplayControl"/L"settings.json");
    preferences=config->load();
    devices.dismissed=preferences.hidden;
    keyError=hotkeys.configure(window,preferences);
    devices.start(window,google_tv::validId(preferences.panel)?preferences.panel:preferences.volume);
    islandPipe.start(window);
    SetTimer(window,4,2200,nullptr);
    SetTimer(window,5,22000,nullptr);
    if (Text(options) != L"--background") show();
    MSG message{};
    while (GetMessageW(&message,nullptr,0,0) > 0) {
        if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) { if(sheet!=Sheet::none) openSheet(Sheet::none); else hide(); continue; }
        if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN && message.hwnd == address) { manual(); continue; }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    islandPipe.stop();
    devices.stop();

    DestroyIcon(icon.hIcon);
    if (font) DeleteObject(font);
    DeleteObject(field);
    GdiplusShutdown(token);
    CloseHandle(single);
    return 0;
}

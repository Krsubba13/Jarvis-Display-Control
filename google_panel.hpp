// Координаты пульта служат одновременно для отрисовки и hit-test.
// Код клавиши Android не является идентификатором HDMI из webOS.
struct RemoteKey {int code;const wchar_t* caption;bool glyph;};
constexpr RemoteKey googleKeys[]{
    {4,L"\xE72B",true},{19,L"\xE74A",true},{3,L"\xE80F",true},{24,L"Звук +",false},{166,L"CH +",false},
    {21,L"\xE76B",true},{23,L"OK",false},{22,L"\xE76C",true},{25,L"Звук −",false},{167,L"CH −",false},
    {82,L"Меню",false},{20,L"\xE74B",true},{85,L"\xE768",true},{164,L"\xE74F",true},{178,L"Вход",false},
    {243,L"HDMI 1",false},{244,L"HDMI 2",false},{245,L"HDMI 3",false},{246,L"HDMI 4",false},{176,L"\xE713",true}
};
bool googleKeyEnabled(int code){
    if(!ready())return false;
    auto mask=devices.android.remote.features;
    if(code==26)return (mask&32)!=0;
    if(code==24||code==25||code==164)return (mask&64)!=0;
    return (mask&2)!=0;
}
void googleUpdate(){
    auto previous=codeMode();
    devices.android=devices.google.read();
    auto& tv=devices.android;
    if(finishSearch())return;
    if(googleMode() && preferences.panel==tv.pairedFrom && google_tv::validId(tv.id)){
        preferences.panel=tv.id;
        saveOptions();
    }
    if(!googleMode()){InvalidateRect(window,nullptr,FALSE);return;}
    syncField();
    if(codeMode() && !previous && IsWindowVisible(address))SetFocus(address);
}
void connectGoogle(){
    wchar_t entry[32]{};
    GetWindowTextW(address,entry,32);
    if(codeMode()){
        Text digits(entry);
        SecureZeroMemory(entry,sizeof(entry));
        if(digits.size()!=6 || digits.find_first_not_of(L"0123456789abcdefABCDEF")!=Text::npos){
            MessageBoxW(window,L"Введите шесть знаков от 0 до 9 или от A до F.",launcher::name,MB_ICONINFORMATION);return;
        }
        devices.google.confirm(digits);
        SecureZeroMemory(digits.data(),digits.size()*sizeof(wchar_t));
        SetWindowTextW(address,L"");
        return;
    }
    auto& tv=devices.android;
    google_tv::Endpoint endpoint;
    if(tv.id==preferences.panel)endpoint=tv.device;
    if(*entry){
        endpoint={L"Google TV",entry};
        for(auto& d:tv.found)if(d.ip==entry)endpoint=d;
    }
    if(!webos::localAddress(endpoint.ip)){
        MessageBoxW(window,L"Введите локальный IPv4 телевизора.",launcher::name,MB_ICONINFORMATION);return;
    }
    hotkeys.reset();
    preferences.panel=google_tv::pendingId(endpoint);
    devices.google.select(preferences.panel,endpoint,true);
    SetWindowTextW(address,L"");
}
void drawGoogle(Graphics& g){
    auto& tv=devices.android;
    if(!ready()){
        bool pending=tv.id==currentId() && tv.phase==google_tv::Phase::connecting;
        if(!pending){
            card(g,18,198,214,38,false,17);
            label(g,codeMode()?L"Код":L"IPv4",30,198,48,38,muted,13,true);
            button(g,240,198,134,38,codeMode()?L"Подтвердить":L"Сопряжение");
        }
        card(g,18,253,356,208);
        symbol(g,L"\xE7F5",168,270,56,48,accent,31);
        label(g,codeMode()?L"Введите код с экрана ТВ":pending?L"Подключаемся…":L"Подключение Google TV",22,321,348,34,ink,17,true,true);
        label(g,codeMode()?L"6 символов · цифры и буквы A–F":L"Телевизор и ПК должны быть в одной сети",22,362,348,26,muted,13,false,true);
        label(g,codeMode()?L"Код не сохраняется":L"Выберите ТВ в списке или укажите его IPv4",22,391,348,26,muted,13,false,true);
        if(!pending && !codeMode()){
            button(g,28,420,160,32,L"Автопоиск ТВ");
            if(google_tv::validId(currentId()))button(g,195,420,170,32,L"Повторить вход");
        }
        return;
    }
    auto& remote=tv.remote;
    card(g,18,201,356,54);
    symbol(g,remote.mute==true?L"\xE74F":L"\xE767",28,201,42,54,accent,20);
    label(g,remote.volume()?std::to_wstring(remote.percent())+L" %":L"Звук",74,201,94,54,ink,20,true);
    label(g,remote.mute==true?L"Без звука":L"Пульт Google TV",163,201,189,54,muted,14,false,true);
    for(int i=0;i<int(std::size(googleKeys));i++){
        auto key=googleKeys[i];int x=18+72*(i%5),y=266+58*(i/5);
        bool enabled=googleKeyEnabled(key.code);
        bool primary=key.code==23;
        auto fill=primary?ink:surface;
        auto color=!enabled?muted:primary?background:(key.code==164 && remote.mute==true)?accent:ink;
        box(g,x,y,66,50,24,enabled?interactive(fill,x,y,66,50):line);
        if(key.glyph)symbol(g,key.caption,x,y,66,50,color,18);
        else label(g,key.caption,x,y,66,50,color,13,true,true);
    }
}
void googleClick(int x,int y){
    if(!ready()){
        if(y>=198 && y<=236 && x>=240 && IsWindowVisible(address))connectGoogle();
        if(!codeMode() && inside(28,420,160,32,x,y) && IsWindowVisible(address)){startSearch();return;}
        if(google_tv::validId(currentId()) && inside(195,420,170,32,x,y) && IsWindowVisible(address)){
            // Повторный вход по новому адресу проверяет прежний ключ ТВ.
            // Отдельное сопряжение в этом режиме не инициируется.
            wchar_t ip[32]{};
            GetWindowTextW(address,ip,32);
            if(!*ip)devices.google.select(currentId(),{});
            else if(webos::localAddress(ip)){
                auto endpoint=devices.android.device;
                endpoint.ip=ip;
                devices.google.select(currentId(),endpoint);
                SetWindowTextW(address,L"");
            }else MessageBoxW(window,L"Проверьте IPv4 телевизора.",launcher::name,MB_ICONINFORMATION);
        }
        return;
    }
    for(int i=0;i<int(std::size(googleKeys));i++){
        int code=googleKeys[i].code;
        if(inside(18+72*(i%5),266+58*(i/5),66,50,x,y) && googleKeyEnabled(code))
            devices.google.send(currentId(),code);
    }
}

// Частные элементы панели Display Control. Используют общую палитру,
// масштабирование и примитивы GDI+ из tray.cpp.
using monitor::Feature;
display::DeviceManager devices;
auto& worker=devices.tv;
display::Preferences preferences;
std::unique_ptr<display::Configuration> config;
display::Hotkeys hotkeys;
bool settingsPage=false;
Text keyError,monitorMessage;
int monitorDrag=0;
Text dragId;
#include "fluent.hpp"

Text removing,removingEndpoint;
bool noPanel(){return preferences.panel==L"none";}
bool googleMode(){return google_tv::isGoogle(preferences.panel);}
bool codeMode(){return googleMode() && devices.android.id==preferences.panel && devices.android.phase==google_tv::Phase::code;}
bool monitorMode(){return display::isMonitor(preferences.panel);}
const monitor::Device* selectedScreen(){return devices.screen(preferences.panel);}
void syncField(){
    bool code=codeMode();
    bool google=googleMode();
    static int purpose=-1;
    int next=code?2:google?1:0;
    if(next!=purpose){
        purpose=next;
        SetWindowTextW(address,L"");
        SendMessageW(address,EM_SETLIMITTEXT,code?6:15,0);
        SendMessageW(address,EM_SETPASSWORDCHAR,code?0x25cf:0,0);
        SendMessageW(address,0x1501,TRUE,reinterpret_cast<LPARAM>(code?L"Код с экрана":L"Ввести адрес"));
    }
    MoveWindow(address,px(77),px(158+offset),px(145),px(23),TRUE);
    bool show=!noPanel() && sheet==Sheet::none && !settingsPage && !monitorMode() &&
        (!google || code || (devices.android.phase!=google_tv::Phase::connecting &&
            (!devices.android.online() || devices.android.id!=preferences.panel)));
    ShowWindow(address,show?SW_SHOWNA:SW_HIDE);
    InvalidateRect(window,nullptr,FALSE);
}
void saveOptions(bool registerKeys=false) {
    if(registerKeys) keyError=hotkeys.configure(window,preferences);
    if(!config->save(preferences)) keyError=L"Не удалось сохранить настройки";
    syncField();
}

void media(display::Media key,display::Pulse pulse) {
    auto task=display::route(preferences,key);
    if(task.id.empty()) {pulse.complete(); return;}
    auto feature=key==display::Media::mute ? Feature::mute :
        key==display::Media::brighter || key==display::Media::dimmer?Feature::brightness:Feature::volume;
    if(!devices.submit(task.id,feature,task.delta,true,pulse)) pulse.complete();
}

void monitorUpdate() {
    auto response=devices.ddc.take();
    if(!response) return;
    devices.monitors=std::move(response->devices);
    devices.rememberNames();
    if(devices.defaults(preferences)) {
        if(preferences.panel.empty()) preferences.panel=preferences.brightness;
        saveOptions(true);
    }
    auto& cmd=response->command;
    if(cmd.operation==monitor::Operation::scan) {
        devices.scanning=false;
        devices.faults.clear();
        monitorMessage.clear();
        if(monitorDrag) {monitorDrag=0; ReleaseCapture();}
    }
    if(cmd.operation==monitor::Operation::write) {
        if(!response->actual) devices.faults.insert(cmd.id);
        else devices.faults.erase(cmd.id);

        if(cmd.id==preferences.panel) monitorMessage=response->actual?L"":L"DDC/CI · нет подтверждения";
    }
    if(cmd.operation==monitor::Operation::poll) {
        for(auto& d:devices.monitors) if(!d.values.empty() && (cmd.id.empty() || cmd.id==d.id)) {
            devices.faults.erase(d.id);
            if(d.id==preferences.panel) monitorMessage.clear();
        }
    }
    InvalidateRect(window,nullptr,FALSE);
}
Text targetName(const Text& id) {
    if(id==L"windows") return L"Windows";
    if(id==L"ultragear") return L"Ожидание LG UltraGear";
    for(auto& d:devices.list()) if(d.id==id) return d.title;
    if(google_tv::isGoogle(id))return L"Haier · Google TV";
    return L"Устройство недоступно";
}

Text currentId(){if(noPanel())return {};return (googleMode()||monitorMode())?preferences.panel:view.device.uuid;}
Link currentLink(){return devices.status(currentId());}
bool ready(){return currentLink()==Link::online;}
void change(Action action,int value,Text argument);
void rescan() {
    hotkeys.reset();
    // Только явное обновление возвращает скрытые устройства в список.
    devices.dismissed.clear();
    preferences.hidden.clear();
    saveOptions();
    devices.rescan();
    monitorMessage.clear();
    InvalidateRect(window,nullptr,FALSE);
}
unsigned searchTicket=0;
ULONGLONG searchStarted=0;
std::vector<Device> foundLG;
bool lgFailed=false;
void openSheet(Sheet page) {
    if(page!=Sheet::search)searchTicket=0;
    sheet=page;
    firstRow=0;
    focusRow=-1;
    SetFocus(window);
    syncField();
    beginTransition();
    if(page==Sheet::devices || page==Sheet::audio || page==Sheet::light) {
        devices.google.scan();
        devices.ddc.post({monitor::Operation::poll});
        if(!view.connecting && GetTickCount64()-view.discoveryTime>30000) worker.post({Task::scan});
    }
}
// Только явный запуск поиска может показать приглашение на телевизоре.
// Обычный фоновый поиск обновляет список, не запрашивая код у пользователя.
void startSearch(){
    if(!removing.empty() || (sheet==Sheet::search && searchTicket))return;
    if(devices.android.phase==google_tv::Phase::code){
        preferences.panel=devices.android.id;settingsPage=false;
        openSheet(Sheet::none);SetFocus(address);return;
    }
    openSheet(Sheet::search);
    foundLG.clear();
    lgFailed=false;
    searchStarted=GetTickCount64();
    searchTicket=devices.google.search();
    worker.search(searchTicket);
}
struct Choice {
    Text id,title,detail,icon;
    Link link=Link::offline;
    bool selected=false,device=false,enabled=true;
};
std::vector<Choice> choices() {
    std::vector<Choice> result;
    if(sheet==Sheet::manual){
        result.push_back({L"gtv:manual",L"Haier · Google TV",L"Подключить по IPv4",L"\xE710"});
        result.push_back({L"manual",L"LG · webOS",L"Подключить по IPv4",L"\xE710"});
        return result;
    }
    if(sheet==Sheet::search){
        if(searchTicket)return result;
        // UUID из HELLO отличает реальные ответы LG от сохранённых профилей.
        // Подключённый ТВ учитываем и при фильтрации мультикаста маршрутизатором.
        auto addLG=[&](const Device& d){
            if(d.uuid.empty() || std::any_of(result.begin(),result.end(),[&](auto& r){return r.id==d.uuid;}))return;
            Text title=d.name.empty()?L"LG webOS":d.name;
            if(!d.model.empty() && title.find(d.model)==Text::npos)title+=L" "+d.model;
            Text detail=view.online && view.device.uuid==d.uuid?L"LG webOS · подключено":L"LG webOS · "+d.ip;
            result.push_back({d.uuid,title,detail,L"\xE7F5",Link::online,d.uuid==currentId()});
        };
        for(auto& d:foundLG)addLG(d);
        if(view.online)addLG(view.device);
        auto& tv=devices.android;
        for(auto& d:tv.found){
            auto id=tv.candidateId(d);
            Text title=d.name,detail=L"Сопряжение по коду с экрана";
            if(auto saved=tv.saved.find(id);saved!=tv.saved.end()){
                title=saved->second.name;detail=L"Сохранённое устройство";
            }
            if(tv.online() && d.ip==tv.device.ip){
                title=targetName(id);detail=L"Уже подключено";
            }
            if(tv.found.size()>1)detail+=L" · "+d.ip;
            result.push_back({id,title,detail,L"\xE7F5",devices.status(id),id==currentId()});
        }
        if(tv.online() && std::none_of(result.begin(),result.end(),[&](auto& r){return r.id==tv.id;}))
            result.push_back({tv.id,targetName(tv.id),L"Уже подключено",L"\xE7F5",Link::online,tv.id==currentId()});
        return result;
    }
    if(sheet==Sheet::input) {
        if(auto d=selectedScreen()) {
            for(int n:d->inputs) result.push_back({std::to_wstring(n),monitor::inputName(n),L"DDC/CI",L"\xE7F4",currentLink(),d->get(Feature::input)==n,true,ready()});
        } else if(!monitorMode()) {
            for(auto& port:view.state.inputs) {
                auto name=port.id;
                std::replace(name.begin(),name.end(),L'_',L' ');
                if(!port.label.empty() && port.label!=name) name+=L" · "+port.label.substr(0,40);
                result.push_back({port.id,name,port.connected?*port.connected?L"Подключён":L"Свободен":L"HDMI",L"\xE7F4",currentLink(),port.id==view.state.activeInput,false,ready()});
            }
        }
        return result;
    }
    if(sheet==Sheet::step) {
        for(int n:{1,2,3,4,5,10,15,20,25}) result.push_back({std::to_wstring(n),std::to_wstring(n)+L" %",L"",L"\xE9D9",Link::online,n==preferences.step});
        return result;
    }
    bool assign=sheet==Sheet::light || sheet==Sheet::audio;
    auto target=assign?sheet==Sheet::light?preferences.brightness:preferences.volume:currentId();
    if(assign) result.push_back({L"windows",L"Windows",L"Штатное управление",L"\xE770",Link::online,target==L"windows"});
    if(!assign)result.push_back({L"scan",L"Автопоиск ТВ",L"LG webOS и Google TV",L"\xE721"});
    auto items=devices.list();
    for(auto& d:items) {
        bool physical=display::isMonitor(d.id);
        // Пассивный HDMI-вход не представляет отдельный сетевой пульт.
        if(physical && !assign && !d.available && d.title.find(L"HAIER")!=Text::npos)continue;
        bool enabled=d.available;
        if(google_tv::isGoogle(d.id)){
            enabled=!assign || (sheet==Sheet::audio && d.available && (devices.android.remote.features&64));
        }else if(assign) {
            if(auto screen=devices.screen(d.id)) enabled=enabled && screen->get(sheet==Sheet::light?Feature::brightness:Feature::volume).has_value();
            else if(!physical) {
                if(sheet==Sheet::light) enabled=enabled && view.device.uuid==d.id && view.writable;
                else enabled=enabled && (d.id==view.device.uuid?view.state.volume.has_value():std::filesystem::exists(storageDirectory()/(d.id+L".dpapi")));
            }
        }
        auto detail=d.connection;
        if(!assign && d.id.starts_with(L"gtv:new:")){
            result.push_back({d.id,d.title,L"Google TV · сопряжение · "+d.id.substr(8),L"\xE7F5",d.link,d.id==target,false,true});
            continue;
        }
        if(assign && !enabled && d.available) detail=L"Управление недоступно";
        result.push_back({d.id,d.title,detail,physical?L"\xE7F4":L"\xE7F5",d.link,d.id==target,true,enabled});
    }
    return result;
}

bool removable(const Choice& row){
    if(sheet!=Sheet::devices)return false;
    if(row.id.starts_with(L"gtv:new:"))return true;
    if(!row.device)return false;
    if(display::isMonitor(row.id))return true;
    return webos::validId(row.id) || devices.android.saved.contains(row.id);
}
// Результат шлюза приходит после закрытия сеанса и удаления локального
// ключа. При ошибке не подменяем состояние интерфейса мнимым успехом.
void removalFinished(bool ok){
    if(removing.empty())return;
    Text id;id.swap(removing);
    if(ok){
        devices.forgetCached(id);
        if(!removingEndpoint.empty())devices.dismissed.insert(removingEndpoint);
        if(!id.starts_with(L"gtv:new:"))preferences.hidden.insert(id);
        display::clearAssignments(preferences,id);
        saveOptions(true);
        if(noPanel())picturePanel=false;
        if(webos::validId(id))std::erase_if(foundLG,[&](auto& d){return d.uuid==id;});
        focusRow=-1;
    }else{
        menuOpen=true;
        MessageBoxW(window,L"Не удалось удалить профиль. Проверьте доступ к файлам и повторите попытку.",
                    launcher::name,MB_OK|MB_ICONERROR);
        menuOpen=false;
    }
    InvalidateRect(window,nullptr,FALSE);
}
void askRemoval(int index){
    auto rows=choices();
    if(menuOpen || !removing.empty() || index<0 || index>=int(rows.size()) || !removable(rows[index]))return;
    // Сохраняем ID до модального окна: при фоновом поиске строки меняют порядок.
    auto id=rows[index].id;
    bool monitor=display::isMonitor(id) || id.starts_with(L"gtv:new:");
    Text prompt=L"Удалить «"+rows[index].title+L"» из списка устройств?";
    if(!monitor)prompt+=L"\n\nЛокальный ключ сопряжения будет удалён. При следующем подключении потребуется подтверждение на ТВ.";
    if(preferences.volume==id || preferences.brightness==id)
        prompt+=L"\n\nНазначенные этому устройству клавиши снова будет обрабатывать Windows.";
    menuOpen=true;
    int answer=MessageBoxW(window,prompt.c_str(),L"Удаление устройства",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2);
    menuOpen=false;
    if(answer!=IDYES)return;
    hotkeys.reset();removing=id;removingEndpoint.clear();
    if(monitor)removalFinished(true);
    else if(google_tv::validId(id)){
        // Запоминаем временный идентификатор до обновления снимка шлюза.
        if(auto it=devices.android.saved.find(id);it!=devices.android.saved.end())
            removingEndpoint=google_tv::pendingId(it->second);
        devices.google.forget(id);
    }else worker.forget(id);
    InvalidateRect(window,nullptr,FALSE);
}
int rowHeight(){return sheet==Sheet::step?44:70;}
int pageSize(){return sheet==Sheet::step?9:sheet==Sheet::search?5:6;}
void drawSheet(Graphics& g) {
    auto list=choices();
    firstRow=std::clamp(firstRow,0,std::max(0,int(list.size())-pageSize()));
    box(g,18,80,40,40,11,interactive(surface,18,80,40,40));
    symbol(g,L"\xE72B",18,80,40,40,ink);
    Text title=sheet==Sheet::manual?L"Добавить по IP":sheet==Sheet::search?L"Автопоиск ТВ":sheet==Sheet::devices?L"Устройства":sheet==Sheet::audio?L"Клавиши громкости":
        sheet==Sheet::light?L"Клавиши яркости":sheet==Sheet::step?L"Шаг изменения":L"Выбор входа";
    label(g,title,71,79,248,42,ink,18,true);
    if(sheet!=Sheet::step && sheet!=Sheet::manual) {
        box(g,333,80,41,40,11,interactive(tint,333,80,41,40));
        symbol(g,L"\xE72C",333,80,41,40,accent);
    }
    for(int i=firstRow;i<int(list.size()) && i<firstRow+pageSize();++i) {
        auto& row=list[i];
        int y=133+(i-firstRow)*rowHeight(),h=rowHeight()-6;
        card(g,18,y,356,h,row.enabled,12);
        if(row.selected || focusRow==i) {
            box(g,18,y,356,h,12,row.selected?accent:muted);
            box(g,19,y+1,354,h-2,11,interactive(tint,18,y,356,h));
        }
        bool canRemove=removable(row);
        auto fg=row.enabled?ink:muted;
        symbol(g,row.icon,24,y,44,h,row.enabled?accent:muted,19);
        if(row.detail.empty()) label(g,row.title,74,y,245,h,fg,15,true);
        else {
            label(g,row.title,74,y+5,canRemove?207:250,25,fg,15,true);
            if(row.device) {
                dot(g,77,y+40,row.link);
                label(g,linkText(row.link),92,y+30,106,26,muted,12);
                label(g,row.detail,198,y+30,canRemove?124:168,26,muted,12);
            } else label(g,row.detail,74,y+30,260,26,muted,13);
        }
        if(row.id==L"scan")button(g,293,y+13,68,38,L"По IP");
        if(canRemove){
            box(g,326,y+12,39,40,12,interactive(tint,326,y+12,39,40));
            auto color=hover(326,y+12,39,40)?Color(dark?0xffff8787:0xffbd2833):ink;
            symbol(g,removing==row.id?L"\xE895":L"\xE74D",326,y+12,39,40,color,16);
        }
        if(row.selected) symbol(g,L"\xE73E",canRemove?286:330,y+3,34,28,accent,16);
    }
    if(int(list.size())>pageSize()) label(g,L"Прокрутите для просмотра  ·  "+std::to_wstring(firstRow+1)+L"–"+std::to_wstring(firstRow+pageSize())+L" из "+std::to_wstring(list.size()),20,553,352,32,muted,12,false,true);
    if(sheet==Sheet::search){
        if(list.empty()){
            symbol(g,L"\xE721",162,202,68,64,accent,34);
            label(g,searchTicket?L"Ищем телевизоры…":L"Телевизоры не найдены",18,269,356,38,ink,18,true,true);
            label(g,L"Включите ТВ и подключите его к сети ПК",18,314,356,32,muted,14,false,true);
            if(!searchTicket){
                button(g,50,365,292,40,L"Повторить поиск");

            }
        }
        if(lgFailed)label(g,L"Не удалось завершить поиск LG",18,481,356,28,muted,13,false,true);
        button(g,50,510,292,40,L"Ввести адрес вручную");
        return;
    }
    if(list.empty()) label(g,L"Список пока пуст",22,216,348,42,muted,15,false,true);
}
void pick(int index) {
    if(!removing.empty())return;
    auto list=choices();
    if(index<0 || index>=int(list.size()) || !list[index].enabled) return;
    auto id=list[index].id;
    if(id==L"scan"){startSearch();return;}
    devices.dismissed.erase(id);
    preferences.hidden.erase(id);
    auto type=sheet;
    openSheet(Sheet::none);
    if(type==Sheet::step) {preferences.step=std::stoi(id); saveOptions(true);return;}
    if(type==Sheet::input) {
        if(!ready() || list[index].selected) return;
        if(!monitorMode()) {change(Action::input,0,id); return;}
        auto target=preferences.panel;
        menuOpen=true;
        int answer=MessageBoxW(window,L"При переключении входа связь с монитором может пропасть. Продолжить?",
            launcher::name,MB_YESNO|MB_DEFBUTTON2);
        menuOpen=false;
        if(answer==IDYES && target==preferences.panel) devices.submit(target,Feature::input,std::stoi(id));
        return;
    }
    if(type==Sheet::audio || type==Sheet::light) {
        (type==Sheet::light?preferences.brightness:preferences.volume)=id;
        saveOptions(true);
        return;
    }
    if(google_tv::isGoogle(id)){
        hotkeys.reset();
        preferences.panel=id;
        if(google_tv::validId(id)){
            if(devices.android.id!=id || !devices.android.online())devices.google.select(id,{});
        }
        else if(id!=L"gtv:manual"){
            for(auto& entry:devices.android.found)if(google_tv::pendingId(entry)==id)
                devices.google.select(id,entry,true);
        }
    }else if(display::isMonitor(id)) {
        preferences.panel=id;
        devices.ddc.post({monitor::Operation::poll,id});
    } else {
        preferences.panel.clear();
        auto targets=type==Sheet::search?foundLG:devices.televisions();
        for(auto& tv:targets)if(tv.uuid==id && (!view.online || id!=view.device.uuid)){
            worker.post({Task::select,tv});break;
        }
    }
    picturePanel=false;
    settingsPage=false;
    monitorMessage.clear();
    if(id.starts_with(L"gtv:new:"))syncField(); // IP не сохраняем как идентификатор.
    else saveOptions();
    beginTransition();
    if(id==L"manual" || id==L"gtv:manual") SetFocus(address);
}
// Оба шлюза работают независимо. Завершение старого запроса или закрытие
// панели не должно вызвать сопряжение. При неполном ответе нужен явный выбор.
bool finishSearch(){
    if(sheet!=Sheet::search || !searchTicket)return false;
    bool lgDone=worker.readSearch(searchTicket,foundLG,lgFailed);
    if(devices.android.completedScan!=searchTicket)return false;
    if(!lgDone && GetTickCount64()-searchStarted<10000)return false;
    if(!lgDone)lgFailed=true;
    searchTicket=0;
    InvalidateRect(window,nullptr,FALSE);
    if(!lgFailed && IsWindowVisible(window) && choices().size()==1){pick(0);return true;}
    return false;
}
void sheetClick(int x,int y) {
    if(y>=80 && y<=120) {
        if(x<60) openSheet(Sheet::none);
        else if(x>=333 && sheet==Sheet::search)startSearch();
        else if(x>=333 && sheet!=Sheet::step && sheet!=Sheet::manual) rescan();
    } else if((sheet==Sheet::devices && firstRow==0 && inside(293,146,68,38,x,y)) ||
              (sheet==Sheet::search && inside(50,510,292,40,x,y))){
        openSheet(Sheet::manual);
    } else if(sheet==Sheet::search && !searchTicket && choices().empty()){
        if(inside(50,365,292,40,x,y))startSearch();
    } else if(y>=133 && (y-133)/rowHeight()<pageSize() && (y-133)%rowHeight()<rowHeight()-6)
    {
        int index=firstRow+(y-133)/rowHeight();
        auto rows=choices();
        if(index<int(rows.size()) && removable(rows[index]) && x>=323)askRemoval(index);
        else pick(index);
    }
}
void sheetScroll(int direction,bool keyboard=false) {
    int count=int(choices().size());
    if(!count) return;
    if(keyboard) {
        focusRow=focusRow<0?firstRow:std::clamp(focusRow+direction,0,count-1);
        firstRow=std::clamp(firstRow,focusRow-pageSize()+1,focusRow);
    } else {
        firstRow=std::clamp(firstRow+direction,0,std::max(0,count-pageSize()));
        focusRow=-1;
    }
    InvalidateRect(window,nullptr,FALSE);
}
void preferenceRow(Graphics& g,int y,Text iconName,Text title,Text value) {
    card(g,18,y,356,60,true);
    symbol(g,iconName,24,y,41,60,accent);
    label(g,title,70,y+5,252,22,muted,13);
    label(g,value,70,y+25,250,29,ink,15,true);
    symbol(g,L"\xE76C",330,y,34,60,muted,13);
}
void drawSettings(Graphics& g) {
    preferenceRow(g,132,L"\xE7F4",L"Подключения · "+std::to_wstring(devices.list().size()),currentId().empty()?L"Выбрать устройство":targetName(currentId()));
    label(g,L"Мультимедийные клавиши",24,198,280,38,ink,15,true);
    toggle(g,206,preferences.enabled);
    preferenceRow(g,246,L"\xE706",L"Клавиши яркости",targetName(preferences.brightness));
    preferenceRow(g,314,L"\xE767",L"Громкость и отключение звука",targetName(preferences.volume));
    preferenceRow(g,382,L"\xE9D9",L"Шаг изменения",std::to_wstring(preferences.step)+L" %");
    if(keyError.empty())button(g,18,450,356,40,L"Автопоиск ТВ");
    else label(g,keyError,20,450,352,39,ink,13,false,true);
}
void settingsClick(int y) {
    if(y>=402 && y<=442 && keyError.empty())startSearch();
    else if(y>=84 && y<=144) openSheet(Sheet::devices);
    else if(y>=150 && y<=190) { preferences.enabled=!preferences.enabled; saveOptions(true); }
    else if(y>=198 && y<=258) openSheet(Sheet::light);
    else if(y>=266 && y<=326) openSheet(Sheet::audio);
    else if(y>=334 && y<=394) openSheet(Sheet::step);
}
void deviceCard(Graphics& g) {
    auto id=currentId();
    Text title=id.empty()?L"Выбрать устройство":targetName(id);
    Text subtitle=monitorMode()?L"Монитор · DDC/CI":L"webOS · "+view.device.ip;
    if(noPanel())subtitle=L"Мониторы и телевизоры";
    if(googleMode())subtitle=L"Google TV · "+(devices.android.id==id?devices.android.device.ip:L"Android TV Remote");
    if(auto d=selectedScreen()) {
        title=d->model;
        if(auto input=d->get(Feature::input)) subtitle=L"DDC/CI   ·   "+monitor::inputName(*input);
    }
    card(g,18,132,300,58,true);
    symbol(g,monitorMode()?L"\xE7F4":L"\xE7F5",25,132,41,58,accent,20);
    label(g,title,70,136,208,26,ink,15,true);
    label(g,subtitle,70,160,214,22,muted,13);
    symbol(g,L"\xE70D",279,132,32,58,muted,13);
    refreshButton(g,132);
}
void muteBar(Graphics& g,int y,bool mutedNow) {
    box(g,18,y,356,37,11,interactive(tint,18,y,356,37));
    symbol(g,mutedNow?L"\xE767":L"\xE74F",85,y,34,37,accent,16);
    label(g,mutedNow?L"Включить звук":L"Отключить звук",119,y,180,37,accent,14,true,true);
}
void sourceBar(Graphics& g,int y,Text name,bool enabled) {
    card(g,18,y,356,42,enabled,12);
    symbol(g,L"\xE8B5",28,y,30,42,muted,16);
    label(g,L"Вход",66,y,85,42,ink,14,true);
    label(g,name,153,y,169,42,enabled?ink:muted,14,true,true);
    if(enabled) symbol(g,L"\xE70D",330,y,30,42,muted,13);
}
struct Row { Feature key; const wchar_t* name; const wchar_t* symbol; };
constexpr Row rows[]={{Feature::brightness,L"Яркость",L"\xE706"},{Feature::contrast,L"Контрастность",L"\xE793"},{Feature::volume,L"Громкость",L"\xE767"}};
void drawMonitor(Graphics& g) {
    auto d=selectedScreen();
    if(!d || d->values.empty()) {
        card(g,18,202,356,164);
        symbol(g,L"\xE7F4",168,221,56,48,muted,31);
        label(g,currentLink()==Link::pending?L"Проверяем монитор…":L"Нет ответа от монитора",24,270,344,30,ink,16,true,true);
        label(g,L"Проверьте кабель и DDC/CI в меню дисплея",22,305,348,28,muted,13,false,true);
        return;
    }
    int top=212,count=0;
    for(auto& row:rows) if(d->get(row.key)) ++count;
    if(count) card(g,18,201,356,14+count*65);
    for(auto& row:rows) if(auto actual=d->get(row.key)) {
        bool held=monitorDrag==int(row.key);
        if(top>212) box(g,35,top-5,322,1,1,blend(surface,line,52));
        sliderRow(g,top,row.symbol,row.name,held?preview:*actual,ready(),held);
        top+=65;
    }
    if(auto mute=d->get(Feature::mute)) muteBar(g,419,*mute==1);
    if(auto source=d->get(Feature::input)) sourceBar(g,463,monitor::inputName(*source),ready()&&!d->inputs.empty());
}
void monitorClick(int x,int y) {
    auto d=selectedScreen();
    if(!d || !ready()) return;
    int top=164;
    for(auto& row:rows) if(d->get(row.key)) {
        if(abs(y-top-45)<=14) {
            dragId=d->id;
            monitorDrag=int(row.key);
            SetCapture(window);
            moveSlider(x);
            return;
        }
        top+=65;
    }
    if(y>=371 && y<=407 && d->get(Feature::mute))
        devices.submit(d->id,Feature::mute,*d->get(Feature::mute)==1?2:1);
    if(y>=415 && y<=457 && d->get(Feature::input) && !d->inputs.empty()) openSheet(Sheet::input);
}


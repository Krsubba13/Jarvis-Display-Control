#define NOMINMAX
#include "island_pipe.hpp"
#include <iostream>
using namespace google_tv;
int main()try{
    winrt::init_apartment();
    // Отдельное дерево файлов, без чтения пользовательского профиля.
    // Два UUID и две разные привязки проверяют границы удаления.
    namespace fs=std::filesystem;
    auto root=fs::temp_directory_path()/(L"JarvisForget-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    require(fs::create_directory(root));
    Text oldId=L"11111111-2222-3333-4444-000000000001";
    Text keepId=L"11111111-2222-3333-4444-000000000002";
    Text ip=L"10.0.0."+std::to_wstring(17);
    auto legacy=root/(ip+L".dpapi");
    auto selection=root/L"selected.txt";
    std::ofstream(selection)<<winrt::to_string(oldId)<<" "<<winrt::to_string(ip)<<" 0";
    webos::KeyStore(root/(oldId+L".dpapi")).save("fixture");
    webos::KeyStore(legacy).save("fixture");
    webos::KeyStore(root/(keepId+L".dpapi")).save("unrelated");
    for(auto ext:{L".mac",L".readonly",L".wss"})std::ofstream(root/(oldId+ext))<<1;
    auto gId=identifier(digest("fixture"));
    auto gPath=root/(gId.substr(4)+L".dpapi");
    webos::KeyStore(gPath).save("fixture");
    try{webos::eraseProfile(root,L"../invalid");return 11;}catch(const std::runtime_error&){}
    try{google_tv::eraseProfile(root,L"gtv:../invalid");return 12;}catch(const std::runtime_error&){}
    webos::eraseProfile(root,oldId);
    require(!fs::exists(selection) && !fs::exists(legacy) && fs::exists(gPath));
    for(auto ext:{L".mac",L".readonly",L".dpapi"})require(!fs::exists(root/(oldId+ext)));
    require(fs::exists(root/(oldId+L".wss")) && fs::exists(root/L"migration.done"));
    google_tv::eraseProfile(root,gId);
    require(!fs::exists(gPath) && webos::KeyStore(root/(keepId+L".dpapi")).load()=="unrelated");
    std::ofstream(selection)<<winrt::to_string(keepId)<<" "<<winrt::to_string(ip)<<" 0";
    webos::KeyStore(legacy).save("different");
    webos::eraseProfile(root,oldId);
    require(webos::selected(root).uuid==keepId);
    webos::eraseProfile(root,keepId);
    require(fs::exists(legacy));
    for(auto file:{legacy,root/(oldId+L".wss"),root/L"migration.done",root})fs::remove(file);
    display::Preferences prefs;
    prefs.volume=gId;prefs.brightness=L"ddc:test";prefs.panel=gId;
    display::clearAssignments(prefs,gId);
    require(prefs.panel==L"none" && prefs.volume==L"windows" && prefs.brightness==L"ddc:test");
    // После перезапуска скрытая строка не возвращается от фонового опроса.
    require(fs::create_directory(root));
    display::Configuration config(root/L"options.json");
    prefs.hidden.insert(L"ddc:test");
    require(config.save(prefs) && config.load().hidden==prefs.hidden);
    fs::remove(root/L"options.json");
    fs::remove(root);
    display::DeviceManager cache;
    cache.dismissed=prefs.hidden;
    cache.known[L"ddc:test"]=L"Monitor";
    require(cache.list().empty());
    cache.dismissed.clear();
    require(cache.list().size()==1);
    cache.forgetCached(L"ddc:test");
    cache.known[oldId]=L"LG";
    require(cache.list().size()==1);
    cache.forgetCached(oldId);
    require(cache.list().empty());
    std::cout<<"Forget LG / Google TV, scoped DPAPI cleanup, WSS, cache and assignments OK\n";
    // PTR сжат ссылкой на имя службы. Проверяем также цикл указателей
    // и укороченную запись, не отправляя запросов в сеть.
    Bytes packet(12,0);packet[2]='\x80';packet[7]=1;
    for(Bytes label:{"_androidtvremote2","_tcp","local"})packet+=char(label.size())+label;
    packet.append("\0\0\x0c\0\x01\0\0\0\x78\0\x08",11);
    packet.append("\x05Haier\xc0\x0c",8);
    require(advertisedName(packet)==L"Haier");
    for(auto invalid:{packet.substr(0,packet.size()-1),packet.substr(0,12)+Bytes("\xc0\x0c",2)}){
        try{advertisedName(invalid);return 2;}catch(const std::runtime_error&){}
    }
    require(hex(button(23))=="520408171003");
    require(hex(pairing(31,{}))=="080210c801fa0100");
    State state;
    auto response=state.accept({block(1,integer(1,1023))});
    require(Message{*Message{response}.get(1)}.value(1)==99 && !state.active);
    require(state.accept({block(2,{})})==block(2,integer(1,99)));
    require(state.accept({block(8,integer(1,400))})==block(9,integer(1,400)));
    state.accept({block(40,integer(1,1))+block(50,integer(6,40)+integer(7,12)+integer(8,1))});
    require(state.volume() && state.percent()==30 && state.mute==true && state.power==true);
    try{state.accept({block(50,integer(6,10)+integer(7,11))});return 3;}catch(const std::runtime_error&){}
    try{Message{Bytes(14,'\x80')}.get(1);return 4;}catch(const std::runtime_error&){}
    Identity first,second;
    first.open();second.open(first.serialize());
    require(first.cert.publicParts()==second.cert.publicParts());
    auto hash=digest("ab12");auto input=hex(hash.substr(0,1))+"3132";
    require(proof("a","b",Text(input.begin(),input.end()))==hash);
    try{proof("a","b",L"XYZ");return 5;}catch(const std::runtime_error&){}
    display::DeviceManager devices;
    auto id=identifier(hash);
    Snapshot discovery;
    Endpoint fresh{L"Haier",L"fixture-a"},other{L"Haier",L"fixture-b"};
    require(discovery.candidateId(fresh)==pendingId(fresh));
    discovery.saved[id]=fresh;
    require(discovery.candidateId(fresh)==id && discovery.candidateId(other)==pendingId(other));
    devices.android.id=id;
    devices.android.saved[id]={L"Haier",{}};
    devices.android.remote=state;
    require(!devices.submit(id,monitor::Feature::volume,25));
    devices.android.phase=Phase::online;
    require(!devices.submit(id,monitor::Feature::brightness,10));
    display::IslandPipe pipe;
    require(pipe.process(devices,L"JDC/1\tLIST").find(L"Haier\t1\t-\t30\t1")!=Text::npos);
    std::cout<<"Google TV: discovery, TLS identity, pairing, protobuf, status, routing and JDC/1 OK\n";
    return 0;
}catch(...){return 1;}

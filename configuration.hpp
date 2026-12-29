#pragma once
#include <windows.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <set>
#pragma comment(lib,"windowsapp.lib")

namespace display {
using Text=std::wstring;
// Пустой идентификатор выбора панели означает последнее устройство webOS.
// Начальное назначение применяется один раз, когда найден конкретный UltraGear.
struct Preferences {
    bool enabled=true;
    Text brightness=L"ultragear", volume=L"windows", panel;
    int step=5;
    std::set<Text> hidden;
};
// Открепляем только назначения удаляемого устройства. Значение none
// оставляет панель без цели, даже если в фоне ещё подключён другой LG.
inline void clearAssignments(Preferences& settings,const Text& id){
    if(settings.volume==id)settings.volume=L"windows";
    if(settings.brightness==id)settings.brightness=L"windows";
    if(settings.panel==id)settings.panel=L"none";
}
class Configuration {
    std::filesystem::path path;
public:
    explicit Configuration(std::filesystem::path file):path(std::move(file)) {}
    Preferences load() const {
        Preferences result;
        try {
            if(!std::filesystem::exists(path)) return result;
            if(std::filesystem::file_size(path)>16384) throw std::runtime_error("size");
            std::ifstream file(path,std::ios::binary);
            std::string bytes(std::istreambuf_iterator<char>(file),{});
            auto json=winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(bytes));
            result.enabled=json.GetNamedBoolean(L"enabled");
            result.brightness=json.GetNamedString(L"brightness");
            result.volume=json.GetNamedString(L"volume");
            result.panel=json.GetNamedString(L"panel");
            if(json.HasKey(L"hidden")) for(auto item:json.GetNamedArray(L"hidden"))
                result.hidden.emplace(item.GetString().c_str());
            double step=json.GetNamedNumber(L"step");
            if(step<1 || step>25) throw std::runtime_error("step");
            result.step=int(step);
        } catch(...) {
            // При повреждённой конфигурации не назначаем управление другому дисплею.
            result.enabled=false;
            result.brightness=result.volume=L"windows";
        }
        return result;
    }
    bool save(const Preferences& options) const try {
        using namespace winrt::Windows::Data::Json;
        JsonObject json;
        json.SetNamedValue(L"enabled",JsonValue::CreateBooleanValue(options.enabled));
        json.SetNamedValue(L"brightness",JsonValue::CreateStringValue(options.brightness));
        json.SetNamedValue(L"volume",JsonValue::CreateStringValue(options.volume));
        json.SetNamedValue(L"panel",JsonValue::CreateStringValue(options.panel));
        JsonArray hidden;
        for(auto& id:options.hidden)hidden.Append(JsonValue::CreateStringValue(id));
        json.SetNamedValue(L"hidden",hidden);
        json.SetNamedValue(L"step",JsonValue::CreateNumberValue(options.step));
        std::filesystem::create_directories(path.parent_path());
        auto tmp=path;
        tmp+=L".tmp";
        std::ofstream file(tmp,std::ios::binary | std::ios::trunc);
        file<<winrt::to_string(json.Stringify());
        file.close();
        return file && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    } catch(...) {return false;}
};
}

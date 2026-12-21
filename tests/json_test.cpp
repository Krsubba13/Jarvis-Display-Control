#include <winrt/Windows.Data.Json.h>
#include <iostream>
#pragma comment(lib, "windowsapp.lib")
using namespace winrt::Windows::Data::Json;
int main() {
    winrt::init_apartment();
    JsonObject response;
    // Проверяем корректный ответ и отклонение поврежденного JSON.
    if (!JsonObject::TryParse(LR"({"id":"req-42","type":"response","payload":{"volume":19}})", response)) return 1;
    if (response.GetNamedString(L"id") != L"req-42") return 2;
    if (response.GetNamedObject(L"payload").GetNamedNumber(L"volume") != 19) return 3;
    JsonObject invalid;
    if (JsonObject::TryParse(L"{broken", invalid)) return 4;
    std::cout << "JSON parsing: 4/4 OK\n";
}

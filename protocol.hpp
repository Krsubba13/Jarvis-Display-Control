#pragma once
#include <string>
#include <string_view>
#include <cstdint>
namespace webos {
// Формирование запроса с уникальным числовым идентификатором.
inline std::string volumeRequest(std::uint64_t id) {
    return "{\"id\":\"req-" + std::to_string(id) +
        "\",\"type\":\"request\",\"uri\":\"ssap://audio/getVolume\"}";
}
// Запрос состояния звука без изменения настроек.
inline std::string audioStatusRequest(std::uint64_t id) {
    return "{\"id\":\"req-" + std::to_string(id) +
        "\",\"type\":\"request\",\"uri\":\"ssap://audio/getStatus\"}";
}
}

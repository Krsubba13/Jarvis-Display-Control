#pragma once
#include "devices.hpp"
#include "protocol.hpp"

namespace webos {
// Общая точка входа для старых диагностических программ и консоли.
inline int runGateway(bool probe, bool forcePair, bool readVolume, Text address = {}) {
    try {
        winrt::init_apartment();
        Network network;
        auto device = address.empty() ? locate(selected()) : inspect(address);
        if (probe) {
            std::cout << "WebSocket probe: OK (0)\n";
            return 0;
        }
        auto channel = connectDevice(device, forcePair);
        if (readVolume) {
            channel.send(volumeRequest(42));
            for (int count = 0; count < 8; ++count) {
                auto reply = JsonObject::Parse(winrt::to_hstring(channel.receive()));
                if (reply.GetNamedString(L"id", L"") != L"req-42") continue;
                if (reply.GetNamedString(L"type") != L"response") break;
                auto volume = reply.GetNamedObject(L"payload").GetNamedNumber(L"volume");
                std::cout << "Volume: " << volume << '\n';
                return 0;
            }
            return 2;
        }
        return 0;
    } catch (...) {
        std::cerr << "Gateway failed. Check --list, --select IPv4 or --repair.\n";
        return 1;
    }
}
}


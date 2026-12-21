#include "protocol.hpp"
#include <iostream>
int main() {
    const auto request = webos::volumeRequest(42);
    if (request != R"({"id":"req-42","type":"request","uri":"ssap://audio/getVolume"})") return 1;
    if (webos::audioStatusRequest(43) != R"({"id":"req-43","type":"request","uri":"ssap://audio/getStatus"})") return 2;
    std::cout << "Protocol serialization: 2/2 OK\n";
    return 0;
}

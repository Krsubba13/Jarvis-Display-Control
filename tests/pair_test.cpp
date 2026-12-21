#include "gateway.hpp"

// Проверяем штатный сценарий с сохранением и повторным использованием ключа.
int main() { return webos::runGateway(false, false, false); }

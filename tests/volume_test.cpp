#include "gateway.hpp"

// Читаем громкость в том же соединении, на котором прошла регистрация.
int main() { return webos::runGateway(false, false, true); }

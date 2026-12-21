#include "authorization.hpp"
#include <deque>
#include <winrt/Windows.Foundation.Collections.h>

namespace {
// Имитируем только границу транспорта. Сериализация, разбор ответов,
// шифрование и замена файла выполняются настоящими модулями шлюза.
struct TestChannel {
    static inline std::deque<std::string> replies;
    static inline std::deque<std::string> expected;
    explicit TestChannel(const wchar_t*) {}
    void send(const std::string& message) {
        auto payload = webos::JsonObject::Parse(winrt::to_hstring(message)).GetNamedObject(L"payload");
        if (expected.empty() || payload.HasKey(L"client-key") != !expected.front().empty() ||
            winrt::to_string(payload.GetNamedString(L"client-key", L"")) != expected.front())
            throw std::logic_error("request");
        expected.pop_front();
    }
    std::string receive() {
        if (replies.empty()) throw std::logic_error("unexpected receive");
        auto reply = replies.front();
        replies.pop_front();
        return reply;
    }
};

void check(bool condition) {
    if (!condition) throw std::logic_error("test");
}

void runTests(const std::filesystem::path& path) {
    webos::KeyStore store(path);
    auto run = [&](bool force = false) {
        webos::authorize<TestChannel>(L"mock", store, force);
        check(TestChannel::expected.empty() && TestChannel::replies.empty());
    };
    const std::string prompt = R"({"type":"response","id":"register-1","payload":{"pairingType":"PROMPT"}})";
    const std::string first = R"({"type":"registered","id":"register-1","payload":{"client-key":"synthetic-first"}})";
    const std::string second = R"({"type":"registered","id":"register-1","payload":{"client-key":"synthetic-second"}})";
    const std::string revoked = R"({"type":"error","id":"register-1","error":"401 unauthorized"})";
    TestChannel::expected = {""};
    TestChannel::replies = {prompt, first};
    run();
    check(store.load() == "synthetic-first");
    {
        std::ifstream input(path, std::ios::binary);
        std::string encrypted(std::istreambuf_iterator<char>(input), {});
        check(!encrypted.empty() && encrypted.find("synthetic-first") == std::string::npos);
    }
    TestChannel::expected = {"synthetic-first", ""};
    TestChannel::replies = {revoked, prompt, second};
    run();
    check(store.load() == "synthetic-second");

    // Повторный отказ завершает попытку, сохраняя прежний файл.
    TestChannel::expected = {"synthetic-second", ""};
    TestChannel::replies = {revoked, revoked};
    bool rejected = false;
    try { run(); } catch (const std::runtime_error&) { rejected = true; }
    check(rejected && TestChannel::expected.empty() && TestChannel::replies.empty());
    check(store.load() == "synthetic-second");
    TestChannel::expected = {"synthetic-second"};
    TestChannel::replies = {prompt, first};
    run();
    check(store.load() == "synthetic-first");

    // Повреждение файла не должно приводить к автоматическому сбросу.
    std::ofstream(path, std::ios::binary) << "broken";
    bool failed = false;
    try { store.load(); } catch (const std::runtime_error&) { failed = true; }
    check(failed);
    TestChannel::expected = {""};
    TestChannel::replies = {second};
    run(true);
    check(store.load() == "synthetic-second");
}
}

int main() {
    winrt::init_apartment();
    auto directory = std::filesystem::temp_directory_path() /
        (L"JarvisAuthTest-" + std::to_wstring(GetCurrentProcessId()));
    if (!std::filesystem::create_directory(directory)) return 1;
    auto path = directory / "test.dpapi";
    int result = 0;
    try { runTests(path); } catch (...) { result = 1; }
    std::filesystem::remove(path);
    std::filesystem::remove(directory);
    std::cout << (result ? "Authorization tests failed\n" : "Authorization tests passed\n");
    return result;
}

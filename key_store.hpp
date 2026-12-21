#pragma once
#include <windows.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <filesystem>
#include <fstream>
#include <vector>
#include <memory>
#include <string>
#include <stdexcept>
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace webos {
// Буфер результата принадлежит DPAPI. При чтении он содержит незашифрованный ключ
// сопряжения, поэтому очищаем память и при досрочном выходе по исключению.
struct ProtectedBuffer {
    DATA_BLOB data{};
    ~ProtectedBuffer() {
        if (data.pbData) {
            SecureZeroMemory(data.pbData, data.cbData);
            LocalFree(data.pbData);
        }
    }
};

inline std::filesystem::path storageDirectory() {
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder)))
        throw std::runtime_error("profile");
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owner(folder, CoTaskMemFree);
    return std::filesystem::path(folder) / L"Jarvis" / L"LGWebOSGateway";
}

class KeyStore {
    std::filesystem::path file;
public:
    explicit KeyStore(std::filesystem::path path) : file(std::move(path)) {}

    // Отсутствие файла означает первое подключение. Ошибку доступа или
    // расшифровки нельзя молча принимать за согласие на новое сопряжение.
    std::string load() const {
        if (!std::filesystem::exists(file)) return {};
        auto size = std::filesystem::file_size(file);
        if (!size || size > 65536) throw std::runtime_error("size");
        std::vector<BYTE> bytes(static_cast<size_t>(size));
        std::ifstream input(file, std::ios::binary);
        if (!input.read(reinterpret_cast<char*>(bytes.data()), bytes.size()))
            throw std::runtime_error("read");
        DATA_BLOB source{static_cast<DWORD>(size), bytes.data()};
        ProtectedBuffer result;
        if (!CryptUnprotectData(&source, nullptr, nullptr, nullptr, nullptr,
            CRYPTPROTECT_UI_FORBIDDEN, &result.data) || !result.data.cbData ||
            result.data.cbData > 4096) throw std::runtime_error("decrypt");
        return {reinterpret_cast<char*>(result.data.pbData), result.data.cbData};
    }

    // Не используем область компьютера. Расшифровка выполняется в контексте
    // текущего пользователя Windows. На диск попадает только результат DPAPI.
    void save(const std::string& key) const {
        if (key.empty() || key.size() > 4096) throw std::runtime_error("key");
        DATA_BLOB source{static_cast<DWORD>(key.size()),
            reinterpret_cast<BYTE*>(const_cast<char*>(key.data()))};
        ProtectedBuffer result;
        if (!CryptProtectData(&source, nullptr, nullptr, nullptr, nullptr,
            CRYPTPROTECT_UI_FORBIDDEN, &result.data)) throw std::runtime_error("encrypt");

        // Замена в том же каталоге сохраняет предыдущий файл при сбое записи.
        std::filesystem::create_directories(file.parent_path());
        auto temp = file;
        temp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr,
            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("create");
        DWORD written = 0;
        bool complete = WriteFile(handle, result.data.pbData, result.data.cbData,
            &written, nullptr) && written == result.data.cbData && FlushFileBuffers(handle);
        CloseHandle(handle);
        if (!complete || !MoveFileExW(temp.c_str(), file.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(temp.c_str());
            throw std::runtime_error("replace");
        }
    }
};
}

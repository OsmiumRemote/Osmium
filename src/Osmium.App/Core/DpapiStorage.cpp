module;
#include <windows.h>
#include <wincrypt.h>
module Osmium.Core.DpapiStorage;
import winrt.base;
import std;

namespace Osmium::Core
{
    namespace
    {
        struct BlobOwner
        {
            DATA_BLOB blob{};
            ~BlobOwner() { if (blob.pbData) { SecureZeroMemory(blob.pbData, blob.cbData); LocalFree(blob.pbData); } }
        };

        DATA_BLOB AsBlob(std::span<std::byte const> value) noexcept
        {
            return { static_cast<DWORD>(value.size()), reinterpret_cast<BYTE*>(const_cast<std::byte*>(value.data())) };
        }
    }

    std::optional<std::vector<std::byte>> DpapiStorage::Protect(
        std::span<std::byte const> plain, std::span<std::byte const> entropy,
        std::wstring_view description, bool localMachineScope)
    {
        if (plain.empty()) return std::vector<std::byte>{};
        auto input = AsBlob(plain);
        auto salt = AsBlob(entropy);
        BlobOwner output;
        std::wstring label(description);
        const DWORD flags = CRYPTPROTECT_UI_FORBIDDEN | (localMachineScope ? CRYPTPROTECT_LOCAL_MACHINE : 0);
        if (!CryptProtectData(&input, label.empty() ? nullptr : label.data(), &salt, nullptr, nullptr, flags, &output.blob)) return std::nullopt;
        return std::vector<std::byte>(reinterpret_cast<std::byte*>(output.blob.pbData),
            reinterpret_cast<std::byte*>(output.blob.pbData + output.blob.cbData));
    }

    std::optional<std::vector<std::byte>> DpapiStorage::Unprotect(
        std::span<std::byte const> cipher, std::span<std::byte const> entropy)
    {
        if (cipher.empty()) return std::vector<std::byte>{};
        auto input = AsBlob(cipher);
        auto salt = AsBlob(entropy);
        BlobOwner output;
        if (!CryptUnprotectData(&input, nullptr, &salt, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output.blob)) return std::nullopt;
        return std::vector<std::byte>(reinterpret_cast<std::byte*>(output.blob.pbData),
            reinterpret_cast<std::byte*>(output.blob.pbData + output.blob.cbData));
    }

    void DpapiStorage::WriteBytesAtomic(std::filesystem::path const& target, std::span<std::byte const> bytes)
    {
        std::filesystem::create_directories(target.parent_path());
        auto temporary = target;
        temporary += L".tmp";
        HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
        if (file == INVALID_HANDLE_VALUE) winrt::throw_last_error();
        DWORD written{};
        const BOOL ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
            written == bytes.size() && FlushFileBuffers(file);
        const auto error = ok ? ERROR_SUCCESS : GetLastError();
        CloseHandle(file);
        if (!ok || !MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            const auto failure = ok ? GetLastError() : error;
            DeleteFileW(temporary.c_str());
            winrt::throw_hresult(HRESULT_FROM_WIN32(failure));
        }
    }

    void DpapiStorage::SecureDeleteFile(std::filesystem::path const& path) noexcept
    {
        try
        {
            if (!std::filesystem::is_regular_file(path)) return;
            const auto size = std::filesystem::file_size(path);
            if (size > 0 && size <= 1024 * 1024)
            {
                std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
                std::array<char, 4096> zeros{};
                auto remaining = size;
                while (remaining)
                {
                    const auto count = static_cast<std::streamsize>(std::min<std::uintmax_t>(remaining, zeros.size()));
                    file.write(zeros.data(), count);
                    remaining -= static_cast<std::uintmax_t>(count);
                }
                file.flush();
            }
            std::filesystem::remove(path);
        }
        catch (...) { std::error_code ignored; std::filesystem::remove(path, ignored); }
    }
}

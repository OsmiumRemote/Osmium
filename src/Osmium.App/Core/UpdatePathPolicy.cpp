module;
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
module Osmium.Update.PathPolicy;

import std;
import winrt.base;

namespace Osmium::Update
{
    namespace
    {
        std::array<std::uint8_t, 32> Sha256(std::span<std::uint8_t const> bytes)
        {
            BCRYPT_ALG_HANDLE algorithm{};
            BCRYPT_HASH_HANDLE hash{};
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
                throw std::runtime_error("Could not open SHA-256 provider");
            if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) < 0)
            {
                BCryptCloseAlgorithmProvider(algorithm, 0);
                throw std::runtime_error("Could not create SHA-256 hash");
            }
            auto cleanup = [&] { BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(algorithm, 0); };
            if (!bytes.empty() && BCryptHashData(hash, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), 0) < 0)
            {
                cleanup();
                throw std::runtime_error("Could not hash update location");
            }
            std::array<std::uint8_t, 32> digest{};
            if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
            {
                cleanup();
                throw std::runtime_error("Could not finish update location hash");
            }
            cleanup();
            return digest;
        }

        bool DeviceName(std::wstring_view part) noexcept
        {
            std::wstring lower(part);
            std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            const auto dot = lower.find(L'.');
            const auto stem = std::wstring_view(lower).substr(0, dot);
            if (stem == L"con" || stem == L"prn" || stem == L"aux" || stem == L"nul") return true;
            return stem.size() == 4 && (stem.starts_with(L"com") || stem.starts_with(L"lpt")) && stem[3] >= L'0' && stem[3] <= L'9';
        }
    }

    bool IsManagedPath(std::wstring_view path) noexcept
    {
        if (path.empty() || path.size() > 240) return false;
        const auto firstSlash = path.find(L'/');
        std::wstring root(path.substr(0, firstSlash));
        std::transform(root.begin(), root.end(), root.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        if (root == L"osmiumdata" || root == L"portable.dat" || root == L"updater" || root == L".osmium-update" || root.starts_with(L"unins")) return false;
        while (!path.empty())
        {
            const auto slash = path.find(L'/');
            const auto part = path.substr(0, slash);
            if (part.empty() || part.size() > 128 || part.back() == L'.' || part.back() == L' ' || DeviceName(part)) return false;
            for (std::size_t i = 0; i < part.size(); ++i)
            {
                const wchar_t ch = static_cast<wchar_t>(std::towlower(part[i]));
                const bool valid = i == 0 ? ((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9') || ch == L'_') :
                    ((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9') || ch == L' ' || ch == L'.' ||
                     ch == L'_' || ch == L'(' || ch == L')' || ch == L'+' || ch == L'@' || ch == L'-');
                if (!valid) return false;
            }
            if (slash == std::wstring_view::npos) break;
            path.remove_prefix(slash + 1);
        }
        return true;
    }

    void RequirePlainPath(std::filesystem::path const& path)
    {
        for (auto current = std::filesystem::absolute(path); !current.empty(); current = current.parent_path())
        {
            const auto attributes = GetFileAttributesW(current.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
                throw std::filesystem::filesystem_error("Reparse points are not allowed", current,
                    std::make_error_code(std::errc::permission_denied));
            const auto parent = current.parent_path();
            if (parent == current) break;
        }
    }

    std::filesystem::path FilePath(std::filesystem::path const& root, std::wstring_view relative)
    {
        if (!IsManagedPath(relative)) throw std::invalid_argument("Invalid update path");
        std::wstring native(relative);
        std::replace(native.begin(), native.end(), L'/', L'\\');
        auto path = std::filesystem::absolute(root / native);
        RequirePlainPath(path);
        return path;
    }

    std::filesystem::path StateDirectory(std::filesystem::path const& installDirectory)
    {
        PWSTR localAppData{};
        const HRESULT folderResult = SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localAppData);
        if (FAILED(folderResult)) throw std::system_error(HRESULT_CODE(folderResult), std::system_category());
        std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(localAppData, CoTaskMemFree);
        std::wstring root = std::filesystem::absolute(installDirectory).lexically_normal().native();
        std::transform(root.begin(), root.end(), root.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towupper(ch)); });
        std::string utf8 = winrt::to_string(root);
        const auto digest = Sha256(std::span<std::uint8_t const>(
            reinterpret_cast<std::uint8_t const*>(utf8.data()), utf8.size()));
        static constexpr wchar_t digits[] = L"0123456789abcdef";
        std::wstring hash;
        hash.reserve(digest.size() * 2);
        for (auto byte : digest) { hash.push_back(digits[byte >> 4]); hash.push_back(digits[byte & 0x0f]); }
        return std::filesystem::path(folder.get()) / L"Osmium" / L"WindowsUpdates" / hash;
    }
}

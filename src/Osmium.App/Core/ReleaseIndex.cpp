module;

#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <objbase.h>

#undef GetObject

module Osmium.Update.ReleaseIndex;

import std;
import winrt.base;
import winrt.Windows.Data.Json;
import Osmium.Update.Models;
import Osmium.Update.PathPolicy;

namespace Osmium::Update
{
    std::optional<std::wstring> LoadEmbeddedUpdatePublicKey() noexcept
    {
        const auto resource = FindResourceW(nullptr, L"OsmiumUpdatePublicKey", RT_RCDATA);
        if (!resource) return std::nullopt;
        const DWORD size = SizeofResource(nullptr, resource);
        const HGLOBAL loaded = LoadResource(nullptr, resource);
        const auto* bytes = static_cast<char const*>(LockResource(loaded));
        if (!size || !loaded || !bytes) return std::nullopt;
        const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, static_cast<int>(size), nullptr, 0);
        if (!length) return std::nullopt;
        std::wstring key(static_cast<std::size_t>(length), L'\0');
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, static_cast<int>(size), key.data(), length))
            return std::nullopt;
        while (!key.empty() && (key.back() == L'\0' || iswspace(key.back()))) key.pop_back();
        if (!key.empty() && key.front() == 0xFEFF) key.erase(key.begin());
        return key.empty() ? std::nullopt : std::optional<std::wstring>(std::move(key));
    }

    std::wstring Digest(std::span<std::byte const> data)
    {
        BCRYPT_ALG_HANDLE algorithm{};
        BCRYPT_HASH_HANDLE hash{};
        DWORD objectSize{};
        DWORD resultSize{};
        if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
            throw std::runtime_error("BCryptOpenAlgorithmProvider(SHA-256) failed");
        std::vector<std::byte> object;
        try
        {
            if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0) < 0)
                throw std::runtime_error("BCryptGetProperty(SHA-256) failed");
            object.resize(objectSize);
            if (BCryptCreateHash(algorithm, &hash, reinterpret_cast<PUCHAR>(object.data()), objectSize, nullptr, 0, 0) < 0)
                throw std::runtime_error("BCryptCreateHash failed");
            std::size_t offset{};
            while (offset < data.size())
            {
                const auto count = static_cast<ULONG>(std::min<std::size_t>(data.size() - offset, ULONG_MAX));
                if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<std::byte*>(data.data() + offset)), count, 0) < 0)
                    throw std::runtime_error("BCryptHashData failed");
                offset += count;
            }
            std::array<std::byte, 32> digest{};
            if (BCryptFinishHash(hash, reinterpret_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()), 0) < 0)
                throw std::runtime_error("BCryptFinishHash failed");
            constexpr wchar_t Hex[] = L"0123456789abcdef";
            std::wstring output(digest.size() * 2, L'0');
            for (std::size_t index = 0; index < digest.size(); ++index)
            {
                const auto value = std::to_integer<unsigned char>(digest[index]);
                output[index * 2] = Hex[value >> 4];
                output[index * 2 + 1] = Hex[value & 0x0f];
            }
            BCryptDestroyHash(hash);
            BCryptCloseAlgorithmProvider(algorithm, 0);
            return output;
        }
        catch (...)
        {
            if (hash) BCryptDestroyHash(hash);
            BCryptCloseAlgorithmProvider(algorithm, 0);
            throw;
        }
    }

    bool IsHash(std::wstring_view value) noexcept
    {
        return value.size() == 64 && std::ranges::all_of(value, [](wchar_t character)
        {
            return (character >= L'0' && character <= L'9') || (character >= L'a' && character <= L'f');
        });
    }

    bool IsValidHttpsUrls(std::span<std::wstring const> urls) noexcept
    {
        if (urls.empty() || urls.size() > 6) return false;
        for (auto const& url : urls)
        {
            if (url.empty() || url.size() > 1000) return false;
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUserNameLength =
                parts.dwPasswordLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
            if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts) ||
                parts.nScheme != INTERNET_SCHEME_HTTPS || parts.dwHostNameLength == 0 ||
                parts.dwUserNameLength || parts.dwPasswordLength || parts.dwExtraInfoLength)
                return false;
        }
        return true;
    }

    bool IsValidDownload(UpdateDownload const& download, std::int64_t limit) noexcept
    {
        return download.Size > 0 && download.Size <= limit && IsHash(download.Sha256) &&
            IsValidHttpsUrls(download.Urls);
    }

    WindowsRelease VerifyEnvelope(UpdateEnvelope const& envelope, std::wstring_view architecture, bool checkExpiry)
    {
        const auto key = LoadEmbeddedUpdatePublicKey();
        if (!key) throw std::invalid_argument("No Windows update verification key is embedded in this build");
        return VerifyEnvelope(envelope, *key, architecture, checkExpiry);
    }

    std::vector<std::byte> DecodeBase64Url(std::wstring_view encoded)
    {
        if (encoded.empty() || encoded.size() % 4 == 1 ||
            !std::ranges::all_of(encoded, [](wchar_t ch)
            {
                return (ch >= L'0' && ch <= L'9') || (ch >= L'A' && ch <= L'Z') ||
                    (ch >= L'a' && ch <= L'z') || ch == L'-' || ch == L'_';
            })) throw std::invalid_argument("Invalid Base64URL data");
        std::string source;
        source.reserve(encoded.size() + 3);
        for (wchar_t ch : encoded) source.push_back(static_cast<char>(ch == L'-' ? '+' : ch == L'_' ? '/' : ch));
        while (source.size() % 4) source.push_back('=');
        DWORD length{};
        if (!CryptStringToBinaryA(source.c_str(), static_cast<DWORD>(source.size()), CRYPT_STRING_BASE64,
            nullptr, &length, nullptr, nullptr)) throw std::invalid_argument("Invalid Base64URL data");
        std::vector<std::byte> result(length);
        if (length && !CryptStringToBinaryA(source.c_str(), static_cast<DWORD>(source.size()), CRYPT_STRING_BASE64,
            reinterpret_cast<BYTE*>(result.data()), &length, nullptr, nullptr))
            throw std::invalid_argument("Invalid Base64URL data");
        result.resize(length);
        return result;
    }

    WindowsRelease VerifyEnvelope(UpdateEnvelope const& envelope, std::wstring_view publicKeyPem,
        std::wstring_view architecture, bool checkExpiry)
    {
        if (!IsHash(envelope.KeyId) || envelope.Payload.empty() || envelope.Payload.size() > 32 * 1024 || publicKeyPem.empty())
            throw std::invalid_argument("Invalid signed update envelope");
        std::string pem;
        pem.reserve(publicKeyPem.size());
        for (wchar_t ch : publicKeyPem)
            if (ch >= 0x20 && ch <= 0x7e) pem.push_back(static_cast<char>(ch));
        std::string base64;
        for (std::size_t start = 0; start < pem.size();)
        {
            const auto end = pem.find('\n', start);
            const std::string_view line(pem.data() + start, (end == std::string::npos ? pem.size() : end) - start);
            if (!line.starts_with("-----")) base64.append(line);
            if (end == std::string::npos) break;
            start = end + 1;
        }
        DWORD keyLength{};
        if (!CryptStringToBinaryA(base64.c_str(), static_cast<DWORD>(base64.size()), CRYPT_STRING_BASE64,
            nullptr, &keyLength, nullptr, nullptr)) throw std::invalid_argument("Invalid update public key PEM");
        std::vector<std::byte> keyDer(keyLength);
        if (!CryptStringToBinaryA(base64.c_str(), static_cast<DWORD>(base64.size()), CRYPT_STRING_BASE64,
            reinterpret_cast<BYTE*>(keyDer.data()), &keyLength, nullptr, nullptr)) throw std::invalid_argument("Invalid update public key PEM");
        keyDer.resize(keyLength);
        if (Digest(keyDer) != envelope.KeyId) throw std::invalid_argument("Update key identifier mismatch");

        static constexpr std::array<std::uint8_t, 4> PointMarker{0x03, 0x42, 0x00, 0x04};
        auto marker = std::search(keyDer.begin(), keyDer.end(), PointMarker.begin(), PointMarker.end(),
            [](std::byte left, std::uint8_t right) { return std::to_integer<std::uint8_t>(left) == right; });
        if (marker == keyDer.end() || std::distance(marker, keyDer.end()) < 68) throw std::invalid_argument("Unsupported ECDSA public key");
        const auto payload = DecodeBase64Url(envelope.Payload);
        const auto signature = DecodeBase64Url(envelope.Signature);
        if (signature.size() != 64) throw std::invalid_argument("Invalid ECDSA signature size");

        BCRYPT_ALG_HANDLE algorithm{};
        BCRYPT_KEY_HANDLE key{};
        if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) < 0)
            throw std::runtime_error("Could not open ECDSA P-256 provider");
        std::array<std::byte, sizeof(BCRYPT_ECCKEY_BLOB) + 64> publicBlob{};
        auto* header = reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(publicBlob.data());
        header->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
        header->cbKey = 32;
        const auto point = marker + PointMarker.size();
        std::copy_n(point, 64, publicBlob.begin() + sizeof(BCRYPT_ECCKEY_BLOB));
        if (BCryptImportKeyPair(algorithm, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key,
            reinterpret_cast<PUCHAR>(publicBlob.data()), static_cast<ULONG>(publicBlob.size()), 0) < 0)
        {
            BCryptCloseAlgorithmProvider(algorithm, 0);
            throw std::invalid_argument("Could not import ECDSA public key");
        }
        std::array<std::byte, 32> digest{};
        BCRYPT_ALG_HANDLE sha{};
        if (BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        {
            BCryptDestroyKey(key);
            BCryptCloseAlgorithmProvider(algorithm, 0);
            throw std::runtime_error("Could not open SHA-256 provider");
        }
        BCRYPT_HASH_HANDLE hash{};
        if (BCryptCreateHash(sha, &hash, nullptr, 0, nullptr, 0, 0) < 0 ||
            BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<std::byte*>(payload.data())), static_cast<ULONG>(payload.size()), 0) < 0 ||
            BCryptFinishHash(hash, reinterpret_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()), 0) < 0)
        {
            if (hash) BCryptDestroyHash(hash);
            BCryptCloseAlgorithmProvider(sha, 0);
            BCryptDestroyKey(key);
            BCryptCloseAlgorithmProvider(algorithm, 0);
            throw std::runtime_error("Could not hash update payload");
        }
        BCryptDestroyHash(hash);
        BCryptCloseAlgorithmProvider(sha, 0);
        const auto verifyStatus = BCryptVerifySignature(key, nullptr, reinterpret_cast<PUCHAR>(digest.data()),
            static_cast<ULONG>(digest.size()), reinterpret_cast<PUCHAR>(const_cast<std::byte*>(signature.data())),
            static_cast<ULONG>(signature.size()), 0);
        BCryptDestroyKey(key);
        BCryptCloseAlgorithmProvider(algorithm, 0);
        if (verifyStatus < 0) throw std::invalid_argument("Update signature verification failed");

        const int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<char const*>(payload.data()),
            static_cast<int>(payload.size()), nullptr, 0);
        if (chars <= 0) throw std::invalid_argument("Update payload is not valid UTF-8");
        std::wstring jsonText(static_cast<std::size_t>(chars), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<char const*>(payload.data()),
            static_cast<int>(payload.size()), jsonText.data(), chars);
        const auto json = winrt::Windows::Data::Json::JsonObject::Parse(jsonText);
        WindowsRelease release;
        release.Format = static_cast<int>(json.GetNamedNumber(L"format"));
        release.Product = json.GetNamedString(L"product").c_str();
        release.Arch = json.GetNamedString(L"arch").c_str();
        release.Version = json.GetNamedString(L"version").c_str();
        release.Sequence = static_cast<std::int64_t>(json.GetNamedNumber(L"sequence"));
        release.Build = json.GetNamedString(L"build").c_str();
        release.Issued = static_cast<std::int64_t>(json.GetNamedNumber(L"issued"));
        release.Expires = static_cast<std::int64_t>(json.GetNamedNumber(L"expires"));
        auto readDownload = [](winrt::Windows::Data::Json::JsonObject const& object)
        {
            UpdateDownload result;
            result.Sha256 = object.GetNamedString(L"sha256").c_str();
            result.Size = static_cast<std::int64_t>(object.GetNamedNumber(L"size"));
            for (auto const& url : object.GetNamedArray(L"urls")) result.Urls.push_back(url.GetString().c_str());
            return result;
        };
        release.Index = readDownload(json.GetNamedObject(L"index"));
        release.Archive = readDownload(json.GetNamedObject(L"archive"));
        for (auto const& block : json.GetNamedArray(L"blocks")) release.Blocks.push_back(block.GetString().c_str());
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        auto versionValid = [](std::wstring_view value)
        {
            int parts{}; int digitCount{}; bool digit{}; bool leadingZero{};
            for (std::size_t i = 0; i <= value.size(); ++i)
            {
                if (i < value.size() && value[i] >= L'0' && value[i] <= L'9')
                {
                    if (!digit) leadingZero = value[i] == L'0' && i + 1 < value.size() && value[i + 1] != L'.';
                    digit = true;
                    if (++digitCount > 9) return false;
                }
                else if (i == value.size() || value[i] == L'.')
                {
                    if (!digit || leadingZero) return false;
                    ++parts; digit = false; digitCount = 0; leadingZero = false;
                }
                else return false;
            }
            return parts == 4;
        };
        if (release.Format != 1 || release.Product != L"Osmium" || release.Arch != architecture || release.Sequence <= 0 ||
            !versionValid(release.Version) || release.Issued <= 0 || release.Issued > now + 600 || release.Expires <= release.Issued ||
            release.Expires - release.Issued > 90LL * 86400 || (checkExpiry && release.Expires <= now) ||
            !IsValidDownload(release.Index, IndexLimit) || !IsValidDownload(release.Archive, 400'000'000) ||
            !IsValidHttpsUrls(release.Blocks) || std::ranges::any_of(release.Blocks, [](auto const& url) { return !url.ends_with(L"/"); }))
            throw std::invalid_argument("Signed update release metadata is invalid");
        return release;
    }

    UpdateIndex DecodeIndex(std::span<std::uint8_t const> bytes, WindowsRelease const& release)
    {
        if (release.Index.Size != static_cast<std::int64_t>(bytes.size()) ||
            Digest(std::span<std::byte const>(reinterpret_cast<std::byte const*>(bytes.data()), bytes.size())) != release.Index.Sha256)
            throw std::invalid_argument("Update index size or digest mismatch");
        const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            reinterpret_cast<char const*>(bytes.data()), static_cast<int>(bytes.size()), nullptr, 0);
        if (length <= 0) throw std::invalid_argument("Update index is not valid UTF-8");
        std::wstring text(static_cast<std::size_t>(length), L'\0');
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<char const*>(bytes.data()),
            static_cast<int>(bytes.size()), text.data(), length)) throw std::invalid_argument("Update index decoding failed");
        const auto json = winrt::Windows::Data::Json::JsonObject::Parse(text);
        UpdateIndex result;
        result.Format = static_cast<int>(json.GetNamedNumber(L"format"));
        const auto files = json.GetNamedArray(L"files");
        if (result.Format != 1 || files.Size() == 0 || files.Size() > 2500) throw std::invalid_argument("Invalid update index header");

        std::set<std::wstring, std::less<>> foldedPaths;
        std::int64_t totalSize{};
        for (auto const& value : files)
        {
            const auto item = value.GetObject();
            UpdateFile file;
            file.Path = item.GetNamedString(L"path").c_str();
            file.Size = static_cast<std::int64_t>(item.GetNamedNumber(L"size"));
            file.Sha256 = item.GetNamedString(L"sha256").c_str();
            if (!IsManagedPath(file.Path) || !IsHash(file.Sha256) || file.Size < 0 || file.Size > 1024LL * 1024 * 1024)
                throw std::invalid_argument("Invalid update file entry");
            std::wstring folded = file.Path;
            std::ranges::transform(folded, folded.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            if (!foldedPaths.insert(folded).second) throw std::invalid_argument("Duplicate update path");

            std::int64_t fileSize{};
            for (auto const& blockValue : item.GetNamedArray(L"blocks"))
            {
                const auto blockJson = blockValue.GetObject();
                UpdateBlock block;
                block.Sha256 = blockJson.GetNamedString(L"sha256").c_str();
                block.Size = static_cast<int>(blockJson.GetNamedNumber(L"size"));
                block.StoredSha256 = blockJson.GetNamedString(L"storedSha256").c_str();
                block.StoredSize = static_cast<int>(blockJson.GetNamedNumber(L"storedSize"));
                block.Codec = blockJson.GetNamedString(L"codec").c_str();
                if (!IsHash(block.Sha256) || !IsHash(block.StoredSha256) || block.Size < 1 || block.Size > BlockMaximum ||
                    block.StoredSize < 1 || block.StoredSize > block.Size || (block.Codec != L"br" && block.Codec != L"raw") ||
                    (block.Codec == L"raw" && (block.Size != block.StoredSize || block.Sha256 != block.StoredSha256)))
                    throw std::invalid_argument("Invalid update block entry");
                fileSize += block.Size;
                file.Blocks.push_back(std::move(block));
            }
            totalSize += fileSize;
            if (fileSize != file.Size || totalSize > 1024LL * 1024 * 1024) throw std::invalid_argument("Update file block sizes mismatch");
            result.Files.push_back(std::move(file));
        }
        for (auto const& path : foldedPaths)
            for (auto slash = path.find(L'/'); slash != std::wstring::npos; slash = path.find(L'/', slash + 1))
                if (foldedPaths.contains(path.substr(0, slash))) throw std::invalid_argument("Update path conflict");
        if (!foldedPaths.contains(L"osmium.exe") || !foldedPaths.contains(L"osmium.dll") || !foldedPaths.contains(InventoryName))
            throw std::invalid_argument("Update index is missing required files");
        return result;
    }

    void WriteAtomicFile(std::filesystem::path const& path, std::span<std::byte const> data)
    {
        RequirePlainPath(path);
        GUID id{};
        if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Could not create a temporary file ID");
        wchar_t guid[40]{};
        if (!StringFromGUID2(id, guid, static_cast<int>(std::size(guid)))) throw std::runtime_error("Could not format a temporary file ID");
        auto temporary = path;
        temporary += L"." + std::wstring(guid).substr(1, 36) + L".part";

        HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
        if (file == INVALID_HANDLE_VALUE) throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        bool succeeded = false;
        try
        {
            std::size_t offset{};
            while (offset < data.size())
            {
                const DWORD request = static_cast<DWORD>(std::min<std::size_t>(data.size() - offset, MAXDWORD));
                DWORD written{};
                if (!WriteFile(file, data.data() + offset, request, &written, nullptr) || !written)
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                offset += written;
            }
            if (!FlushFileBuffers(file)) throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
            CloseHandle(file);
            file = INVALID_HANDLE_VALUE;
            if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
            succeeded = true;
        }
        catch (...)
        {
            if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
            if (!succeeded) DeleteFileW(temporary.c_str());
            throw;
        }
    }

}
module;

#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

module Osmium.Core.SessionCrypto;
import std;
import winrt.base;

namespace Osmium::Core
{
    namespace
    {
        class AlgorithmHandle final
        {
        public:
            explicit AlgorithmHandle(LPCWSTR name, ULONG flags = 0)
            {
                const auto status = BCryptOpenAlgorithmProvider(&value_, name, nullptr, flags);
                if (status < 0) winrt::throw_hresult(HRESULT_FROM_NT(status));
            }
            ~AlgorithmHandle() { if (value_) BCryptCloseAlgorithmProvider(value_, 0); }
            BCRYPT_ALG_HANDLE get() const noexcept { return value_; }
        private:
            BCRYPT_ALG_HANDLE value_{};
        };

        template<typename T, auto Release>
        class Handle final
        {
        public:
            Handle() = default;
            explicit Handle(T value) noexcept : value_(value) {}
            ~Handle() { reset(); }
            Handle(Handle const&) = delete;
            Handle& operator=(Handle const&) = delete;
            Handle(Handle&& other) noexcept : value_(std::exchange(other.value_, {})) {}
            Handle& operator=(Handle&& other) noexcept
            {
                if (this != &other) { reset(); value_ = std::exchange(other.value_, {}); }
                return *this;
            }
            T get() const noexcept { return value_; }
            T release() noexcept { return std::exchange(value_, {}); }
            void reset(T value = {}) noexcept { if (value_) Release(value_); value_ = value; }
        private:
            T value_{};
        };

        using KeyHandle = Handle<BCRYPT_KEY_HANDLE, BCryptDestroyKey>;
        using SecretHandle = Handle<BCRYPT_SECRET_HANDLE, BCryptDestroySecret>;
        using HashHandle = Handle<BCRYPT_HASH_HANDLE, BCryptDestroyHash>;

        void Check(NTSTATUS status)
        {
            if (status < 0) winrt::throw_hresult(HRESULT_FROM_NT(status));
        }

        std::vector<std::uint8_t> Utf8(std::wstring_view value)
        {
            if (value.empty()) return {};
            const auto count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (!count) winrt::throw_last_error();
            std::vector<std::uint8_t> output(static_cast<std::size_t>(count));
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                reinterpret_cast<char*>(output.data()), count, nullptr, nullptr)) winrt::throw_last_error();
            return output;
        }

        std::array<std::uint8_t, 32> Hash(std::span<std::uint8_t const> value)
        {
            AlgorithmHandle algorithm(BCRYPT_SHA256_ALGORITHM);
            DWORD objectSize = 0;
            DWORD propertySize = sizeof(objectSize);
            Check(BCryptGetProperty(algorithm.get(), BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectSize), propertySize, &propertySize, 0));
            std::vector<std::uint8_t> object(objectSize);
            BCRYPT_HASH_HANDLE rawHash{};
            Check(BCryptCreateHash(algorithm.get(), &rawHash, object.data(), objectSize, nullptr, 0, 0));
            HashHandle hash(rawHash);
            Check(BCryptHashData(hash.get(), const_cast<PUCHAR>(value.data()), static_cast<ULONG>(value.size()), 0));
            std::array<std::uint8_t, 32> output{};
            Check(BCryptFinishHash(hash.get(), output.data(), static_cast<ULONG>(output.size()), 0));
            return output;
        }

        std::array<std::uint8_t, 32> Hmac(std::span<std::uint8_t const> key,
            std::span<std::uint8_t const> value)
        {
            AlgorithmHandle algorithm(BCRYPT_SHA256_ALGORITHM, BCRYPT_ALG_HANDLE_HMAC_FLAG);
            DWORD objectSize = 0;
            DWORD size = sizeof(objectSize);
            Check(BCryptGetProperty(algorithm.get(), BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectSize), size, &size, 0));
            std::vector<std::uint8_t> object(objectSize);
            HashHandle hash;
            BCRYPT_HASH_HANDLE rawHash{};
            Check(BCryptCreateHash(algorithm.get(), &rawHash, object.data(), objectSize,
                const_cast<PUCHAR>(key.data()), static_cast<ULONG>(key.size()), 0));
            hash.reset(rawHash);
            Check(BCryptHashData(hash.get(), const_cast<PUCHAR>(value.data()), static_cast<ULONG>(value.size()), 0));
            std::array<std::uint8_t, 32> output{};
            Check(BCryptFinishHash(hash.get(), output.data(), static_cast<ULONG>(output.size()), 0));
            return output;
        }

        std::vector<std::uint8_t> Hkdf(std::span<std::uint8_t const> secret,
            std::span<std::uint8_t const> salt, std::string_view info)
        {
            std::array<std::uint8_t, 32> zeroSalt{};
            const auto prk = Hmac(salt.empty() ? std::span<std::uint8_t const>(zeroSalt) : salt, secret);
            std::vector<std::uint8_t> input(info.begin(), info.end());
            input.push_back(1);
            const auto output = Hmac(prk, input);
            return {output.begin(), output.end()};
        }

        KeyHandle ImportPeerPublicKey(std::span<std::uint8_t const> subjectPublicKeyInfo,
            BCRYPT_ALG_HANDLE algorithm)
        {
            if (subjectPublicKeyInfo.size() != 91 || subjectPublicKeyInfo[0] != 0x30 ||
                subjectPublicKeyInfo[2] != 0x30 || subjectPublicKeyInfo[23] != 0x03 ||
                subjectPublicKeyInfo[24] != 0x42 || subjectPublicKeyInfo[25] != 0 ||
                subjectPublicKeyInfo[26] != 0x04) winrt::throw_hresult(E_INVALIDARG);
            std::vector<std::uint8_t> blob(sizeof(BCRYPT_ECCKEY_BLOB) + 64);
            auto header = reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(blob.data());
            header->dwMagic = BCRYPT_ECDH_PUBLIC_P256_MAGIC;
            header->cbKey = 32;
            std::copy_n(subjectPublicKeyInfo.begin() + 27, 64, blob.begin() + sizeof(BCRYPT_ECCKEY_BLOB));
            BCRYPT_KEY_HANDLE key{};
            Check(BCryptImportKeyPair(algorithm, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key,
                blob.data(), static_cast<ULONG>(blob.size()), 0));
            return KeyHandle(key);
        }
    }

    EcdhKeyPair::EcdhKeyPair()
    {
        BCRYPT_ALG_HANDLE algorithm{};
        Check(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_ECDH_P256_ALGORITHM, nullptr, 0));
        algorithm_ = algorithm;
        BCRYPT_KEY_HANDLE key{};
        Check(BCryptGenerateKeyPair(algorithm, &key, 256, 0));
        key_ = key;
        Check(BCryptFinalizeKeyPair(key, 0));
    }

    EcdhKeyPair::~EcdhKeyPair()
    {
        if (key_) BCryptDestroyKey(static_cast<BCRYPT_KEY_HANDLE>(key_));
        if (algorithm_) BCryptCloseAlgorithmProvider(static_cast<BCRYPT_ALG_HANDLE>(algorithm_), 0);
    }

    EcdhKeyPair::EcdhKeyPair(EcdhKeyPair&& other) noexcept
        : algorithm_(std::exchange(other.algorithm_, nullptr)), key_(std::exchange(other.key_, nullptr))
    {
    }

    EcdhKeyPair& EcdhKeyPair::operator=(EcdhKeyPair&& other) noexcept
    {
        if (this == &other) return *this;
        if (key_) BCryptDestroyKey(static_cast<BCRYPT_KEY_HANDLE>(key_));
        if (algorithm_) BCryptCloseAlgorithmProvider(static_cast<BCRYPT_ALG_HANDLE>(algorithm_), 0);
        algorithm_ = std::exchange(other.algorithm_, nullptr);
        key_ = std::exchange(other.key_, nullptr);
        return *this;
    }

    std::vector<std::uint8_t> EcdhKeyPair::PublicKeySubjectPublicKeyInfo() const
    {
        ULONG size = 0;
        Check(BCryptExportKey(static_cast<BCRYPT_KEY_HANDLE>(key_), nullptr, BCRYPT_ECCPUBLIC_BLOB,
            nullptr, 0, &size, 0));
        std::vector<std::uint8_t> blob(size);
        Check(BCryptExportKey(static_cast<BCRYPT_KEY_HANDLE>(key_), nullptr, BCRYPT_ECCPUBLIC_BLOB,
            blob.data(), size, &size, 0));
        const auto headerSize = sizeof(BCRYPT_ECCKEY_BLOB);
        if (size != headerSize + 64 || reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(blob.data())->cbKey != 32)
            winrt::throw_hresult(E_FAIL);
        constexpr std::array<std::uint8_t, 27> prefix{
            0x30,0x59,0x30,0x13,0x06,0x07,0x2A,0x86,0x48,0xCE,0x3D,0x02,0x01,
            0x06,0x08,0x2A,0x86,0x48,0xCE,0x3D,0x03,0x01,0x07,0x03,0x42,0x00,0x04};
        std::vector<std::uint8_t> spki(prefix.begin(), prefix.end());
        spki.insert(spki.end(), blob.begin() + headerSize, blob.begin() + size);
        return spki;
    }

    std::vector<std::uint8_t> EcdhKeyPair::DeriveSessionKey(std::span<std::uint8_t const> peerPublicKey,
        std::span<std::uint8_t const> sessionToken) const
    {
        if (sessionToken.size() != 16) winrt::throw_hresult(E_INVALIDARG);
        auto algorithm = static_cast<BCRYPT_ALG_HANDLE>(algorithm_);
        auto peer = ImportPeerPublicKey(peerPublicKey, algorithm);
        BCRYPT_SECRET_HANDLE rawSecret{};
        Check(BCryptSecretAgreement(static_cast<BCRYPT_KEY_HANDLE>(key_), peer.get(), &rawSecret, 0));
        SecretHandle secret(rawSecret);
        ULONG size = 0;
        Check(BCryptDeriveKey(secret.get(), BCRYPT_KDF_RAW_SECRET, nullptr, nullptr, 0, &size, 0));
        std::vector<std::uint8_t> material(size);
        Check(BCryptDeriveKey(secret.get(), BCRYPT_KDF_RAW_SECRET, nullptr, material.data(), size, &size, 0));
        const auto result = Hkdf(material, sessionToken, "OSM1-SESSION-KEY-V1");
        SecureZeroMemory(material.data(), material.size());
        return result;
    }

    std::array<std::uint8_t, 32> ComputeAccessAuthTag(std::wstring_view accessCode,
        std::span<std::uint8_t const> sessionToken, std::span<std::uint8_t const> challengeNonce,
        std::span<std::uint8_t const> clientPublicKey, std::span<std::uint8_t const> hostPublicKey)
    {
        if (sessionToken.size() != 16 || challengeNonce.size() != 16) winrt::throw_hresult(E_INVALIDARG);
        std::wstring normalized(accessCode);
        while (!normalized.empty() && iswspace(normalized.front())) normalized.erase(normalized.begin());
        while (!normalized.empty() && iswspace(normalized.back())) normalized.pop_back();
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
            [](wchar_t character) { return static_cast<wchar_t>(std::towupper(character)); });
        const auto code = Utf8(normalized);
        const auto codeHash = Hash(code);
        std::vector<std::uint8_t> message;
        message.reserve(sessionToken.size() + challengeNonce.size() + clientPublicKey.size() + hostPublicKey.size());
        message.insert(message.end(), sessionToken.begin(), sessionToken.end());
        message.insert(message.end(), challengeNonce.begin(), challengeNonce.end());
        message.insert(message.end(), clientPublicKey.begin(), clientPublicKey.end());
        message.insert(message.end(), hostPublicKey.begin(), hostPublicKey.end());
        const auto tag = Hmac(codeHash, message);
        SecureZeroMemory(const_cast<std::uint8_t*>(code.data()), code.size());
        SecureZeroMemory(const_cast<std::uint8_t*>(codeHash.data()), codeHash.size());
        return tag;
    }

    std::array<std::uint8_t, 32> BindSignalingAuthTag(std::span<std::uint8_t const> sessionKey,
        std::span<std::uint8_t const> authTag)
    {
        if (sessionKey.size() != 32 || authTag.size() != 32) winrt::throw_hresult(E_INVALIDARG);
        constexpr std::string_view context = "OSM1-CONNECT-AUTH-V2";
        std::vector<std::uint8_t> input(context.begin(), context.end());
        input.insert(input.end(), authTag.begin(), authTag.end());
        return Hmac(sessionKey, input);
    }

    std::string Base64Encode(std::span<std::uint8_t const> bytes)
    {
        DWORD chars = 0;
        if (!CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()),
            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &chars)) winrt::throw_last_error();
        std::string result(chars, '\0');
        if (!CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()),
            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, result.data(), &chars)) winrt::throw_last_error();
        while (!result.empty() && (result.back() == '\0' || result.back() == '\n' || result.back() == '\r')) result.pop_back();
        return result;
    }

    std::string Base64UrlEncode(std::span<std::uint8_t const> bytes)
    {
        DWORD chars = 0;
        if (!CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()),
            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &chars)) winrt::throw_last_error();
        std::string result(chars, '\0');
        if (!CryptBinaryToStringA(bytes.data(), static_cast<DWORD>(bytes.size()),
            CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, result.data(), &chars)) winrt::throw_last_error();
        result.resize(chars);
        while (!result.empty() && (result.back() == '\0' || result.back() == '=')) result.pop_back();
        std::replace(result.begin(), result.end(), '+', '-');
        std::replace(result.begin(), result.end(), '/', '_');
        return result;
    }

    std::vector<std::uint8_t> Base64UrlDecode(std::string_view text)
    {
        std::string standard(text);
        std::replace(standard.begin(), standard.end(), '-', '+');
        std::replace(standard.begin(), standard.end(), '_', '/');
        while (standard.size() % 4) standard.push_back('=');
        DWORD bytes = 0;
        if (!CryptStringToBinaryA(standard.c_str(), static_cast<DWORD>(standard.size()),
            CRYPT_STRING_BASE64, nullptr, &bytes, nullptr, nullptr)) winrt::throw_hresult(E_INVALIDARG);
        std::vector<std::uint8_t> output(bytes);
        if (!CryptStringToBinaryA(standard.c_str(), static_cast<DWORD>(standard.size()),
            CRYPT_STRING_BASE64, output.data(), &bytes, nullptr, nullptr)) winrt::throw_hresult(E_INVALIDARG);
        output.resize(bytes);
        return output;
    }
}

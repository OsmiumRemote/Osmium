module;

#include <windows.h>
#include <bcrypt.h>

module Osmium.Core.ShellCredentialStore;
import std;
import winrt_base;
import winrt.Windows.Data.Json;

namespace Osmium::Core
{
    namespace
    {
        constexpr std::size_t HeaderBytes = 45;
        constexpr std::size_t MaximumBytes = 16384;
        constexpr ULONG Iterations = 600000;

        void Check(NTSTATUS status)
        {
            if (status < 0) winrt::throw_hresult(HRESULT_FROM_NT(status));
        }

        std::string Utf8(std::wstring_view text)
        {
            if (text.empty()) return {};
            const auto size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
            if (!size) winrt::throw_last_error();
            std::string value(static_cast<std::size_t>(size), '\0');
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                static_cast<int>(text.size()), value.data(), size, nullptr, nullptr)) winrt::throw_last_error();
            return value;
        }

        std::wstring ReadString(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* key,
            bool nullable = false)
        {
            using winrt::Windows::Data::Json::JsonValueType;
            if (!object.HasKey(key))
            {
                if (nullable) return {};
                throw std::runtime_error("Invalid credential envelope");
            }
            auto const value = object.GetNamedValue(key);
            if (value.ValueType() == JsonValueType::Null && nullable) return {};
            if (value.ValueType() != JsonValueType::String) throw std::runtime_error("Invalid credential envelope");
            return std::wstring(value.GetString());
        }

        std::vector<std::uint8_t> Serialize(ShellCredential const& credential)
        {
            using namespace winrt::Windows::Data::Json;
            JsonObject value;
            value.Insert(L"Username", JsonValue::CreateStringValue(credential.username));
            value.Insert(L"Secret", JsonValue::CreateStringValue(credential.secret));
            if (credential.privateKey.empty()) value.Insert(L"PrivateKey", JsonValue::CreateNullValue());
            else value.Insert(L"PrivateKey", JsonValue::CreateStringValue(credential.privateKey));
            value.Insert(L"HostKey", JsonValue::CreateStringValue(credential.hostKey));
            const auto bytes = Utf8(value.Stringify().c_str());
            return {bytes.begin(), bytes.end()};
        }

        ShellCredential Deserialize(std::vector<std::uint8_t> const& bytes)
        {
            const std::string json(bytes.begin(), bytes.end());
            const auto wide = winrt::to_hstring(json);
            auto value = winrt::Windows::Data::Json::JsonObject::Parse(wide);
            return {ReadString(value, L"Username"), ReadString(value, L"Secret"),
                ReadString(value, L"PrivateKey", true), ReadString(value, L"HostKey")};
        }

        class BCryptAlgorithm final
        {
        public:
            explicit BCryptAlgorithm(LPCWSTR algorithm, ULONG flags = 0)
            {
                Check(BCryptOpenAlgorithmProvider(&handle_, algorithm, nullptr, flags));
            }
            ~BCryptAlgorithm() { if (handle_) BCryptCloseAlgorithmProvider(handle_, 0); }
            BCRYPT_ALG_HANDLE get() const noexcept { return handle_; }
        private:
            BCRYPT_ALG_HANDLE handle_{};
        };

        class BCryptKey final
        {
        public:
            BCryptKey(BCRYPT_ALG_HANDLE algorithm, std::uint8_t* key, ULONG size)
            {
                Check(BCryptGenerateSymmetricKey(algorithm, &handle_, nullptr, 0, key, size, 0));
            }
            ~BCryptKey() { if (handle_) BCryptDestroyKey(handle_); }
            BCRYPT_KEY_HANDLE get() const noexcept { return handle_; }
        private:
            BCRYPT_KEY_HANDLE handle_{};
        };

        std::array<std::uint8_t, 32> DeriveKey(std::wstring_view passphrase, std::uint8_t const* salt)
        {
            BCryptAlgorithm algorithm(BCRYPT_SHA256_ALGORITHM, BCRYPT_ALG_HANDLE_HMAC_FLAG);
            std::array<std::uint8_t, 32> key{};
            const auto password = Utf8(passphrase);
            Check(BCryptDeriveKeyPBKDF2(algorithm.get(), reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())),
                static_cast<ULONG>(password.size()), const_cast<PUCHAR>(salt), 16, Iterations,
                key.data(), static_cast<ULONG>(key.size()), 0));
            return key;
        }

        void Crypt(bool encrypt, std::wstring_view deviceId, std::wstring_view passphrase,
            std::vector<std::uint8_t>& envelope, std::uint8_t* plaintext, ULONG plainSize)
        {
            auto key = DeriveKey(passphrase, envelope.data() + 1);
            BCryptAlgorithm algorithm(BCRYPT_AES_ALGORITHM);
            Check(BCryptSetProperty(algorithm.get(), BCRYPT_CHAINING_MODE,
                reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)),
                sizeof(BCRYPT_CHAIN_MODE_GCM), 0));
            BCryptKey secret(algorithm.get(), key.data(), static_cast<ULONG>(key.size()));
            auto associatedDataText = Utf8(std::wstring(L"osmium-shell-v1:") + std::wstring(deviceId));
            BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth{};
            BCRYPT_INIT_AUTH_MODE_INFO(auth);
            auth.pbNonce = envelope.data() + 17;
            auth.cbNonce = 12;
            auth.pbTag = envelope.data() + 29;
            auth.cbTag = 16;
            auth.pbAuthData = reinterpret_cast<PUCHAR>(associatedDataText.data());
            auth.cbAuthData = static_cast<ULONG>(associatedDataText.size());
            ULONG written = 0;
            PUCHAR input = encrypt ? plaintext : envelope.data() + HeaderBytes;
            PUCHAR output = encrypt ? envelope.data() + HeaderBytes : plaintext;
            const NTSTATUS result = encrypt
                ? BCryptEncrypt(secret.get(), input, plainSize, &auth, nullptr, 0, output, plainSize, &written, 0)
                : BCryptDecrypt(secret.get(), input, plainSize, &auth, nullptr, 0, output, plainSize, &written, 0);
            SecureZeroMemory(key.data(), key.size());
            Check(result);
            if (written != plainSize) throw std::runtime_error("Invalid encrypted credential length");
        }
    }

    ShellCredentialStore::ShellCredentialStore(std::filesystem::path const& localAppData)
        : directory_(localAppData / L"Osmium" / L"ShellCredentials")
    {
    }

    std::wstring ShellCredentialStore::DeviceId(std::wstring_view input)
    {
        std::wstring id;
        for (wchar_t value : input) if (!iswspace(value)) id.push_back(value);
        if (id.size() < 6 || id.size() > 12 || !std::all_of(id.begin(), id.end(), [](wchar_t value)
            { return value >= L'0' && value <= L'9'; })) throw std::invalid_argument("Invalid device identifier");
        return id;
    }

    std::filesystem::path ShellCredentialStore::FileFor(std::wstring_view id) const
    {
        return directory_ / (DeviceId(id) + L".bin");
    }

    std::vector<std::wstring> ShellCredentialStore::ListDevices() const
    {
        std::vector<std::wstring> devices;
        std::error_code error;
        if (!std::filesystem::exists(directory_, error)) return devices;
        for (std::filesystem::directory_iterator item(directory_, error), end; !error && item != end; item.increment(error))
        {
            if (!item->is_regular_file(error) || item->path().extension() != L".bin") continue;
            try { devices.push_back(DeviceId(item->path().stem().native())); }
            catch (std::invalid_argument const&) {}
        }
        std::sort(devices.begin(), devices.end());
        return devices;
    }

    std::vector<std::uint8_t> ShellCredentialStore::Read(std::wstring_view id) const
    {
        const auto path = FileFor(id);
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) return {};
        const auto size = file.tellg();
        if (size <= static_cast<std::streamoff>(HeaderBytes) || size > static_cast<std::streamoff>(MaximumBytes))
            throw std::runtime_error("Invalid shell credential envelope");
        std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(data.data()), size)) throw std::runtime_error("Could not read shell credential");
        return data;
    }

    void ShellCredentialStore::Write(std::wstring_view id, std::vector<std::uint8_t> const& envelope) const
    {
        if (envelope.size() <= HeaderBytes || envelope.size() > MaximumBytes) throw std::invalid_argument("Invalid envelope size");
        std::filesystem::create_directories(directory_);
        const auto path = FileFor(id);
        auto temporary = path;
        temporary += L".tmp";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            file.write(reinterpret_cast<char const*>(envelope.data()), static_cast<std::streamsize>(envelope.size()));
            file.flush();
            if (!file) throw std::runtime_error("Could not write shell credential");
        }
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            DeleteFileW(temporary.c_str());
            winrt::throw_last_error();
        }
    }

    void ShellCredentialStore::Delete(std::wstring_view id) const
    {
        DeleteFileW(FileFor(id).c_str());
    }

    std::vector<std::uint8_t> ShellCredentialStore::Encrypt(std::wstring_view id, std::wstring_view passphrase,
        ShellCredential const& credential) const
    {
        if (passphrase.size() < 12 || passphrase.size() > 256) throw std::invalid_argument("Invalid passphrase length");
        auto plain = Serialize(credential);
        if (plain.size() + HeaderBytes > MaximumBytes) throw std::invalid_argument("Credential too long");
        std::vector<std::uint8_t> envelope(HeaderBytes + plain.size());
        envelope[0] = 1;
        Check(BCryptGenRandom(nullptr, envelope.data() + 1, 28, BCRYPT_USE_SYSTEM_PREFERRED_RNG));
        try { Crypt(true, DeviceId(id), passphrase, envelope, plain.data(), static_cast<ULONG>(plain.size())); }
        catch (...) { SecureZeroMemory(plain.data(), plain.size()); throw; }
        SecureZeroMemory(plain.data(), plain.size());
        return envelope;
    }

    ShellCredential ShellCredentialStore::Decrypt(std::wstring_view id, std::wstring_view passphrase,
        std::vector<std::uint8_t> const& input) const
    {
        if (input.size() <= HeaderBytes || input.size() > MaximumBytes || input[0] != 1 ||
            passphrase.size() < 12 || passphrase.size() > 256) throw std::runtime_error("Invalid shell credential envelope");
        auto envelope = input;
        std::vector<std::uint8_t> plain(envelope.size() - HeaderBytes);
        Crypt(false, DeviceId(id), passphrase, envelope, plain.data(), static_cast<ULONG>(plain.size()));
        try
        {
            auto credential = Deserialize(plain);
            SecureZeroMemory(plain.data(), plain.size());
            return credential;
        }
        catch (...)
        {
            SecureZeroMemory(plain.data(), plain.size());
            throw;
        }
    }
}

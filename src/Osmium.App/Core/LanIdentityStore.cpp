module;
#include <windows.h>
#include <wincrypt.h>
#include <ncrypt.h>
#include <bcrypt.h>
#ifdef GetObject
#undef GetObject
#endif

module Osmium.Core.LanIdentityStore;

import std;
import winrt_base;
import winrt.Windows.Data.Json;
import Osmium.Core.DpapiStorage;
import Osmium.Core.LanNetwork;

namespace Osmium::Core
{
    namespace
    {
        constexpr std::size_t MaxIdentityBytes = 16 * 1024;
        constexpr std::size_t MaxTrustBytes = 64 * 1024;

        std::span<std::byte const> IdentityEntropy() noexcept
        {
            static constexpr char value[] = "Osmium LAN identity v1";
            return { reinterpret_cast<std::byte const*>(value), sizeof(value) - 1 };
        }

        std::span<std::byte const> TrustEntropy() noexcept
        {
            static constexpr char value[] = "Osmium LAN pairing v1";
            return { reinterpret_cast<std::byte const*>(value), sizeof(value) - 1 };
        }

        [[noreturn]] void ThrowWin32(DWORD error, char const* operation)
        {
            throw std::system_error(static_cast<int>(error), std::system_category(), operation);
        }

        void CheckWin32(BOOL result, char const* operation)
        {
            if (!result) ThrowWin32(GetLastError(), operation);
        }

        void CheckSecurityStatus(SECURITY_STATUS result, char const* operation)
        {
            if (result != ERROR_SUCCESS)
                throw std::system_error(static_cast<int>(result), std::system_category(), operation);
        }

        class SecureByteVector final
        {
        public:
            SecureByteVector() = default;
            explicit SecureByteVector(std::vector<std::byte> bytes) : value_(std::move(bytes))
            {
            }
            ~SecureByteVector()
            {
                if (!value_.empty()) SecureZeroMemory(value_.data(), value_.size());
            }
            SecureByteVector(SecureByteVector const&) = delete;
            SecureByteVector& operator=(SecureByteVector const&) = delete;
            SecureByteVector(SecureByteVector&& other) noexcept : value_(std::exchange(other.value_, {}))
            {
            }
            SecureByteVector& operator=(SecureByteVector&& other) noexcept
            {
                if (this == &other) return *this;
                if (!value_.empty()) SecureZeroMemory(value_.data(), value_.size());
                value_ = std::exchange(other.value_, {});
                return *this;
            }
            std::vector<std::byte>& Value() noexcept
            {
                return value_;
            }
            std::vector<std::byte> Release() noexcept
            {
                return std::exchange(value_, {});
            }
        private:
            std::vector<std::byte> value_;
        };

        struct ProviderHandle final
        {
            NCRYPT_PROV_HANDLE Value{};
            ~ProviderHandle()
            {
                if (Value) NCryptFreeObject(Value);
            }
        };

        struct KeyHandle final
        {
            NCRYPT_KEY_HANDLE Value{};
            ~KeyHandle()
            {
                if (Value) NCryptDeleteKey(Value, 0);
            }
        };

        struct StoreHandle final
        {
            HCERTSTORE Value{};
            ~StoreHandle()
            {
                if (Value) CertCloseStore(Value, 0);
            }
            HCERTSTORE Release() noexcept
            {
                return std::exchange(Value, nullptr);
            }
        };

        struct CertificateHandle final
        {
            PCCERT_CONTEXT Value{};
            ~CertificateHandle()
            {
                if (Value) CertFreeCertificateContext(Value);
            }
            PCCERT_CONTEXT Release() noexcept
            {
                return std::exchange(Value, nullptr);
            }
        };

        std::optional<std::vector<std::byte>> ReadDecryptedFile(std::filesystem::path const& path,
                                                                std::size_t maximumBytes, std::span<std::byte const> entropy)
        {
            std::error_code error;
            const bool exists = std::filesystem::exists(path, error);
            if (error) throw std::system_error(error, "checking LAN store file");
            if (!exists) return std::nullopt;

            const auto size = std::filesystem::file_size(path, error);
            if (error) throw std::system_error(error, "reading LAN store file size");
            if (size == 0 || size > maximumBytes) throw std::invalid_argument("LAN store file size is invalid");

            std::ifstream file(path, std::ios::binary);
            if (!file) throw std::runtime_error("Could not open the LAN store file");
            std::vector<std::byte> cipher(static_cast<std::size_t>(size));
            file.read(reinterpret_cast<char*>(cipher.data()), static_cast<std::streamsize>(cipher.size()));
            if (file.gcount() != static_cast<std::streamsize>(cipher.size()))
                throw std::runtime_error("Could not read the LAN store file");

            auto plain = DpapiStorage::Unprotect(cipher, entropy);
            if (!plain) throw std::runtime_error("Could not decrypt the LAN store file");
            return std::move(*plain);
        }

        void WriteProtectedFile(std::filesystem::path const& path, std::span<std::byte const> plain,
                                std::span<std::byte const> entropy)
        {
            auto cipher = DpapiStorage::Protect(plain, entropy, L"Osmium LAN", false);
            if (!cipher) throw std::runtime_error("Could not encrypt the LAN store file");
            DpapiStorage::WriteBytesAtomic(path, *cipher);
        }

        std::vector<BYTE> EncodeCertificateObject(LPCSTR structureType, void const* value)
        {
            constexpr DWORD Encoding = X509_ASN_ENCODING | PKCS_7_ASN_ENCODING;
            DWORD size{};
            if (!CryptEncodeObjectEx(Encoding, structureType, value, 0, nullptr, nullptr, &size) &&
                (GetLastError() != ERROR_MORE_DATA || size == 0))
                ThrowWin32(GetLastError(), "CryptEncodeObjectEx(size)");
            if (size == 0) throw std::runtime_error("Certificate extension encoded to an empty value");
            std::vector<BYTE> encoded(size);
            CheckWin32(CryptEncodeObjectEx(Encoding, structureType, value, 0, nullptr, encoded.data(), &size),
                       "CryptEncodeObjectEx");
            encoded.resize(size);
            return encoded;
        }

        std::wstring NewKeyContainerName()
        {
            std::array<std::uint8_t, 16> random{};
            CheckSecurityStatus(BCryptGenRandom(nullptr, random.data(), static_cast<ULONG>(random.size()),
                                                BCRYPT_USE_SYSTEM_PREFERRED_RNG), "BCryptGenRandom");
            constexpr wchar_t Hex[] = L"0123456789ABCDEF";
            std::wstring name = L"Osmium LAN ";
            name.reserve(name.size() + random.size() * 2);
            for (const auto value : random)
            {
                name.push_back(Hex[value >> 4]);
                name.push_back(Hex[value & 0x0F]);
            }
            return name;
        }

        void ValidateTrust(LanTrust const& trust)
        {
            if (trust.Fingerprint.size() != 64 || trust.Name.empty() || trust.Port == 0)
                throw std::invalid_argument("LAN trust entry is invalid");
            for (const auto character : trust.Fingerprint)
                if (!((character >= L'0' && character <= L'9') || (character >= L'A' && character <= L'F')))
                    throw std::invalid_argument("LAN trust fingerprint is invalid");
            LanIPv4Address address{};
            if (!TryParseLanAddress(trust.Address, address)) throw std::invalid_argument("LAN trust address is invalid");
        }

        std::optional<std::wstring> ReadStringProperty(winrt::Windows::Data::Json::JsonObject const& object,
                                                       std::wstring_view name)
        {
            const auto key = winrt::hstring{ name };
            if (!object.HasKey(key)) return std::nullopt;
            const auto value = object.GetNamedValue(key, nullptr);
            if (!value || value.ValueType() != winrt::Windows::Data::Json::JsonValueType::String) return std::nullopt;
            const auto text = value.GetString();
            return std::wstring(text.c_str(), text.size());
        }

        std::optional<bool> ReadBooleanProperty(winrt::Windows::Data::Json::JsonObject const& object,
                                                std::wstring_view name)
        {
            const auto key = winrt::hstring{ name };
            if (!object.HasKey(key)) return std::nullopt;
            const auto value = object.GetNamedValue(key, nullptr);
            if (!value || value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Boolean) return std::nullopt;
            return value.GetBoolean();
        }

        std::optional<std::uint16_t> ReadPortProperty(winrt::Windows::Data::Json::JsonObject const& object)
        {
            if (!object.HasKey(L"Port")) return std::nullopt;
            const auto value = object.GetNamedValue(L"Port", nullptr);
            if (!value || value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Number) return std::nullopt;
            const double number = value.GetNumber();
            if (!std::isfinite(number) || number < 1 || number > 65535 || std::trunc(number) != number) return std::nullopt;
            return static_cast<std::uint16_t>(number);
        }

        std::string ToUtf8(std::span<std::byte const> bytes)
        {
            return std::string(reinterpret_cast<char const*>(bytes.data()), bytes.size());
        }
    }

    LanIdentity::~LanIdentity()
    {
        if (certificate_) CertFreeCertificateContext(static_cast<PCCERT_CONTEXT>(certificate_));
        if (store_) CertCloseStore(static_cast<HCERTSTORE>(store_), 0);
    }

    std::wstring LanIdentity::Fingerprint() const
    {
        const auto certificate = static_cast<PCCERT_CONTEXT>(certificate_);
        if (!certificate) throw std::logic_error("LAN identity certificate is unavailable");
        std::array<std::uint8_t, 32> hash{};
        DWORD hashSize = static_cast<DWORD>(hash.size());
        CheckWin32(CryptHashCertificate2(BCRYPT_SHA256_ALGORITHM, 0, nullptr,
                                         certificate->pbCertEncoded, certificate->cbCertEncoded, hash.data(), &hashSize),
                   "CryptHashCertificate2");
        if (hashSize != hash.size()) throw std::runtime_error("LAN identity fingerprint size is invalid");

        constexpr wchar_t Hex[] = L"0123456789ABCDEF";
        std::wstring fingerprint;
        fingerprint.reserve(hash.size() * 2);
        for (const auto value : hash)
        {
            fingerprint.push_back(Hex[value >> 4]);
            fingerprint.push_back(Hex[value & 0x0F]);
        }
        return fingerprint;
    }

    LanIdentityStore::LanIdentityStore(std::filesystem::path dataDirectory)
        : identityPath_(dataDirectory / L"lan-identity.dat"), trustPath_(dataDirectory / L"lan-pairings.dat")
    {
    }

    LanIdentityStore::~LanIdentityStore()
    {
        std::scoped_lock lock(mutex_);
        disposed_ = true;
        identity_.reset();
        trust_.reset();
    }

    std::vector<std::byte> LanIdentityStore::CreateIdentityPfx()
    {
        ProviderHandle provider;
        CheckSecurityStatus(NCryptOpenStorageProvider(&provider.Value, MS_KEY_STORAGE_PROVIDER, 0),
                            "NCryptOpenStorageProvider");

        const auto containerName = NewKeyContainerName();
        KeyHandle key;
        CheckSecurityStatus(NCryptCreatePersistedKey(provider.Value, &key.Value, NCRYPT_ECDSA_P256_ALGORITHM,
                                                     containerName.c_str(), 0, 0), "NCryptCreatePersistedKey(ECDSA P-256)");
        DWORD exportPolicy = NCRYPT_ALLOW_EXPORT_FLAG | NCRYPT_ALLOW_PLAINTEXT_EXPORT_FLAG;
        CheckSecurityStatus(NCryptSetProperty(key.Value, NCRYPT_EXPORT_POLICY_PROPERTY,
                                              reinterpret_cast<PBYTE>(&exportPolicy), sizeof(exportPolicy), 0), "NCryptSetProperty(export policy)");
        CheckSecurityStatus(NCryptFinalizeKey(key.Value, 0), "NCryptFinalizeKey");

        constexpr DWORD Encoding = X509_ASN_ENCODING | PKCS_7_ASN_ENCODING;
        DWORD subjectSize{};
        if (!CertStrToNameW(Encoding, L"CN=Osmium LAN", CERT_X500_NAME_STR, nullptr, nullptr, &subjectSize, nullptr) &&
            (GetLastError() != ERROR_MORE_DATA || subjectSize == 0))
            ThrowWin32(GetLastError(), "CertStrToNameW(size)");
        std::vector<BYTE> subjectBytes(subjectSize);
        CheckWin32(CertStrToNameW(Encoding, L"CN=Osmium LAN", CERT_X500_NAME_STR, nullptr,
                                  subjectBytes.data(), &subjectSize, nullptr), "CertStrToNameW");
        CERT_NAME_BLOB subject{ subjectSize, subjectBytes.data() };

        CERT_BASIC_CONSTRAINTS2_INFO constraints{ FALSE, FALSE, 0 };
        BYTE digitalSignature = 0x80;
        CRYPT_BIT_BLOB usage{ 1, &digitalSignature, 7 };
        LPSTR usages[]{ const_cast<LPSTR>(szOID_PKIX_KP_SERVER_AUTH), const_cast<LPSTR>(szOID_PKIX_KP_CLIENT_AUTH) };
        CERT_ENHKEY_USAGE enhancedUsage{ static_cast<DWORD>(std::size(usages)), usages };
        const auto encodedConstraints = EncodeCertificateObject(X509_BASIC_CONSTRAINTS2, &constraints);
        const auto encodedUsage = EncodeCertificateObject(X509_KEY_USAGE, &usage);
        const auto encodedEnhancedUsage = EncodeCertificateObject(X509_ENHANCED_KEY_USAGE, &enhancedUsage);
        std::array<CERT_EXTENSION, 3> extensions{ {
            { const_cast<LPSTR>(szOID_BASIC_CONSTRAINTS2), TRUE,
                { static_cast<DWORD>(encodedConstraints.size()), const_cast<BYTE*>(encodedConstraints.data()) } },
            { const_cast<LPSTR>(szOID_KEY_USAGE), TRUE,
                { static_cast<DWORD>(encodedUsage.size()), const_cast<BYTE*>(encodedUsage.data()) } },
            { const_cast<LPSTR>(szOID_ENHANCED_KEY_USAGE), FALSE,
                { static_cast<DWORD>(encodedEnhancedUsage.size()), const_cast<BYTE*>(encodedEnhancedUsage.data()) } }
        } };
        CERT_EXTENSIONS certificateExtensions{ static_cast<DWORD>(extensions.size()), extensions.data() };

        CRYPT_KEY_PROV_INFO providerInfo{};
        providerInfo.pwszContainerName = const_cast<LPWSTR>(containerName.c_str());
        providerInfo.pwszProvName = const_cast<LPWSTR>(MS_KEY_STORAGE_PROVIDER);
        providerInfo.dwProvType = 0;
        providerInfo.dwKeySpec = CERT_NCRYPT_KEY_SPEC;

        CRYPT_ALGORITHM_IDENTIFIER signature{};
        signature.pszObjId = const_cast<LPSTR>(szOID_ECDSA_SHA256);
        SYSTEMTIME now{};
        GetSystemTime(&now);
        FILETIME nowFile{}, startFile{};
        CheckWin32(SystemTimeToFileTime(&now, &nowFile), "SystemTimeToFileTime");
        ULARGE_INTEGER ticks{};
        ticks.LowPart = nowFile.dwLowDateTime;
        ticks.HighPart = nowFile.dwHighDateTime;
        constexpr ULONGLONG OneDay = 24ULL * 60 * 60 * 10'000'000;
        ticks.QuadPart = ticks.QuadPart > OneDay ? ticks.QuadPart - OneDay : ticks.QuadPart;
        startFile.dwLowDateTime = ticks.LowPart;
        startFile.dwHighDateTime = ticks.HighPart;
        SYSTEMTIME start{}, end = now;
        CheckWin32(FileTimeToSystemTime(&startFile, &start), "FileTimeToSystemTime");
        end.wYear = static_cast<WORD>(end.wYear + 10);
        FILETIME endFile{};
        if (!SystemTimeToFileTime(&end, &endFile))
        {
            end.wDay = 28;
            CheckWin32(SystemTimeToFileTime(&end, &endFile), "SystemTimeToFileTime(end)");
        }

        CertificateHandle certificate{ CertCreateSelfSignCertificate(
            static_cast<HCRYPTPROV_OR_NCRYPT_KEY_HANDLE>(key.Value), &subject, 0, &providerInfo,
            &signature, &start, &end, &certificateExtensions) };
        if (!certificate.Value) ThrowWin32(GetLastError(), "CertCreateSelfSignCertificate");
        StoreHandle store{ CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, CERT_STORE_CREATE_NEW_FLAG, nullptr) };
        if (!store.Value) ThrowWin32(GetLastError(), "CertOpenStore(memory)");
        CheckWin32(CertAddCertificateContextToStore(store.Value, certificate.Value,
                                                    CERT_STORE_ADD_ALWAYS, nullptr), "CertAddCertificateContextToStore");

        constexpr DWORD ExportFlags = EXPORT_PRIVATE_KEYS | REPORT_NO_PRIVATE_KEY |
            REPORT_NOT_ABLE_TO_EXPORT_PRIVATE_KEY | PKCS12_EXPORT_SILENT;
        CRYPT_DATA_BLOB pfx{};
        const BOOL sized = PFXExportCertStoreEx(store.Value, &pfx, nullptr, nullptr, ExportFlags);
        if (!sized && (GetLastError() != ERROR_MORE_DATA || pfx.cbData == 0))
            ThrowWin32(GetLastError(), "PFXExportCertStoreEx(size)");
        if (pfx.cbData == 0 || pfx.cbData > MaxIdentityBytes)
            throw std::runtime_error("The LAN identity PFX has an invalid size");

        SecureByteVector encoded;
        encoded.Value().resize(pfx.cbData);
        pfx.pbData = reinterpret_cast<BYTE*>(encoded.Value().data());
        CheckWin32(PFXExportCertStoreEx(store.Value, &pfx, nullptr, nullptr, ExportFlags), "PFXExportCertStoreEx");
        encoded.Value().resize(pfx.cbData);
        return encoded.Release();
    }

    std::unique_ptr<LanIdentity> LanIdentityStore::ImportIdentity(std::span<std::byte const> pfx)
    {
        if (pfx.empty() || pfx.size() > MaxIdentityBytes) throw std::invalid_argument("LAN identity PFX size is invalid");
        CRYPT_DATA_BLOB blob{ static_cast<DWORD>(pfx.size()),
            reinterpret_cast<BYTE*>(const_cast<std::byte*>(pfx.data())) };
        StoreHandle store{ PFXImportCertStore(&blob, L"", PKCS12_NO_PERSIST_KEY | PKCS12_ALWAYS_CNG_KSP | PKCS12_IMPORT_SILENT) };
        if (!store.Value) ThrowWin32(GetLastError(), "PFXImportCertStore");
        CertificateHandle certificate{ CertFindCertificateInStore(store.Value,
            X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CERT_FIND_HAS_PRIVATE_KEY, nullptr, nullptr) };
        if (!certificate.Value) ThrowWin32(GetLastError(), "CertFindCertificateInStore(private key)");
        return std::unique_ptr<LanIdentity>(new LanIdentity(store.Release(), certificate.Release()));
    }

    LanIdentity const& LanIdentityStore::GetIdentity()
    {
        std::scoped_lock lock(mutex_);
        if (disposed_) throw std::logic_error("LAN identity store is closed");
        if (identity_) return *identity_;

        SecureByteVector pfx;
        bool generated{};
        if (auto plain = ReadDecryptedFile(identityPath_, MaxIdentityBytes, IdentityEntropy()))
            pfx = SecureByteVector(std::move(*plain));
        else
        {
            pfx = SecureByteVector(CreateIdentityPfx());
            generated = true;
        }

        auto identity = ImportIdentity(pfx.Value());
        if (generated) WriteProtectedFile(identityPath_, pfx.Value(), IdentityEntropy());
        identity_ = std::move(identity);
        return *identity_;
    }

    std::vector<LanTrust> LanIdentityStore::GetPeers(bool controllers)
    {
        std::scoped_lock lock(mutex_);
        if (disposed_) throw std::logic_error("LAN identity store is closed");
        std::vector<LanTrust> peers;
        for (auto const& peer : ReadTrustLocked())
            if (peer.CanControlThisPc == controllers) peers.push_back(peer);
        return peers;
    }

    std::optional<LanTrust> LanIdentityStore::Find(std::wstring_view fingerprint, bool controller)
    {
        std::scoped_lock lock(mutex_);
        if (disposed_) throw std::logic_error("LAN identity store is closed");
        const auto& entries = ReadTrustLocked();
        const auto found = std::ranges::find_if(entries, [&](LanTrust const& entry)
                                                {
                                                    return entry.Fingerprint == fingerprint && entry.CanControlThisPc == controller;
                                                });
        return found == entries.end() ? std::nullopt : std::optional{ *found };
    }

    bool LanIdentityStore::HasCapacityLocked(std::wstring_view fingerprint, bool controller)
    {
        const auto& entries = ReadTrustLocked();
        std::size_t count{};
        for (auto const& entry : entries)
        {
            if (entry.CanControlThisPc != controller) continue;
            if (entry.Fingerprint == fingerprint) return true;
            ++count;
        }
        return count < MaxPeersPerDirection;
    }

    bool LanIdentityStore::HasCapacity(std::wstring_view fingerprint, bool controller)
    {
        std::scoped_lock lock(mutex_);
        if (disposed_) throw std::logic_error("LAN identity store is closed");
        return HasCapacityLocked(fingerprint, controller);
    }

    bool LanIdentityStore::TrySave(LanTrust trust)
    {
        ValidateTrust(trust);
        std::scoped_lock lock(mutex_);
        if (disposed_) throw std::logic_error("LAN identity store is closed");
        const auto& entries = ReadTrustLocked();
        const auto existing = std::ranges::find_if(entries, [&](LanTrust const& entry)
                                                   {
                                                       return entry.Fingerprint == trust.Fingerprint && entry.CanControlThisPc == trust.CanControlThisPc;
                                                   });
        if (existing != entries.end() && *existing == trust) return true;
        if (!HasCapacityLocked(trust.Fingerprint, trust.CanControlThisPc)) return false;
        std::vector<LanTrust> next;
        next.reserve(entries.size() + (existing == entries.end() ? 1 : 0));
        for (auto const& entry : entries)
        {
            if (entry.Fingerprint != trust.Fingerprint || entry.CanControlThisPc != trust.CanControlThisPc)
                next.push_back(entry);
        }
        next.push_back(std::move(trust));
        SaveTrustLocked(std::move(next));
        return true;
    }

    bool LanIdentityStore::Remove(std::wstring_view fingerprint, bool controller)
    {
        std::scoped_lock lock(mutex_);
        if (disposed_) throw std::logic_error("LAN identity store is closed");
        const auto& entries = ReadTrustLocked();
        const auto oldSize = entries.size();
        std::vector<LanTrust> next;
        next.reserve(entries.size());
        for (auto const& entry : entries)
        {
            if (entry.Fingerprint != fingerprint || entry.CanControlThisPc != controller) next.push_back(entry);
        }
        if (next.size() == oldSize) return false;
        SaveTrustLocked(std::move(next));
        return true;
    }

    std::optional<LanTrust> LanIdentityStore::UpdateHostAddress(std::wstring_view fingerprint,
                                                                std::wstring address, std::uint16_t port)
    {
        LanIPv4Address parsed{};
        if (port == 0 || !TryParseLanAddress(address, parsed)) return std::nullopt;
        std::scoped_lock lock(mutex_);
        if (disposed_) throw std::logic_error("LAN identity store is closed");
        const auto& entries = ReadTrustLocked();
        const auto found = std::ranges::find_if(entries, [&](LanTrust const& entry)
                                                {
                                                    return entry.Fingerprint == fingerprint && !entry.CanControlThisPc;
                                                });
        if (found == entries.end()) return std::nullopt;
        auto updated = *found;
        updated.Address = std::move(address);
        updated.Port = port;
        auto next = entries;
        const auto index = static_cast<std::size_t>(found - entries.begin());
        next[index] = updated;
        SaveTrustLocked(std::move(next));
        return updated;
    }

    std::vector<LanTrust>& LanIdentityStore::ReadTrustLocked()
    {
        if (trust_) return *trust_;
        auto decoded = ReadDecryptedFile(trustPath_, MaxTrustBytes, TrustEntropy());
        if (!decoded) return trust_.emplace();
        SecureByteVector plaintext(std::move(*decoded));
        const auto json = winrt::Windows::Data::Json::JsonArray::Parse(
            winrt::to_hstring(ToUtf8(plaintext.Value())));

        std::vector<LanTrust> entries;
        std::array<std::set<std::wstring, std::less<>>, 2> seen;
        for (std::uint32_t index = 0; index < json.Size(); ++index)
        {
            const auto item = json.GetAt(index);
            if (item.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
            const auto object = item.GetObject();
            auto fingerprint = ReadStringProperty(object, L"Fingerprint");
            auto name = ReadStringProperty(object, L"Name");
            auto canControl = ReadBooleanProperty(object, L"CanControlThisPc");
            auto address = ReadStringProperty(object, L"Address");
            auto port = ReadPortProperty(object);
            if (!fingerprint || !name || !canControl || !address || !port || name->empty() || fingerprint->size() != 64)
                continue;
            LanTrust trust{ std::move(*fingerprint), std::move(*name), *canControl, std::move(*address), *port };
            try
            {
                ValidateTrust(trust);
            }
            catch (...)
            {
                continue;
            }
            auto& fingerprints = seen[trust.CanControlThisPc ? 1 : 0];
            if (fingerprints.contains(trust.Fingerprint) || fingerprints.size() >= MaxPeersPerDirection) continue;
            fingerprints.insert(trust.Fingerprint);
            entries.push_back(std::move(trust));
        }
        trust_ = std::move(entries);
        return *trust_;
    }

    void LanIdentityStore::SaveTrustLocked(std::vector<LanTrust> entries)
    {
        using namespace winrt::Windows::Data::Json;
        JsonArray json;
        for (auto const& trust : entries)
        {
            JsonObject item;
            item.Insert(L"Fingerprint", JsonValue::CreateStringValue(winrt::hstring{ trust.Fingerprint }));
            item.Insert(L"Name", JsonValue::CreateStringValue(winrt::hstring{ trust.Name }));
            item.Insert(L"CanControlThisPc", JsonValue::CreateBooleanValue(trust.CanControlThisPc));
            item.Insert(L"Address", JsonValue::CreateStringValue(winrt::hstring{ trust.Address }));
            item.Insert(L"Port", JsonValue::CreateNumberValue(trust.Port));
            json.Append(item);
        }
        const auto serialized = winrt::to_string(json.Stringify());
        const auto serializedBytes = std::as_bytes(std::span{ serialized.data(), serialized.size() });
        WriteProtectedFile(trustPath_, serializedBytes, TrustEntropy());
        trust_ = std::move(entries);
    }
}

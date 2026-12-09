module;
#include <windows.h>
#include <bcrypt.h>

module Osmium.Core.LanMediaOffer;

import std;
import Osmium.Core.LanProtocol;

namespace Osmium::Core
{
    namespace
    {
        constexpr char MediaDomain[] = "Osmium LAN encrypted media v1";

        void CheckBcrypt(NTSTATUS status, char const* operation)
        {
            if (status < 0) throw std::system_error(static_cast<int>(status), std::system_category(), operation);
        }

        class HmacSha256 final
        {
        public:
            explicit HmacSha256(std::span<std::uint8_t const> key)
            {
                try
                {
                    CheckBcrypt(BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_SHA256_ALGORITHM, nullptr,
                                                            BCRYPT_ALG_HANDLE_HMAC_FLAG), "BCryptOpenAlgorithmProvider(HMAC-SHA-256)");
                    ULONG resultSize{};
                    ULONG objectSize{};
                    CheckBcrypt(BCryptGetProperty(algorithm_, BCRYPT_OBJECT_LENGTH,
                                                  reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0),
                                "BCryptGetProperty(HMAC object length)");
                    ULONG hashSize{};
                    CheckBcrypt(BCryptGetProperty(algorithm_, BCRYPT_HASH_LENGTH,
                                                  reinterpret_cast<PUCHAR>(&hashSize), sizeof(hashSize), &resultSize, 0),
                                "BCryptGetProperty(HMAC hash length)");
                    if (hashSize != 32) throw std::runtime_error("Unexpected HMAC-SHA-256 size");
                    object_.resize(objectSize);
                    CheckBcrypt(BCryptCreateHash(algorithm_, &hash_, reinterpret_cast<PUCHAR>(object_.data()),
                                                 static_cast<ULONG>(object_.size()), const_cast<PUCHAR>(key.data()),
                                                 static_cast<ULONG>(key.size()), 0), "BCryptCreateHash(HMAC-SHA-256)");
                }
                catch (...)
                {
                    Reset();
                    throw;
                }
            }

            HmacSha256(HmacSha256 const&) = delete;
            HmacSha256& operator=(HmacSha256 const&) = delete;
            ~HmacSha256()
            {
                Reset();
            }

            std::array<std::uint8_t, 32> Compute(std::span<std::uint8_t const> data)
            {
                if (!data.empty()) CheckBcrypt(BCryptHashData(hash_, const_cast<PUCHAR>(data.data()),
                                                              static_cast<ULONG>(data.size()), 0), "BCryptHashData(HMAC-SHA-256)");
                std::array<std::uint8_t, 32> result{};
                CheckBcrypt(BCryptFinishHash(hash_, result.data(), static_cast<ULONG>(result.size()), 0),
                            "BCryptFinishHash(HMAC-SHA-256)");
                return result;
            }

        private:
            void Reset() noexcept
            {
                if (hash_) BCryptDestroyHash(hash_);
                if (algorithm_) BCryptCloseAlgorithmProvider(algorithm_, 0);
                if (!object_.empty()) SecureZeroMemory(object_.data(), object_.size());
                hash_ = nullptr;
                algorithm_ = nullptr;
            }
            BCRYPT_ALG_HANDLE algorithm_{};
            BCRYPT_HASH_HANDLE hash_{};
            std::vector<std::byte> object_;
        };

        struct VectorWiper final
        {
            std::vector<std::byte>& Value;
            ~VectorWiper()
            {
                if (!Value.empty()) SecureZeroMemory(Value.data(), Value.size());
            }
        };

        std::array<std::uint8_t, 32> CreateAuthTag(std::span<std::uint8_t const, 32> key)
        {
            HmacSha256 hash(key);
            return hash.Compute(std::span<std::uint8_t const>(reinterpret_cast<std::uint8_t const*>(MediaDomain),
                                                              sizeof(MediaDomain) - 1));
        }
    }

    LanMediaOffer::LanMediaOffer(LanMediaOffer&& other) noexcept
        : port_(std::exchange(other.port_, std::uint16_t{})), key_(other.key_), authTag_(other.authTag_)
    {
        SecureZeroMemory(other.key_.data(), other.key_.size());
        SecureZeroMemory(other.authTag_.data(), other.authTag_.size());
    }

    LanMediaOffer& LanMediaOffer::operator=(LanMediaOffer&& other) noexcept
    {
        if (this != &other)
        {
            SecureZeroMemory(key_.data(), key_.size());
            SecureZeroMemory(authTag_.data(), authTag_.size());
            port_ = std::exchange(other.port_, std::uint16_t{});
            key_ = other.key_;
            authTag_ = other.authTag_;
            SecureZeroMemory(other.key_.data(), other.key_.size());
            SecureZeroMemory(other.authTag_.data(), other.authTag_.size());
        }
        return *this;
    }

    LanMediaOffer::~LanMediaOffer()
    {
        SecureZeroMemory(key_.data(), key_.size());
        SecureZeroMemory(authTag_.data(), authTag_.size());
    }

    LanMediaOffer LanMediaOffer::Create(std::uint16_t port)
    {
        if (port == 0) throw std::invalid_argument("LAN media port must be nonzero");
        LanMediaOffer offer;
        offer.port_ = port;
        CheckBcrypt(BCryptGenRandom(nullptr, offer.key_.data(), static_cast<ULONG>(offer.key_.size()),
                                    BCRYPT_USE_SYSTEM_PREFERRED_RNG), "BCryptGenRandom(LAN media)");
        offer.authTag_ = CreateAuthTag(offer.key_);
        return offer;
    }

    LanMediaOffer LanMediaOffer::Decode(std::vector<std::byte> payload)
    {
        VectorWiper payloadWiper{ payload };
        if (payload.size() != Size) throw std::invalid_argument("LAN media offer has an invalid size");
        const auto port = static_cast<std::uint16_t>((std::to_integer<std::uint8_t>(payload[0]) << 8) |
                                                     std::to_integer<std::uint8_t>(payload[1]));
        if (port == 0) throw std::invalid_argument("LAN media offer has an invalid port");

        LanMediaOffer offer;
        offer.port_ = port;
        for (std::size_t index = 0; index < offer.key_.size(); ++index)
            offer.key_[index] = std::to_integer<std::uint8_t>(payload[index + 2]);
        offer.authTag_ = CreateAuthTag(offer.key_);
        return offer;
    }

    void LanMediaOffer::Send(LanChannel& channel, std::stop_token cancellation, LanDeadline deadline) const
    {
        std::array<std::byte, Size> payload{};
        struct PayloadWiper final
        {
            std::array<std::byte, Size>& Value;
            ~PayloadWiper()
            {
                SecureZeroMemory(Value.data(), Value.size());
            }
        } wiper{ payload };
        payload[0] = static_cast<std::byte>(port_ >> 8);
        payload[1] = static_cast<std::byte>(port_ & 0xFF);
        for (std::size_t index = 0; index < key_.size(); ++index)
            payload[index + 2] = static_cast<std::byte>(key_[index]);
        channel.Send(LanMessage::MediaOffer, payload, cancellation, deadline);
    }
}

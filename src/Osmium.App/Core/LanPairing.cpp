module;
#include <windows.h>
#include <bcrypt.h>

module Osmium.Core.LanPairing;

import std;
import Osmium.Core.LanIdentityStore;
import Osmium.Core.LanProtocol;

namespace Osmium::Core
{
    namespace
    {
        void CheckBcrypt(NTSTATUS status, char const* operation)
        {
            if (status < 0) throw std::system_error(static_cast<int>(status), std::system_category(), operation);
        }

        class Sha256 final
        {
        public:
            Sha256()
            {
                CheckBcrypt(BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_SHA256_ALGORITHM, nullptr, 0),
                    "BCryptOpenAlgorithmProvider(SHA-256)");
                ULONG resultSize{};
                ULONG objectSize{};
                CheckBcrypt(BCryptGetProperty(algorithm_, BCRYPT_OBJECT_LENGTH,
                    reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0),
                    "BCryptGetProperty(SHA-256 object length)");
                CheckBcrypt(BCryptGetProperty(algorithm_, BCRYPT_HASH_LENGTH,
                    reinterpret_cast<PUCHAR>(&hashSize_), sizeof(hashSize_), &resultSize, 0),
                    "BCryptGetProperty(SHA-256 hash length)");
                if (hashSize_ != 32) throw std::runtime_error("Unexpected SHA-256 hash length");
                object_.resize(objectSize);
                CheckBcrypt(BCryptCreateHash(algorithm_, &hash_, reinterpret_cast<PUCHAR>(object_.data()),
                    static_cast<ULONG>(object_.size()), nullptr, 0, 0), "BCryptCreateHash(SHA-256)");
            }

            Sha256(Sha256 const&) = delete;
            Sha256& operator=(Sha256 const&) = delete;
            ~Sha256()
            {
                if (hash_) BCryptDestroyHash(hash_);
                if (algorithm_) BCryptCloseAlgorithmProvider(algorithm_, 0);
                if (!object_.empty()) SecureZeroMemory(object_.data(), object_.size());
            }

            void Append(std::span<std::uint8_t const> data)
            {
                if (!data.empty()) CheckBcrypt(BCryptHashData(hash_,
                    const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0), "BCryptHashData(SHA-256)");
            }

            std::array<std::uint8_t, 32> Finish()
            {
                std::array<std::uint8_t, 32> result{};
                CheckBcrypt(BCryptFinishHash(hash_, result.data(), static_cast<ULONG>(result.size()), 0),
                    "BCryptFinishHash(SHA-256)");
                return result;
            }

        private:
            BCRYPT_ALG_HANDLE algorithm_{};
            BCRYPT_HASH_HANDLE hash_{};
            ULONG hashSize_{};
            std::vector<std::byte> object_;
        };

        template<std::size_t Size>
        struct ArrayWiper final
        {
            std::array<std::uint8_t, Size>& Value;
            ~ArrayWiper() { SecureZeroMemory(Value.data(), Value.size()); }
        };

        struct VectorWiper final
        {
            std::vector<std::byte>& Value;
            ~VectorWiper() { if (!Value.empty()) SecureZeroMemory(Value.data(), Value.size()); }
        };

        std::array<std::uint8_t, 32> DecodeFingerprint(std::wstring_view fingerprint)
        {
            if (fingerprint.size() != 64) throw std::invalid_argument("LAN fingerprint length is invalid");
            const auto digit = [](wchar_t value) -> int
            {
                if (value >= L'0' && value <= L'9') return static_cast<int>(value - L'0');
                if (value >= L'A' && value <= L'F') return static_cast<int>(value - L'A') + 10;
                if (value >= L'a' && value <= L'f') return static_cast<int>(value - L'a') + 10;
                return -1;
            };
            std::array<std::uint8_t, 32> result{};
            for (std::size_t i = 0; i < result.size(); ++i)
            {
                const int high = digit(fingerprint[i * 2]);
                const int low = digit(fingerprint[i * 2 + 1]);
                if (high < 0 || low < 0) throw std::invalid_argument("LAN fingerprint is not hexadecimal");
                result[i] = static_cast<std::uint8_t>((high << 4) | low);
            }
            return result;
        }

        std::array<std::uint8_t, 32> Commit(bool host, std::span<std::uint8_t const> controller,
            std::span<std::uint8_t const> controlled, std::span<std::uint8_t const> nonce)
        {
            constexpr char HostText[] = "Osmium LAN host commitment v1";
            constexpr char ControllerText[] = "Osmium LAN controller commitment v1";
            const auto domain = host
                ? std::span<std::uint8_t const>(reinterpret_cast<std::uint8_t const*>(HostText), sizeof(HostText) - 1)
                : std::span<std::uint8_t const>(reinterpret_cast<std::uint8_t const*>(ControllerText), sizeof(ControllerText) - 1);
            Sha256 hash;
            hash.Append(domain);
            hash.Append(controller);
            hash.Append(controlled);
            hash.Append(nonce);
            return hash.Finish();
        }

        bool FixedTimeEqual(std::span<std::uint8_t const> left, std::span<std::uint8_t const> right) noexcept
        {
            if (left.size() != right.size()) return false;
            std::uint8_t difference{};
            for (std::size_t i = 0; i < left.size(); ++i) difference |= left[i] ^ right[i];
            return difference == 0;
        }

        std::array<std::uint8_t, 32> ToArray32(std::span<std::byte const> input)
        {
            if (input.size() != 32) throw std::invalid_argument("LAN commitment length is invalid");
            std::array<std::uint8_t, 32> output{};
            for (std::size_t i = 0; i < output.size(); ++i) output[i] = std::to_integer<std::uint8_t>(input[i]);
            return output;
        }
    }

    std::wstring ExchangeLanPairingCode(LanChannel& channel, LanIdentity const& identity,
        bool host, std::stop_token cancellation, LanDeadline deadline)
    {
        auto ownFingerprint = identity.Fingerprint();
        auto peerFingerprint = channel.PeerFingerprint();
        if (ownFingerprint == peerFingerprint) throw std::invalid_argument("Cannot pair a device with itself");
        auto controller = DecodeFingerprint(host ? peerFingerprint : ownFingerprint);
        auto controlled = DecodeFingerprint(host ? ownFingerprint : peerFingerprint);
        ArrayWiper controllerWiper{controller};
        ArrayWiper controlledWiper{controlled};

        std::array<std::uint8_t, 32> nonce{};
        ArrayWiper nonceWiper{nonce};
        CheckBcrypt(BCryptGenRandom(nullptr, nonce.data(), static_cast<ULONG>(nonce.size()),
            BCRYPT_USE_SYSTEM_PREFERRED_RNG), "BCryptGenRandom(LAN pairing)");
        auto commitment = Commit(host, controller, controlled, nonce);
        ArrayWiper commitmentWiper{commitment};
        channel.Send(LanMessage::Commitment, std::as_bytes(std::span{commitment}), cancellation, deadline);

        auto peerCommitmentBytes = channel.Expect(LanMessage::Commitment, 32, cancellation, deadline);
        VectorWiper peerCommitmentWiper{peerCommitmentBytes};
        auto peerCommitment = ToArray32(peerCommitmentBytes);
        ArrayWiper peerCommitmentArrayWiper{peerCommitment};
        channel.Send(LanMessage::Reveal, std::as_bytes(std::span{nonce}), cancellation, deadline);

        auto peerNonceBytes = channel.Expect(LanMessage::Reveal, 32, cancellation, deadline);
        VectorWiper peerNonceWiper{peerNonceBytes};
        auto peerNonce = ToArray32(peerNonceBytes);
        ArrayWiper peerNonceArrayWiper{peerNonce};
        auto expected = Commit(!host, controller, controlled, peerNonce);
        ArrayWiper expectedWiper{expected};
        if (!FixedTimeEqual(expected, peerCommitment)) throw std::invalid_argument("LAN pairing commitment mismatch");

        constexpr char VerificationText[] = "Osmium LAN pairing verification v1";
        Sha256 hash;
        hash.Append(std::span<std::uint8_t const>(reinterpret_cast<std::uint8_t const*>(VerificationText), sizeof(VerificationText) - 1));
        hash.Append(controller);
        hash.Append(controlled);
        hash.Append(host ? std::span<std::uint8_t const>(peerNonce) : std::span<std::uint8_t const>(nonce));
        hash.Append(host ? std::span<std::uint8_t const>(nonce) : std::span<std::uint8_t const>(peerNonce));
        auto digest = hash.Finish();
        ArrayWiper digestWiper{digest};

        std::uint64_t value{};
        for (std::size_t i = 0; i < sizeof(value); ++i) value = (value << 8) | digest[i];
        auto digits = std::format(L"{:08}", value % 100'000'000ULL);
        digits.insert(4, L" ");
        return digits;
    }
}

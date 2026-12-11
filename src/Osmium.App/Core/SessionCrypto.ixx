export module Osmium.Core.SessionCrypto;

import std;

export namespace Osmium::Core
{
    class EcdhKeyPair final
    {
    public:
        EcdhKeyPair();
        ~EcdhKeyPair();
        EcdhKeyPair(EcdhKeyPair const&) = delete;
        EcdhKeyPair& operator=(EcdhKeyPair const&) = delete;
        EcdhKeyPair(EcdhKeyPair&&) noexcept;
        EcdhKeyPair& operator=(EcdhKeyPair&&) noexcept;

        std::vector<std::uint8_t> PublicKeySubjectPublicKeyInfo() const;
        std::vector<std::uint8_t> DeriveSessionKey(std::span<std::uint8_t const> peerPublicKey,
            std::span<std::uint8_t const> sessionToken) const;

    private:
        void* algorithm_{};
        void* key_{};
    };

    std::array<std::uint8_t, 32> ComputeAccessAuthTag(std::wstring_view accessCode,
        std::span<std::uint8_t const> sessionToken, std::span<std::uint8_t const> challengeNonce,
        std::span<std::uint8_t const> clientPublicKey, std::span<std::uint8_t const> hostPublicKey);
    std::array<std::uint8_t, 32> BindSignalingAuthTag(std::span<std::uint8_t const> sessionKey,
        std::span<std::uint8_t const> authTag);
    std::string Base64Encode(std::span<std::uint8_t const> bytes);
    std::string Base64UrlEncode(std::span<std::uint8_t const> bytes);
    std::vector<std::uint8_t> Base64UrlDecode(std::string_view text);
}

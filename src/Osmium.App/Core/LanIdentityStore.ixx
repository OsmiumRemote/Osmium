export module Osmium.Core.LanIdentityStore;

import std;

export namespace Osmium::Core
{
    struct LanTrust final
    {
        std::wstring Fingerprint;
        std::wstring Name;
        bool CanControlThisPc{};
        std::wstring Address;
        std::uint16_t Port{};
        bool operator==(LanTrust const&) const = default;
    };

    class LanIdentity final
    {
    public:
        LanIdentity(LanIdentity const&) = delete;
        LanIdentity& operator=(LanIdentity const&) = delete;
        ~LanIdentity();

        void const* CertificateContext() const noexcept
        {
            return certificate_;
        }
        std::wstring Fingerprint() const;

    private:
        LanIdentity(void* store, void const* certificate) noexcept : store_(store), certificate_(certificate)
        {
        }
        friend class LanIdentityStore;

        void* store_{};
        void const* certificate_{};
    };

    class LanIdentityStore final
    {
    public:
        static constexpr std::size_t MaxPeersPerDirection = 32;

        explicit LanIdentityStore(std::filesystem::path dataDirectory);
        ~LanIdentityStore();
        LanIdentityStore(LanIdentityStore const&) = delete;
        LanIdentityStore& operator=(LanIdentityStore const&) = delete;

        // The store owns this certificate; keep the store alive until all TLS users finish.
        LanIdentity const& GetIdentity();
        std::vector<LanTrust> GetPeers(bool controllers);
        std::optional<LanTrust> Find(std::wstring_view fingerprint, bool controller);
        bool HasCapacity(std::wstring_view fingerprint, bool controller);
        bool TrySave(LanTrust trust);
        bool Remove(std::wstring_view fingerprint, bool controller);
        std::optional<LanTrust> UpdateHostAddress(std::wstring_view fingerprint,
                                                  std::wstring address, std::uint16_t port);

    private:
        static std::vector<std::byte> CreateIdentityPfx();
        static std::unique_ptr<LanIdentity> ImportIdentity(std::span<std::byte const> pfx);
        std::vector<LanTrust>& ReadTrustLocked();
        void SaveTrustLocked(std::vector<LanTrust> entries);
        bool HasCapacityLocked(std::wstring_view fingerprint, bool controller);

        std::filesystem::path identityPath_;
        std::filesystem::path trustPath_;
        std::mutex mutex_;
        std::unique_ptr<LanIdentity> identity_;
        std::optional<std::vector<LanTrust>> trust_;
        bool disposed_{};
    };
}

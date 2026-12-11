export module Osmium.Core.ShellCredentialStore;

import std;

export namespace Osmium::Core
{
    struct ShellCredential
    {
        std::wstring username;
        std::wstring secret;
        std::wstring privateKey;
        std::wstring hostKey;
    };

    class ShellCredentialStore final
    {
    public:
        explicit ShellCredentialStore(std::filesystem::path const& localAppData);
        static std::wstring DeviceId(std::wstring_view input);
        std::vector<std::wstring> ListDevices() const;
        std::vector<std::uint8_t> Read(std::wstring_view deviceId) const;
        void Write(std::wstring_view deviceId, std::vector<std::uint8_t> const& envelope) const;
        void Delete(std::wstring_view deviceId) const;
        std::vector<std::uint8_t> Encrypt(std::wstring_view deviceId, std::wstring_view passphrase,
            ShellCredential const& credential) const;
        ShellCredential Decrypt(std::wstring_view deviceId, std::wstring_view passphrase,
            std::vector<std::uint8_t> const& envelope) const;

    private:
        std::filesystem::path FileFor(std::wstring_view deviceId) const;
        std::filesystem::path directory_;
    };
}

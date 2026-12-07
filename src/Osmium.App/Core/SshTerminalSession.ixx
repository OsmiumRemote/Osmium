export module Osmium.Core.SshTerminalSession;

import std;

export namespace Osmium::Core
{
    class SshTerminalSession final
    {
    public:
        using OutputHandler = std::function<void(std::span<std::byte const>)>;
        using HostKeyApproval = std::function<bool(std::wstring_view, std::stop_token)>;

        SshTerminalSession();
        ~SshTerminalSession();
        SshTerminalSession(SshTerminalSession const&) = delete;
        SshTerminalSession& operator=(SshTerminalSession const&) = delete;

        bool Connect(std::uint16_t localPort, std::wstring_view username, std::wstring_view password,
            std::wstring_view privateKeyPem, std::wstring_view privateKeyPassphrase,
            std::wstring_view trustedHostFingerprint, OutputHandler output, HostKeyApproval approveHostKey,
            std::stop_token cancellation = {});
        bool Write(std::span<std::byte const> bytes);
        void Resize(std::uint32_t columns, std::uint32_t rows);
        void Stop() noexcept;
        bool IsConnected() const noexcept;
        std::wstring LastError() const;
        std::wstring HostFingerprint() const;

    private:
        struct Impl;
        void Run(std::stop_token stopToken);
        std::unique_ptr<Impl> impl_;
    };
}

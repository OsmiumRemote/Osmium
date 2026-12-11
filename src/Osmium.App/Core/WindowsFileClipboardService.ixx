export module Osmium.Core.WindowsFileClipboardService;

import std;
import Osmium.Core.AuxTransferChannel;

export namespace Osmium::Core
{
    class WindowsFileClipboardService final
    {
    public:
        WindowsFileClipboardService(std::weak_ptr<AuxTransferChannel> channel, bool isController, bool outgoingAllowed = true);
        ~WindowsFileClipboardService();
        WindowsFileClipboardService(WindowsFileClipboardService const&) = delete;
        WindowsFileClipboardService& operator=(WindowsFileClipboardService const&) = delete;

        void SetSessionWindowHandle(std::uintptr_t window);
        void RememberClipboardOnDeactivation();
        void RememberClipboardWrite(std::uint32_t sequence);
        std::optional<std::uint32_t> IncomingClipboardSequence();
        bool IsExpectedRequest(std::uint32_t requestId);
        bool PublishSelection();
        bool HandleMessage(std::span<std::byte const> message, std::optional<std::uint32_t> expectedSequence);
        bool ReceiveFiles(std::span<std::filesystem::path const> roots, std::uint32_t requestId, std::optional<std::uint32_t> expectedSequence, std::uint32_t* writtenSequence = nullptr);
        void Stop() noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}

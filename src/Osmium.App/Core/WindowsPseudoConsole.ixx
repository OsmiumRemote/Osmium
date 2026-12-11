export module Osmium.Core.WindowsPseudoConsole;

import std;

export namespace Osmium::Core
{
    class WindowsPseudoConsole final
    {
    public:
        static bool CanStart() noexcept;
        static bool IsInteractiveDesktop() noexcept;
        static std::unique_ptr<WindowsPseudoConsole> Open();

        ~WindowsPseudoConsole();
        WindowsPseudoConsole(WindowsPseudoConsole const&) = delete;
        WindowsPseudoConsole& operator=(WindowsPseudoConsole const&) = delete;

        std::size_t Read(std::span<std::byte> buffer) noexcept;
        bool Write(std::span<std::byte const> buffer) noexcept;
        bool Resize(std::uint16_t columns, std::uint16_t rows) noexcept;
        void Stop() noexcept;

    private:
        struct Impl;
        explicit WindowsPseudoConsole(std::unique_ptr<Impl> impl) noexcept;
        std::unique_ptr<Impl> impl_;
    };
}

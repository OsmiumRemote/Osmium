export module Osmium.Updater.InstalledService;

import std;

export namespace Osmium::Updater
{
    class InstalledServiceController final
    {
    public:
        static std::unique_ptr<InstalledServiceController> Open(std::filesystem::path const& installRoot);
        ~InstalledServiceController();
        InstalledServiceController(InstalledServiceController const&) = delete;
        InstalledServiceController& operator=(InstalledServiceController const&) = delete;

        void WaitForIdle(std::function<void()> const& onWaiting = {});
        void Stop(std::function<void()> const& onWaiting = {});
        void Restore();

    private:
        explicit InstalledServiceController(void* service) noexcept;
        std::uint32_t State() const;
        void WaitForState(std::uint32_t state);
        void* service_{};
        bool restart_{};
    };
}

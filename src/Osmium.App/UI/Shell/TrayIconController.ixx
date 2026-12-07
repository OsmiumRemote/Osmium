export module Osmium.UI.Shell.TrayIconController;

import std;

export namespace Osmium::UI::Shell
{
    struct TrayActions final
    {
        std::function<void()> OpenWindow;
        std::function<void(bool)> SetAutoStart;
        std::function<bool()> GetAutoStart;
        std::function<void()> Disconnect;
        std::function<void()> Exit;
    };

    class TrayIconController final
    {
    public:
        TrayIconController(std::filesystem::path const& iconPath, TrayActions actions);
        ~TrayIconController();
        TrayIconController(TrayIconController const&) = delete;
        TrayIconController& operator=(TrayIconController const&) = delete;
        void Show();
        void Remove() noexcept;
        void SetTooltip(std::wstring_view text);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}

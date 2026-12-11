export module Osmium.UI.Xaml.WindowExBase;

import winrt.WinUI3Package;

export template<typename Derived>
class WindowExBase
{
protected:
    void InitializeWindowExBase()
    {
        auto* derived = static_cast<Derived*>(this);
        auto projected = static_cast<typename Derived::class_type>(*derived);
        const auto window = projected.template as<winrt::WinUI3Package::WindowEx>();

        // WindowEx owns the native XAML Window; initialize its wrapper properties after XAML construction.
        // WindowEx 是 WinUI 窗口外壳；先完成 XAML 初始化，再设置其边框和标题栏行为。
        window.HasBorder(true);
        window.HasTitleBar(true);
    }
};

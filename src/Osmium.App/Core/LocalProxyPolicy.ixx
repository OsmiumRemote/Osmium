export module Osmium.Core.LocalProxyPolicy;

import std;
import winrt.Windows.Foundation;

export namespace Osmium::Core
{
    class LocalProxyPolicy final
    {
    public:
        static void Bypass(bool enabled) noexcept;
        static bool Bypass() noexcept;
        static bool IsBypassed(winrt::Windows::Foundation::Uri const& destination) noexcept;
        static winrt::Windows::Foundation::Uri GetProxy(winrt::Windows::Foundation::Uri const& destination);
    };
}

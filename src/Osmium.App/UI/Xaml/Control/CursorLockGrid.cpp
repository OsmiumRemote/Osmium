#include "XamlWorkaround.h"
#include "UI/Xaml/Control/CursorLockGrid.h"
#if __has_include("UI/Xaml/Control/CursorLockGrid.g.cpp")
#include "UI/Xaml/Control/CursorLockGrid.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using Windows::Foundation::IInspectable;

    CursorLockGrid::CursorLockGrid() = default;

    Microsoft::UI::Input::InputCursor CursorLockGrid::CustomCursor()
    {
        return ProtectedCursor();
    }

    void CursorLockGrid::CustomCursor(Microsoft::UI::Input::InputCursor const& value)
    {
        ProtectedCursor(value);
    }
}

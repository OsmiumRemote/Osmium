#include "Controls/CursorLockGrid.h"
#if __has_include("Controls/CursorLockGrid.g.cpp")
#include "Controls/CursorLockGrid.g.cpp"
#endif

namespace winrt::Osmium::App::Controls::implementation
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

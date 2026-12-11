#include "XamlWorkaround.h"
#include "ViewModels/PageActionViewModel.h"
#if __has_include("ViewModels/PageActionViewModel.g.cpp")
#include "ViewModels/PageActionViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Windows::Foundation;
    using namespace Microsoft::UI::Xaml::Controls;

    void PageActionViewModel::RequestAction(IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        if (auto button = sender.try_as<Button>())
        {
            const auto action = unbox_value_or<hstring>(button.Tag(), L"");
            RequestNamedAction(action);
        }
    }

    void PageActionViewModel::RequestNamedAction(hstring const& action)
    {
        if (!action.empty()) m_actionRequested(*this, box_value(action));
    }

    event_token PageActionViewModel::ActionRequested(EventHandler<IInspectable> const& handler)
    {
        return m_actionRequested.add(handler);
    }

    void PageActionViewModel::ActionRequested(event_token const& token) noexcept
    {
        m_actionRequested.remove(token);
    }
}

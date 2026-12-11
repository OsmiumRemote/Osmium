#include "XamlWorkaround.h"
#include "AppResources.xaml.h"
#if __has_include("Styles/AppResources.g.cpp")
#include "Styles/AppResources.g.cpp"
#endif

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;

namespace winrt::Osmium::Styles::implementation
{
}

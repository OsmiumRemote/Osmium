#pragma once

#include "Styles/AppResources.g.h"

namespace winrt::Osmium::Styles::implementation
{
    struct AppResources : AppResourcesT<AppResources>
    {
    };
}

namespace winrt::Osmium::Styles::factory_implementation
{
    struct AppResources : AppResourcesT<AppResources, implementation::AppResources>
    {
    };
}

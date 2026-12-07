export module Osmium.Core.ServiceHostRuntime;

import std;

export namespace Osmium::Core
{
    int RunServiceHost(std::filesystem::path const& dataDirectory);
}

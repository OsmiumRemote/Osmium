export module Osmium.Core.StartupService;

import std;

export namespace Osmium::Core
{
    bool IsAutoStartEnabled() noexcept;
    bool SetAutoStartEnabled(bool enabled) noexcept;
    void SyncExecutablePathIfEnabled() noexcept;
}

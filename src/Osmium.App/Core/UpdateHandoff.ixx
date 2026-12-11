export module Osmium.Update.Handoff;

import std;
import Osmium.Update.Models;

export namespace Osmium::Update
{
    constexpr std::size_t EnvelopeLimit = 32 * 1024;
    std::filesystem::path PendingPath(std::filesystem::path const& state);
    std::filesystem::path LockPath(std::filesystem::path const& state);
    std::filesystem::path PackageDirectory(std::filesystem::path const& state, WindowsRelease const& release);
    std::optional<PendingUpdate> ReadPendingUpdate(std::filesystem::path const& state);
    void SavePendingUpdate(std::filesystem::path const& state, PendingUpdate const& update);
}

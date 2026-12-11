export module Osmium.Update.WindowsLocation;

import std;

export namespace Osmium::Update
{
    std::filesystem::path InstallLock(std::filesystem::path const& root);
    bool IsInstalling(std::filesystem::path const& root) noexcept;
    bool IsProtectedInstall(std::filesystem::path const& root) noexcept;
    bool OwnsSystemService(std::filesystem::path const& root) noexcept;
}

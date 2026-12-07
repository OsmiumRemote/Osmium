export module Osmium.Update.PathPolicy;

import std;

export namespace Osmium::Update
{
    bool IsManagedPath(std::wstring_view path) noexcept;
    void RequirePlainPath(std::filesystem::path const& path);
    std::filesystem::path FilePath(std::filesystem::path const& root, std::wstring_view relative);
    std::filesystem::path StateDirectory(std::filesystem::path const& installDirectory);
}

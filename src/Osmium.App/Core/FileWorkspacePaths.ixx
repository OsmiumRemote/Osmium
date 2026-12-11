export module Osmium.Core.FileWorkspacePaths;

import std;

export namespace Osmium::Core
{
    struct WorkspaceEntry final
    {
        std::wstring Name;
        bool Directory{};
        std::int64_t Size{};
        std::int64_t Modified{};
    };

    class FileWorkspaceException final : public std::runtime_error
    {
    public:
        explicit FileWorkspaceException(std::string code) : std::runtime_error(code), Code(std::move(code)) { }
        std::string Code;
    };

    bool IsPortableWorkspaceName(std::wstring_view name) noexcept;
    std::vector<std::wstring> SplitWorkspacePath(std::wstring_view path, bool allowEmpty = false);
    std::filesystem::path ResolveWorkspacePath(std::filesystem::path const& root, std::wstring_view relative,
        bool file = false, bool createDirectories = false);
    std::vector<WorkspaceEntry> ReadWorkspaceDirectory(std::filesystem::path const& path);
}

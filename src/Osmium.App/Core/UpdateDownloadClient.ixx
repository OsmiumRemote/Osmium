export module Osmium.Update.UpdateDownloadClient;

import std;
import Osmium.Update.Models;

export namespace Osmium::Update
{
    constexpr std::size_t UpdateEnvelopeLimit = 32 * 1024;
    std::optional<UpdateEnvelope> CheckForWindowsUpdate(std::wstring_view origin,
        std::wstring_view architecture, std::wstring_view installedVersion);
    std::vector<std::byte> DownloadVerifiedArtifact(UpdateDownload const& artifact);
    std::vector<std::byte> GetVerifiedUpdateBlock(std::filesystem::path const& workspace,
        WindowsRelease const& release, UpdateBlock const& block);
    void SeedUpdateBlockCache(std::filesystem::path const& workspace, std::filesystem::path const& existingFile,
        std::set<std::wstring, std::less<>>& neededHashes);
    void AssembleVerifiedUpdateFile(std::filesystem::path const& workspace, WindowsRelease const& release,
        UpdateFile const& file, std::filesystem::path const& output);
    UpdateIndex PrepareVerifiedUpdateFiles(std::filesystem::path const& installedRoot,
        std::filesystem::path const& workspaceRoot, WindowsRelease const& release,
        UpdateProgressHandler const& progress = {});
    UpdateIndex PrepareVerifiedUpdateIndex(WindowsRelease const& release, std::filesystem::path const& workspace);
    void ExtractVerifiedUpdateArchive(std::filesystem::path const& workspace, WindowsRelease const& release,
        std::span<UpdateFile const> files);
    bool MatchesUpdateFile(std::filesystem::path const& path, std::int64_t expectedSize,
        std::wstring_view expectedSha256) noexcept;
    std::vector<UpdateFile> FindInvalidUpdateFiles(std::filesystem::path const& root,
        std::span<UpdateFile const> files, UpdateProgressHandler const& progress = {});
    std::vector<UpdateFile> StageVerifiedLocalFiles(std::filesystem::path const& installedRoot,
        std::filesystem::path const& workspaceRoot, std::span<UpdateFile const> files);
}

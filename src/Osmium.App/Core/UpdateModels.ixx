export module Osmium.Update.Models;

import std;

export namespace Osmium::Update
{
    enum class UpdateStage { Downloading, Verifying, Repairing, Installing, Waiting };
    struct UpdateProgress final { UpdateStage Stage{}; std::int64_t Current{}, Total{}; };
    using UpdateProgressHandler = std::function<void(UpdateProgress const&)>;

    struct UpdateEnvelope final { std::wstring KeyId, Payload, Signature; };
    struct UpdateDownload final { std::vector<std::wstring> Urls; std::wstring Sha256; std::int64_t Size{}; };
    struct UpdateBlock final { std::wstring Sha256; int Size{}; std::wstring StoredSha256; int StoredSize{}; std::wstring Codec; };
    struct UpdateFile final { std::wstring Path; std::int64_t Size{}; std::wstring Sha256; std::vector<UpdateBlock> Blocks; };
    struct UpdateIndex final { int Format{}; std::vector<UpdateFile> Files; };
    struct WindowsRelease final
    {
        int Format{};
        std::wstring Product, Arch, Version;
        std::int64_t Sequence{};
        std::wstring Build;
        std::int64_t Issued{}, Expires{};
        UpdateDownload Index, Archive;
        std::vector<std::wstring> Blocks;
    };
    struct PendingUpdate final { std::wstring Origin; UpdateEnvelope Envelope; };
}

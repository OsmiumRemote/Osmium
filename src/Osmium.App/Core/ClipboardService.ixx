export module Osmium.Core.ClipboardService;

import std;

export namespace Osmium::Core
{
    class ClipboardService final
    {
    public:
        static std::uint32_t SequenceNumber() noexcept;
        static std::optional<std::wstring> ReadText() noexcept;
        static bool WriteText(std::wstring_view text, std::uint32_t* writtenSequence = nullptr) noexcept;
        static bool WriteText(std::wstring_view text, std::optional<std::uint32_t> expectedSequence,
                              std::uint32_t* writtenSequence) noexcept;
        static bool HasDropFiles() noexcept;
        static bool HasDibImage() noexcept;
        static std::optional<std::vector<std::filesystem::path>> ReadDropFiles(std::uint32_t* sequence = nullptr) noexcept;
        static std::optional<std::vector<std::uint8_t>> ReadDib(std::size_t maxBytes) noexcept;
        static std::optional<std::vector<std::uint8_t>> ConvertPngToDib(
            std::span<std::uint8_t const> pngBytes, std::size_t maxBytes) noexcept;
        static std::optional<std::vector<std::uint8_t>> ConvertDibToPng(
            std::span<std::uint8_t const> dibBytes) noexcept;
        static bool WriteDropFiles(std::span<std::filesystem::path const> paths,
                                   std::optional<std::uint32_t> expectedSequence = std::nullopt, std::uint32_t* writtenSequence = nullptr) noexcept;
        static std::optional<std::uint32_t> SetFileOffer(std::uint32_t expectedSequence) noexcept;
        static bool IsCurrentFileOffer(std::uint32_t sequence) noexcept;
        static void ClearFileOffer(std::uint32_t sequence, std::uint32_t* writtenSequence = nullptr) noexcept;
        static bool WriteDib(std::span<std::uint8_t const> dibBytes, std::uint32_t* writtenSequence = nullptr) noexcept;
        static bool WriteDib(std::span<std::uint8_t const> dibBytes, std::optional<std::uint32_t> expectedSequence,
                             std::uint32_t* writtenSequence) noexcept;
        static std::filesystem::path StagingRootDirectory();
        static bool IsInsideStagingDirectory(std::filesystem::path const& path) noexcept;
        static void CleanupOldStagingDirectories(std::chrono::hours maxAge) noexcept;
    };
}

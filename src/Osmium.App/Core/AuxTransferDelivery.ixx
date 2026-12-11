export module Osmium.Core.AuxTransferDelivery;

import std;
import Osmium.Core.AuxTransferTypes;

export namespace Osmium::Core
{
    struct AuxTransferDeliveryResult final
    {
        std::optional<std::wstring> ClipboardText;
        bool ClipboardImageWritten{};
        std::optional<std::uint32_t> ClipboardSequence;
        std::vector<std::filesystem::path> ReceivedFiles;
        std::optional<std::filesystem::path> StoredPayload;
    };

    std::filesystem::path DefaultReceivedFilesDirectory();
    AuxTransferDeliveryResult DeliverAuxTransfer(AuxTransferType type, std::filesystem::path const& payload,
                                                 std::filesystem::path const& receivedRoot, std::int64_t maxClipboardBytes = 64 * 1024 * 1024,
                                                 std::optional<std::uint32_t> expectedClipboardSequence = std::nullopt);
}

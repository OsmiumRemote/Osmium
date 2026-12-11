module;
#include <windows.h>
#include <shlobj.h>
#include <objbase.h>
#include <zlib.h>

#undef GetObject

module Osmium.Core.AuxTransferDelivery;

import std;
import winrt_base;
import winrt.Windows.Data.Json;
import Osmium.Core.AuxTransferTypes;
import Osmium.Core.FileWorkspacePaths;
import Osmium.Core.FileWorkspaceStorage;
import Osmium.Core.ClipboardService;

namespace Osmium::Core
{
    namespace
    {
        struct BatchItem final
        {
            std::wstring Relative; std::uint64_t Size{}; bool Directory{};
        };

        bool IsSafeDirectory(std::filesystem::path const& path) noexcept
        {
            const DWORD attributes = GetFileAttributesW(path.c_str());
            return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
                (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) == 0;
        }

        std::wstring DecodeUtf8(std::span<std::byte const> bytes)
        {
            if (bytes.empty()) return {};
            const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                                   reinterpret_cast<char const*>(bytes.data()), static_cast<int>(bytes.size()), nullptr, 0);
            if (length <= 0) throw FileWorkspaceException("manifest");
            std::wstring result(static_cast<std::size_t>(length), L'\0');
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<char const*>(bytes.data()),
                                     static_cast<int>(bytes.size()), result.data(), length)) throw FileWorkspaceException("manifest");
            return result;
        }

        std::uint64_t ReadManifestInteger(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* key)
        {
            if (!object.HasKey(key)) throw FileWorkspaceException("manifest");
            const auto value = object.GetNamedValue(key);
            if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Number) throw FileWorkspaceException("manifest");
            const double number = value.GetNumber();
            if (!std::isfinite(number) || number < 0 || number > 9007199254740991.0 || std::floor(number) != number)
                throw FileWorkspaceException("manifest");
            return static_cast<std::uint64_t>(number);
        }

        std::filesystem::path UniqueStagingPath(std::filesystem::path const& parent)
        {
            GUID id{};
            if (FAILED(CoCreateGuid(&id))) throw FileWorkspaceException("io");
            wchar_t name[48]{};
            if (!StringFromGUID2(id, name, static_cast<int>(std::size(name)))) throw FileWorkspaceException("io");
            return parent / (std::wstring(L".osmium-incoming-") + name + L".part");
        }

        AuxTransferDeliveryResult DeliverFileBatch(std::filesystem::path const& payload,
                                                   std::filesystem::path const& receivedRoot)
        {
            std::ifstream input(payload, std::ios::binary);
            if (!input) throw FileWorkspaceException("source");
            std::array<unsigned char, 4> sizeBytes{};
            input.read(reinterpret_cast<char*>(sizeBytes.data()), 4);
            if (input.gcount() != 4) throw FileWorkspaceException("manifest");
            const std::uint32_t manifestSize = static_cast<std::uint32_t>(sizeBytes[0]) |
                (static_cast<std::uint32_t>(sizeBytes[1]) << 8) | (static_cast<std::uint32_t>(sizeBytes[2]) << 16) |
                (static_cast<std::uint32_t>(sizeBytes[3]) << 24);
            if (manifestSize == 0 || manifestSize > 4 * 1024 * 1024) throw FileWorkspaceException("manifest");
            std::string manifestBytes(manifestSize, '\0');
            input.read(manifestBytes.data(), static_cast<std::streamsize>(manifestBytes.size()));
            if (input.gcount() != static_cast<std::streamsize>(manifestBytes.size())) throw FileWorkspaceException("manifest");
            const auto manifest = winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(manifestBytes));
            if (!manifest.HasKey(L"roots") || !manifest.HasKey(L"items")) throw FileWorkspaceException("manifest");
            const auto rootValues = manifest.GetNamedArray(L"roots");
            const auto itemValues = manifest.GetNamedArray(L"items");
            if (rootValues.Size() == 0 || rootValues.Size() > 4096 || itemValues.Size() == 0 || itemValues.Size() > 100000)
                throw FileWorkspaceException("manifest");
            std::filesystem::create_directories(receivedRoot);
            if (!IsSafeDirectory(receivedRoot)) throw FileWorkspaceException("target");

            std::unordered_map<std::wstring, std::filesystem::path> rootPaths;
            std::unordered_set<std::wstring> foldedRoots;
            for (auto const& value : rootValues)
            {
                if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::String) throw FileWorkspaceException("manifest");
                const std::wstring rootName(value.GetString());
                if (!IsPortableWorkspaceName(rootName)) throw FileWorkspaceException("manifest");
                auto folded = rootName;
                std::ranges::transform(folded, folded.begin(), [](wchar_t c)
                                       {
                                           return static_cast<wchar_t>(std::towupper(c));
                                       });
                if (!foldedRoots.insert(folded).second) throw FileWorkspaceException("manifest");
                const auto destination = ReserveWorkspaceDestination(receivedRoot, rootName);
                rootPaths.emplace(rootName, destination);
            }

            std::vector<BatchItem> items;
            items.reserve(itemValues.Size());
            std::unordered_set<std::wstring> foldedItems;
            std::uint64_t totalFileBytes{};
            for (auto const& value : itemValues)
            {
                if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) throw FileWorkspaceException("manifest");
                const auto object = value.GetObject();
                const auto relativeValue = object.GetNamedString(L"rel", L"");
                const std::wstring relative(relativeValue.c_str(), relativeValue.size());
                const auto size = ReadManifestInteger(object, L"size");
                const auto directory = object.GetNamedBoolean(L"dir", false);
                const auto parts = SplitWorkspacePath(relative, false);
                if (!rootPaths.contains(parts.front())) throw FileWorkspaceException("manifest");
                auto folded = relative;
                std::ranges::transform(folded, folded.begin(), [](wchar_t c)
                                       {
                                           return static_cast<wchar_t>(std::towupper(c));
                                       });
                if (!foldedItems.insert(folded).second) throw FileWorkspaceException("manifest");
                if (directory && size != 0) throw FileWorkspaceException("manifest");
                if (!directory)
                {
                    if (size > 8ull * 1024 * 1024 * 1024 - std::min<std::uint64_t>(totalFileBytes, 8ull * 1024 * 1024 * 1024))
                        throw FileWorkspaceException("size");
                    totalFileBytes += size;
                }
                items.push_back({ relative, size, directory });
            }
            const auto payloadSize = std::filesystem::file_size(payload);
            if (payloadSize != 4ull + manifestSize + totalFileBytes) throw FileWorkspaceException("manifest");

            for (auto& [rootName, path] : rootPaths)
            {
                const bool isDirectory = std::ranges::any_of(items, [&](BatchItem const& item)
                                                             {
                                                                 return item.Relative == rootName && item.Directory;
                                                             });
                if (isDirectory && !CreateDirectoryW(path.c_str(), nullptr)) throw FileWorkspaceException("target");
            }

            AuxTransferDeliveryResult result;
            for (auto const& item : items)
            {
                auto parts = SplitWorkspacePath(item.Relative, false);
                auto rootPath = rootPaths.at(parts.front());
                const bool rootDirectory = std::ranges::any_of(items, [&](BatchItem const& entry)
                                                               {
                                                                   return entry.Relative == parts.front() && entry.Directory;
                                                               });
                if (!rootDirectory && parts.size() != 1) throw FileWorkspaceException("manifest");
                if (item.Directory)
                {
                    if (parts.size() == 1)
                    {
                        if (!IsSafeDirectory(rootPath)) throw FileWorkspaceException("target");
                    }
                    else
                    {
                        std::wstring relative;
                        for (std::size_t i = 1; i < parts.size(); ++i)
                        {
                            if (!relative.empty()) relative.push_back(L'/');
                            relative.append(parts[i]);
                        }
                        auto target = ResolveWorkspacePath(rootPath, relative, false, true);
                        if (!CreateDirectoryW(target.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
                            throw FileWorkspaceException("io");
                    }
                    continue;
                }

                std::filesystem::path parent = rootPath;
                std::wstring leaf = parts.back();
                if (parts.size() == 1 && !rootDirectory)
                {
                    parent = rootPath.parent_path();
                }
                else if (parts.size() > 1)
                {
                    std::wstring parentRelative;
                    for (std::size_t i = 1; i + 1 < parts.size(); ++i)
                    {
                        if (!parentRelative.empty()) parentRelative.push_back(L'/');
                        parentRelative.append(parts[i]);
                    }
                    if (!parentRelative.empty()) parent = ResolveWorkspacePath(rootPath, parentRelative, false, true);
                }
                if (!IsSafeDirectory(parent)) throw FileWorkspaceException("target");
                auto destination = parts.size() == 1 && !rootDirectory ? rootPath : ReserveWorkspaceDestination(parent, leaf);
                auto temporary = UniqueStagingPath(parent);
                std::ofstream output(temporary, std::ios::binary | std::ios::out | std::ios::trunc);
                if (!output) throw FileWorkspaceException("io");
                std::array<char, 128 * 1024> buffer{};
                std::uint64_t remaining = item.Size;
                try
                {
                    while (remaining)
                    {
                        const auto request = static_cast<std::streamsize>(std::min<std::uint64_t>(remaining, buffer.size()));
                        input.read(buffer.data(), request);
                        if (input.gcount() != request) throw FileWorkspaceException("source");
                        output.write(buffer.data(), request);
                        if (!output) throw FileWorkspaceException("io");
                        remaining -= static_cast<std::uint64_t>(request);
                    }
                    output.flush();
                    output.close();
                    if (!MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH))
                        throw FileWorkspaceException("io");
                    result.ReceivedFiles.push_back(destination);
                }
                catch (...)
                {
                    output.close();
                    DeleteFileW(temporary.c_str());
                    throw;
                }
            }
            std::error_code ignored;
            std::filesystem::remove(payload, ignored);
            return result;
        }
    }

    std::filesystem::path DefaultReceivedFilesDirectory()
    {
        PWSTR raw{};
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &raw)) && raw)
        {
            std::filesystem::path result = std::filesystem::path(raw) / L"OsmiumReceived";
            CoTaskMemFree(raw);
            return result;
        }
        if (raw) CoTaskMemFree(raw);
        return std::filesystem::temp_directory_path() / L"OsmiumReceived";
    }

    AuxTransferDeliveryResult DeliverAuxTransfer(AuxTransferType type, std::filesystem::path const& payload,
                                                 std::filesystem::path const& receivedRoot, std::int64_t maxClipboardBytes,
                                                 std::optional<std::uint32_t> expectedClipboardSequence)
    {
        if (type == AuxTransferType::FileBatch) return DeliverFileBatch(payload, receivedRoot);
        AuxTransferDeliveryResult result;
        if (type == AuxTransferType::ClipboardImage)
        {
            const auto compressedSize = std::filesystem::file_size(payload);
            if (compressedSize == 0 || compressedSize > static_cast<std::uint64_t>(std::max<std::int64_t>(0, maxClipboardBytes)))
                throw FileWorkspaceException("size");
            std::ifstream input(payload, std::ios::binary);
            std::vector<std::uint8_t> compressed(static_cast<std::size_t>(compressedSize));
            input.read(reinterpret_cast<char*>(compressed.data()), static_cast<std::streamsize>(compressed.size()));
            if (input.gcount() != static_cast<std::streamsize>(compressed.size())) throw FileWorkspaceException("source");
            std::vector<std::uint8_t> dib(64 * 1024 * 1024);
            z_stream stream{};
            stream.next_in = compressed.data();
            stream.avail_in = static_cast<uInt>(compressed.size());
            stream.next_out = dib.data();
            stream.avail_out = static_cast<uInt>(dib.size());
            if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) throw FileWorkspaceException("image");
            const int status = inflate(&stream, Z_FINISH);
            const auto actualSize = stream.total_out;
            inflateEnd(&stream);
            if (status != Z_STREAM_END || actualSize < 40 || actualSize > dib.size()) throw FileWorkspaceException("image");
            std::uint32_t sequence{};
            result.ClipboardImageWritten = ClipboardService::WriteDib(
                std::span<std::uint8_t const>(dib.data(), static_cast<std::size_t>(actualSize)),
                expectedClipboardSequence, &sequence);
            if (result.ClipboardImageWritten) result.ClipboardSequence = sequence;
            std::error_code ignored;
            std::filesystem::remove(payload, ignored);
            return result;
        }
        if (type == AuxTransferType::ClipboardText)
        {
            const auto size = std::filesystem::file_size(payload);
            if (size > static_cast<std::uint64_t>(std::max<std::int64_t>(0, maxClipboardBytes))) throw FileWorkspaceException("size");
            std::ifstream input(payload, std::ios::binary);
            std::vector<std::byte> bytes(static_cast<std::size_t>(size));
            input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (input.gcount() != static_cast<std::streamsize>(bytes.size())) throw FileWorkspaceException("source");
            result.ClipboardText = DecodeUtf8(bytes);
            std::error_code ignored;
            std::filesystem::remove(payload, ignored);
            return result;
        }
        std::filesystem::create_directories(receivedRoot);
        auto destination = ReserveWorkspaceDestination(receivedRoot, L"Received payload.osmium-transfer");
        if (!MoveFileExW(payload.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH)) throw FileWorkspaceException("io");
        result.StoredPayload = destination;
        return result;
    }
}

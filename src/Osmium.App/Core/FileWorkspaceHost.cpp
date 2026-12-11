module;
#include <windows.h>

module Osmium.Core.FileWorkspaceHost;

import std;
import winrt_base;
import winrt.Windows.Data.Json;
import Osmium.Core.FileWorkspaceStorage;

namespace Osmium::Core
{
    namespace
    {
        std::wstring JsonString(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* name)
        {
            if (!object.HasKey(name)) return {};
            const auto value = object.GetNamedValue(name);
            return value.ValueType() == winrt::Windows::Data::Json::JsonValueType::String
                ? std::wstring(value.GetString()) : std::wstring{};
        }

        std::uint32_t JsonId(winrt::Windows::Data::Json::JsonObject const& object)
        {
            if (!object.HasKey(L"id")) throw FileWorkspaceException("request");
            const auto value = object.GetNamedValue(L"id");
            if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Number) throw FileWorkspaceException("request");
            const auto number = value.GetNumber();
            if (!std::isfinite(number) || number < 1 || number > std::numeric_limits<std::uint32_t>::max() || std::floor(number) != number)
                throw FileWorkspaceException("request");
            return static_cast<std::uint32_t>(number);
        }

        std::int64_t JsonInteger(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* name, std::int64_t fallback = 0)
        {
            if (!object.HasKey(name)) return fallback;
            const auto value = object.GetNamedValue(name);
            if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Number) throw FileWorkspaceException("request");
            const auto number = value.GetNumber();
            if (!std::isfinite(number) || number < 0 || number > 9007199254740991.0 || std::floor(number) != number)
                throw FileWorkspaceException("request");
            return static_cast<std::int64_t>(number);
        }

        std::vector<std::byte> Utf8(std::wstring_view value)
        {
            const auto text = winrt::to_string(winrt::hstring(value));
            std::vector<std::byte> bytes(text.size());
            std::ranges::transform(text, bytes.begin(), [](char c) { return static_cast<std::byte>(static_cast<unsigned char>(c)); });
            return bytes;
        }
    }

    FileWorkspaceHost::FileWorkspaceHost(std::filesystem::path root, SendControl sendControl,
        SendFile sendFile, CancelTransfer cancelTransfer, WaitTransfer waitTransfer, Access canSend, Access canReceive)
        : root_(std::move(root)), sendControl_(std::move(sendControl)), sendFile_(std::move(sendFile)),
          cancelTransfer_(std::move(cancelTransfer)), waitTransfer_(std::move(waitTransfer)),
          canSend_(std::move(canSend)), canReceive_(std::move(canReceive))
    {
        if (!sendControl_ || !sendFile_ || !cancelTransfer_ || !waitTransfer_ || !canSend_ || !canReceive_)
            throw std::invalid_argument("Invalid file workspace host callbacks");
        std::filesystem::create_directories(root_);
        const auto attributes = GetFileAttributesW(root_.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) != 0)
            throw FileWorkspaceException("target");
    }

    FileWorkspaceHost::~FileWorkspaceHost() { Close(); }

    bool FileWorkspaceHost::SendReply(std::uint32_t id, std::wstring_view path, std::wstring_view error,
        std::span<WorkspaceEntry const> entries, std::optional<int> next)
    {
        using namespace winrt::Windows::Data::Json;
        JsonObject reply;
        reply.Insert(L"id", JsonValue::CreateNumberValue(id));
        reply.Insert(L"op", JsonValue::CreateStringValue(L"reply"));
        reply.Insert(L"path", JsonValue::CreateStringValue(path));
        if (!error.empty()) reply.Insert(L"error", JsonValue::CreateStringValue(error));
        JsonArray values;
        for (auto const& entry : entries)
        {
            JsonObject item;
            item.Insert(L"name", JsonValue::CreateStringValue(entry.Name));
            item.Insert(L"directory", JsonValue::CreateBooleanValue(entry.Directory));
            item.Insert(L"size", JsonValue::CreateNumberValue(static_cast<double>(entry.Size)));
            item.Insert(L"modified", JsonValue::CreateNumberValue(static_cast<double>(entry.Modified)));
            values.Append(item);
        }
        reply.Insert(L"entries", values);
        if (next) reply.Insert(L"next", JsonValue::CreateNumberValue(*next));
        reply.Insert(L"canUpload", JsonValue::CreateBooleanValue(canReceive_()));
        reply.Insert(L"canDownload", JsonValue::CreateBooleanValue(canSend_()));
        return sendControl_(Utf8(reply.Stringify().c_str()));
    }

    void FileWorkspaceHost::HandleControl(std::span<std::byte const> packet) noexcept
    {
        std::uint32_t requestId{};
        try
        {
            std::string bytes(packet.size(), '\0');
            std::ranges::transform(packet, bytes.begin(), [](std::byte b) { return static_cast<char>(std::to_integer<unsigned char>(b)); });
            const auto request = winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(bytes));
            const auto id = JsonId(request);
            requestId = id;
            const auto op = JsonString(request, L"op");
            const auto relative = JsonString(request, L"path");
            if (op == L"cancel")
            {
                std::optional<std::uint32_t> transfer;
                {
                    std::scoped_lock lock(mutex_);
                    grants_.erase(id);
                    if (auto found = outgoingTransfers_.find(id); found != outgoingTransfers_.end())
                    {
                        transfer = found->second;
                        outgoingTransfers_.erase(found);
                    }
                }
                if (transfer) cancelTransfer_(*transfer);
                return;
            }
            if (op == L"list")
            {
                const auto directory = ResolveWorkspacePath(root_, relative, false, false);
                const auto entries = ReadWorkspaceDirectory(directory);
                const auto offset = static_cast<std::size_t>(JsonInteger(request, L"offset"));
                if (offset > entries.size()) throw FileWorkspaceException("target");
                const auto count = std::min<std::size_t>(24, entries.size() - offset);
                const auto next = offset + count < entries.size() ? std::optional<int>(static_cast<int>(offset + count)) : std::nullopt;
                const auto view = std::span<WorkspaceEntry const>(entries).subspan(offset, count);
                SendReply(id, relative, {}, view, next);
                return;
            }
            if (op == L"mkdir")
            {
                if (!canReceive_()) throw FileWorkspaceException("denied");
                CreateWorkspaceFolder(root_, relative);
                SendReply(id, relative, {});
                return;
            }
            if (op == L"upload" || op == L"download")
            {
                const bool upload = op == L"upload";
                if (!(upload ? canReceive_() : canSend_())) throw FileWorkspaceException("denied");
                const auto size = JsonInteger(request, L"size");
                if (size < 0 || size > 8ll * 1024 * 1024 * 1024) throw FileWorkspaceException("size");
                auto target = ResolveWorkspacePath(root_, relative, true, upload);
                if (upload)
                {
                    auto parent = target.parent_path();
                    target = ReserveWorkspaceDestination(parent, target.filename().native());
                    {
                        std::scoped_lock lock(mutex_);
                        if (closed_ || grants_.size() >= 8 || grants_.contains(id)) throw FileWorkspaceException("busy");
                        grants_.emplace(id, Grant{target, size, std::chrono::steady_clock::now() + std::chrono::seconds(25)});
                    }
                    const auto remotePath = std::filesystem::relative(target, root_).generic_wstring();
                    SendReply(id, remotePath, {});
                    return;
                }
                const auto attributes = GetFileAttributesW(target.c_str());
                if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) != 0)
                    throw FileWorkspaceException("source");
                if (std::filesystem::file_size(target) != static_cast<std::uint64_t>(size)) throw FileWorkspaceException("changed");
                const auto transfer = sendFile_(target, size, id, target.filename().native());
                if (!transfer) throw FileWorkspaceException("transfer");
                {
                    std::scoped_lock lock(mutex_);
                    if (closed_) { cancelTransfer_(transfer); throw FileWorkspaceException("closed"); }
                    outgoingTransfers_[id] = transfer;
                    workers_.emplace_back([this, id, transfer](std::stop_token stop)
                    {
                        waitTransfer_(transfer, stop);
                        std::scoped_lock workerLock(mutex_);
                        if (auto found = outgoingTransfers_.find(id); found != outgoingTransfers_.end() && found->second == transfer)
                            outgoingTransfers_.erase(found);
                    });
                }
                if (!SendReply(id, relative, {}))
                {
                    cancelTransfer_(transfer);
                    throw FileWorkspaceException("transfer");
                }
                return;
            }
            throw FileWorkspaceException("unsupported");
        }
        catch (FileWorkspaceException const& error)
        {
            try { SendReply(requestId, {}, winrt::to_hstring(error.Code).c_str()); } catch (...) { }
        }
        catch (...) { try { SendReply(requestId, {}, L"target"); } catch (...) { } }
    }

    bool FileWorkspaceHost::OpenIncomingFile(std::uint32_t grantId, std::int64_t size) noexcept
    {
        std::scoped_lock lock(mutex_);
        const auto found = grants_.find(grantId);
        if (closed_ || found == grants_.end() || found->second.Size != size ||
            std::chrono::steady_clock::now() >= found->second.Expires || !canReceive_()) return false;
        found->second.Opened = true;
        found->second.Expires = std::chrono::steady_clock::time_point::max();
        return true;
    }

    bool FileWorkspaceHost::HandleIncomingFile(std::uint32_t grantId, std::filesystem::path const& payload,
        std::int64_t size) noexcept
    {
        Grant grant;
        {
            std::scoped_lock lock(mutex_);
            const auto found = grants_.find(grantId);
            if (closed_ || found == grants_.end() || !found->second.Opened || found->second.Size != size ||
                std::chrono::steady_clock::now() >= found->second.Expires) return false;
            grant = found->second;
            grants_.erase(found);
        }
        try
        {
            if (!canReceive_()) return false;
            const auto relative = std::filesystem::relative(grant.Destination, root_).generic_wstring();
            auto target = ResolveWorkspacePath(root_, relative, true, false);
            if (std::filesystem::file_size(payload) != static_cast<std::uint64_t>(size)) return false;
            std::ifstream input(payload, std::ios::binary);
            WorkspaceFileSink sink(target, size, canReceive_);
            std::array<std::byte, 128 * 1024> buffer{};
            while (input)
            {
                input.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
                const auto count = input.gcount();
                if (count <= 0) break;
                sink.Write(std::span<std::byte const>(buffer.data(), static_cast<std::size_t>(count)));
            }
            if (!input.eof()) return false;
            sink.Commit();
            std::error_code ignored;
            std::filesystem::remove(payload, ignored);
            return true;
        }
        catch (...) { return false; }
    }

    void FileWorkspaceHost::Close() noexcept
    {
        std::vector<std::uint32_t> transfers;
        {
            std::scoped_lock lock(mutex_);
            if (closed_) return;
            closed_ = true;
            grants_.clear();
            for (auto const& [request, transfer] : outgoingTransfers_) transfers.push_back(transfer);
            outgoingTransfers_.clear();
            for (auto& worker : workers_) worker.request_stop();
        }
        for (auto transfer : transfers) try { cancelTransfer_(transfer); } catch (...) { }
        workers_.clear();
    }
}

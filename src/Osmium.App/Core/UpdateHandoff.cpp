module Osmium.Update.Handoff;

import std;
import winrt.Windows.Data.Json;
import Osmium.Core.DpapiStorage;
import Osmium.Update.Models;
import Osmium.Update.PathPolicy;

namespace Osmium::Update
{
    namespace
    {
        winrt::hstring ReadString(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* key)
        {
            if (!object.HasKey(key) || object.GetNamedValue(key).ValueType() != winrt::Windows::Data::Json::JsonValueType::String)
                throw std::invalid_argument("Invalid update handoff JSON");
            return object.GetNamedString(key);
        }

        std::vector<std::uint8_t> ReadFileBytes(std::filesystem::path const& path)
        {
            const auto size = std::filesystem::file_size(path);
            if (size > EnvelopeLimit) throw std::length_error("Update handoff is too large");
            std::ifstream input(path, std::ios::binary);
            std::vector<std::uint8_t> result(static_cast<std::size_t>(size));
            if (size && !input.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(size)))
                throw std::runtime_error("Could not read update handoff");
            return result;
        }
    }

    std::filesystem::path PendingPath(std::filesystem::path const& state) { return state / L"pending.json"; }
    std::filesystem::path LockPath(std::filesystem::path const& state) { return state / L"apply.lock"; }
    std::filesystem::path PackageDirectory(std::filesystem::path const& state, WindowsRelease const& release)
    {
        return state / L"packages" / release.Index.Sha256;
    }

    std::optional<PendingUpdate> ReadPendingUpdate(std::filesystem::path const& state)
    {
        const auto path = PendingPath(state);
        RequirePlainPath(path);
        if (!std::filesystem::is_regular_file(path)) return std::nullopt;
        const auto bytes = ReadFileBytes(path);
        winrt::Windows::Data::Json::JsonObject root{nullptr};
        if (!winrt::Windows::Data::Json::JsonObject::TryParse(
            winrt::to_hstring(std::string_view(reinterpret_cast<char const*>(bytes.data()), bytes.size())), root) || !root)
            throw std::invalid_argument("Invalid update handoff JSON");
        const auto value = root.GetNamedValue(L"envelope");
        if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) throw std::invalid_argument("Invalid update handoff envelope");
        const auto envelope = value.GetObject();
        return PendingUpdate{std::wstring(ReadString(root, L"origin")),
            UpdateEnvelope{std::wstring(ReadString(envelope, L"keyId")), std::wstring(ReadString(envelope, L"payload")),
                std::wstring(ReadString(envelope, L"signature"))}};
    }

    void SavePendingUpdate(std::filesystem::path const& state, PendingUpdate const& update)
    {
        RequirePlainPath(state);
        std::filesystem::create_directories(state);
        winrt::Windows::Data::Json::JsonObject envelope;
        envelope.Insert(L"keyId", winrt::Windows::Data::Json::JsonValue::CreateStringValue(update.Envelope.KeyId));
        envelope.Insert(L"payload", winrt::Windows::Data::Json::JsonValue::CreateStringValue(update.Envelope.Payload));
        envelope.Insert(L"signature", winrt::Windows::Data::Json::JsonValue::CreateStringValue(update.Envelope.Signature));
        winrt::Windows::Data::Json::JsonObject root;
        root.Insert(L"origin", winrt::Windows::Data::Json::JsonValue::CreateStringValue(update.Origin));
        root.Insert(L"envelope", envelope);
        const auto bytes = winrt::to_string(root.Stringify());
        Core::DpapiStorage::WriteBytesAtomic(PendingPath(state), std::as_bytes(std::span(bytes.data(), bytes.size())));
    }
}

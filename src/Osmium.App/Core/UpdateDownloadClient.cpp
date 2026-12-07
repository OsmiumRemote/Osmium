module;

#include <windows.h>
#include <bcrypt.h>
#include <objbase.h>
#include <brotli/decode.h>
#include <zip.h>
#include <winhttp.h>

module Osmium.Update.UpdateDownloadClient;

import std;
import winrt.base;
import winrt.Windows.Data.Json;
import Osmium.Update.Models;
import Osmium.Update.ReleaseIndex;
import Osmium.Update.PathPolicy;

namespace Osmium::Update
{
    namespace
    {
        class NativeHandle final
        {
        public:
            explicit NativeHandle(HANDLE value = INVALID_HANDLE_VALUE) noexcept : value_(value) {}
            ~NativeHandle() { if (value_ != INVALID_HANDLE_VALUE && value_) CloseHandle(value_); }
            NativeHandle(NativeHandle const&) = delete;
            NativeHandle& operator=(NativeHandle const&) = delete;
            HANDLE Get() const noexcept { return value_; }
        private:
            HANDLE value_{};
        };

        class HttpHandle final
        {
        public:
            explicit HttpHandle(HINTERNET value = nullptr) noexcept : value_(value) {}
            ~HttpHandle() { if (value_) WinHttpCloseHandle(value_); }
            HttpHandle(HttpHandle const&) = delete;
            HttpHandle& operator=(HttpHandle const&) = delete;
            HINTERNET Get() const noexcept { return value_; }
        private:
            HINTERNET value_{};
        };

        [[noreturn]] void ThrowHttpError()
        {
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        }

        std::string GetManifest(std::wstring_view origin, std::wstring_view architecture, std::wstring_view version)
        {
            if (architecture != L"x64" && architecture != L"arm64") throw std::invalid_argument("Unsupported update architecture");
            std::wstring url(origin);
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.dwSchemeLength = parts.dwHostNameLength = static_cast<DWORD>(-1);
            if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts)) ThrowHttpError();
            if (parts.nScheme != INTERNET_SCHEME_HTTPS || parts.dwHostNameLength == 0 || parts.dwUserNameLength || parts.dwPasswordLength)
                throw std::invalid_argument("Update origin must be HTTPS");
            const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
            const std::wstring path = L"/api/update/windows?arch=" + std::wstring(architecture);
            HttpHandle session(WinHttpOpen(L"Osmium Update Client", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
            if (!session.Get()) ThrowHttpError();
            if (!WinHttpSetTimeouts(session.Get(), 5000, 5000, 5000, 5000)) ThrowHttpError();
            HttpHandle connection(WinHttpConnect(session.Get(), host.c_str(), parts.nPort, 0));
            if (!connection.Get()) ThrowHttpError();
            HttpHandle request(WinHttpOpenRequest(connection.Get(), L"GET", path.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
            if (!request.Get()) ThrowHttpError();
            DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            if (!WinHttpSetOption(request.Get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy))) ThrowHttpError();
            const std::wstring headers = L"X-Client-Version: " + std::wstring(version) + L"\r\n";
            if (!WinHttpSendRequest(request.Get(), headers.c_str(), static_cast<DWORD>(headers.size()),
                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.Get(), nullptr)) ThrowHttpError();
            DWORD status{};
            DWORD statusSize = sizeof(status);
            if (!WinHttpQueryHeaders(request.Get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) ThrowHttpError();
            if (status == 404 || status == 426) throw std::system_error(std::make_error_code(std::errc::not_supported));
            if (status < 200 || status >= 300) throw std::system_error(static_cast<int>(status), std::system_category());

            std::string body;
            for (;;)
            {
                DWORD available{};
                if (!WinHttpQueryDataAvailable(request.Get(), &available)) ThrowHttpError();
                if (!available) break;
                if (body.size() + available > UpdateEnvelopeLimit) throw std::length_error("Update envelope exceeds size limit");
                const auto offset = body.size();
                body.resize(offset + available);
                DWORD received{};
                if (!WinHttpReadData(request.Get(), body.data() + offset, available, &received)) ThrowHttpError();
                body.resize(offset + received);
            }
            return body;
        }

        std::vector<std::byte> FetchUrl(std::wstring_view url, std::int64_t expectedSize)
        {
            std::wstring address(url);
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
            if (!WinHttpCrackUrl(address.c_str(), static_cast<DWORD>(address.size()), 0, &parts)) ThrowHttpError();
            if (parts.nScheme != INTERNET_SCHEME_HTTPS || !parts.dwHostNameLength || parts.dwUserNameLength ||
                parts.dwPasswordLength || parts.dwExtraInfoLength) throw std::invalid_argument("Artifact URL must be plain HTTPS");
            const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
            std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
            if (path.empty()) path = L"/";
            const auto session = HttpHandle(WinHttpOpen(L"Osmium Update Client", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
            if (!session.Get()) ThrowHttpError();
            if (!WinHttpSetTimeouts(session.Get(), 5000, 5000, 25000, 5000)) ThrowHttpError();
            const auto connection = HttpHandle(WinHttpConnect(session.Get(), host.c_str(), parts.nPort, 0));
            if (!connection.Get()) ThrowHttpError();
            const auto request = HttpHandle(WinHttpOpenRequest(connection.Get(), L"GET", path.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
            if (!request.Get()) ThrowHttpError();
            DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            if (!WinHttpSetOption(request.Get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy)) ||
                !WinHttpSendRequest(request.Get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
                !WinHttpReceiveResponse(request.Get(), nullptr)) ThrowHttpError();
            DWORD status{}; DWORD statusSize = sizeof(status);
            if (!WinHttpQueryHeaders(request.Get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) ThrowHttpError();
            if (status < 200 || status >= 300) throw std::runtime_error("Artifact server returned a non-success status");

            std::vector<std::byte> bytes;
            bytes.reserve(static_cast<std::size_t>(expectedSize));
            for (;;)
            {
                DWORD available{};
                if (!WinHttpQueryDataAvailable(request.Get(), &available)) ThrowHttpError();
                if (!available) break;
                if (bytes.size() + available > static_cast<std::size_t>(expectedSize)) throw std::length_error("Artifact response is too large");
                const auto offset = bytes.size();
                bytes.resize(offset + available);
                DWORD received{};
                if (!WinHttpReadData(request.Get(), bytes.data() + offset, available, &received)) ThrowHttpError();
                bytes.resize(offset + received);
            }
            if (bytes.size() != static_cast<std::size_t>(expectedSize)) throw std::length_error("Artifact response size mismatch");
            return bytes;
        }

        std::array<std::uint32_t, 256> const& ContentDefinedGear()
        {
            static const auto gear = []
            {
                std::array<std::uint32_t, 256> values{};
                for (std::size_t index = 0; index < values.size(); ++index)
                {
                    const auto value = static_cast<std::uint8_t>(index);
                    BCRYPT_ALG_HANDLE algorithm{};
                    BCRYPT_HASH_HANDLE hash{};
                    DWORD objectSize{}; DWORD resultSize{};
                    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
                        BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0) < 0)
                        throw std::runtime_error("Could not initialize content-defined chunking hash");
                    std::vector<std::byte> object(objectSize);
                    if (BCryptCreateHash(algorithm, &hash, reinterpret_cast<PUCHAR>(object.data()), objectSize, nullptr, 0, 0) < 0)
                    {
                        BCryptCloseAlgorithmProvider(algorithm, 0);
                        throw std::runtime_error("Could not create content-defined chunking hash");
                    }
                    if (BCryptHashData(hash, const_cast<PUCHAR>(&value), 1, 0) < 0)
                    {
                        BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(algorithm, 0);
                        throw std::runtime_error("Could not hash content-defined chunk seed");
                    }
                    std::array<std::uint8_t, 32> digest{};
                    const auto status = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
                    BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(algorithm, 0);
                    if (status < 0) throw std::runtime_error("Could not finalize content-defined chunk seed");
                    values[index] = static_cast<std::uint32_t>(digest[0]) |
                        (static_cast<std::uint32_t>(digest[1]) << 8) |
                        (static_cast<std::uint32_t>(digest[2]) << 16) |
                        (static_cast<std::uint32_t>(digest[3]) << 24);
                }
                return values;
            }();
            return gear;
        }

        std::string ToUtf8(std::wstring_view value)
        {
            if (value.empty()) return {};
            const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (!length) throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
            std::string output(static_cast<std::size_t>(length), '\0');
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), output.data(), length, nullptr, nullptr))
                throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
            return output;
        }

        class ZipArchive final
        {
        public:
            explicit ZipArchive(zip_t* value = nullptr) noexcept : value_(value) {}
            ~ZipArchive() { if (value_) zip_close(value_); }
            ZipArchive(ZipArchive const&) = delete;
            ZipArchive& operator=(ZipArchive const&) = delete;
            zip_t* Get() const noexcept { return value_; }
        private:
            zip_t* value_{};
        };
    }

    std::optional<UpdateEnvelope> CheckForWindowsUpdate(std::wstring_view origin,
        std::wstring_view architecture, std::wstring_view installedVersion)
    {
        const auto body = GetManifest(origin, architecture, installedVersion);
        const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, body.data(),
            static_cast<int>(body.size()), nullptr, 0);
        if (!length) ThrowHttpError();
        std::wstring text(static_cast<std::size_t>(length), L'\0');
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, body.data(), static_cast<int>(body.size()), text.data(), length))
            ThrowHttpError();
        const auto result = winrt::Windows::Data::Json::JsonObject::Parse(text);
        if (!result.GetNamedBoolean(L"ok", false)) throw std::invalid_argument("Update server returned an unsuccessful response");
        if (!result.HasKey(L"data") || result.GetNamedValue(L"data").ValueType() == winrt::Windows::Data::Json::JsonValueType::Null)
            return std::nullopt;
        const auto data = result.GetNamedObject(L"data");
        UpdateEnvelope envelope{data.GetNamedString(L"keyId").c_str(), data.GetNamedString(L"payload").c_str(), data.GetNamedString(L"signature").c_str()};
        (void)VerifyEnvelope(envelope, architecture);
        return envelope;
    }

    std::vector<std::byte> DownloadVerifiedArtifact(UpdateDownload const& artifact)
    {
        if (!IsValidDownload(artifact, 400'000'000)) throw std::invalid_argument("Invalid update artifact descriptor");
        for (auto const& url : artifact.Urls)
        {
            try
            {
                auto bytes = FetchUrl(url, artifact.Size);
                if (Digest(bytes) == artifact.Sha256) return bytes;
            }
            catch (...) { }
        }
        throw std::runtime_error("All update artifact sources failed verification");
    }

    std::vector<std::byte> GetVerifiedUpdateBlock(std::filesystem::path const& workspace,
        WindowsRelease const& release, UpdateBlock const& block)
    {
        if (!IsHash(block.Sha256) || !IsHash(block.StoredSha256) || block.Size < 1 || block.Size > BlockMaximum ||
            block.StoredSize < 1 || block.StoredSize > block.Size || (block.Codec != L"br" && block.Codec != L"raw"))
            throw std::invalid_argument("Invalid update block descriptor");
        const auto blocksDirectory = workspace / L"blocks";
        RequirePlainPath(blocksDirectory);
        std::filesystem::create_directories(blocksDirectory);
        const auto cached = blocksDirectory / block.Sha256;
        if (MatchesUpdateFile(cached, block.Size, block.Sha256))
        {
            std::ifstream input(cached, std::ios::binary);
            std::vector<std::byte> result(static_cast<std::size_t>(block.Size));
            if (input.read(reinterpret_cast<char*>(result.data()), static_cast<std::streamsize>(result.size()))) return result;
        }

        std::vector<std::wstring> urls;
        urls.reserve(release.Blocks.size());
        for (auto const& prefix : release.Blocks)
            urls.push_back(prefix + block.StoredSha256.substr(0, 2) + L"/" + block.StoredSha256);
        const auto stored = DownloadVerifiedArtifact(UpdateDownload{std::move(urls), block.StoredSha256, block.StoredSize});
        std::vector<std::byte> decoded;
        if (block.Codec == L"raw") decoded = stored;
        else
        {
            decoded.resize(static_cast<std::size_t>(block.Size));
            std::size_t outputSize = decoded.size();
            const auto result = BrotliDecoderDecompress(stored.size(),
                reinterpret_cast<std::uint8_t const*>(stored.data()), &outputSize,
                reinterpret_cast<std::uint8_t*>(decoded.data()));
            if (result != BROTLI_DECODER_RESULT_SUCCESS || outputSize != static_cast<std::size_t>(block.Size))
                throw std::invalid_argument("Brotli update block decompression failed");
        }
        if (Digest(decoded) != block.Sha256) throw std::invalid_argument("Update block digest mismatch");
        WriteAtomicFile(cached, decoded);
        return decoded;
    }

    void SeedUpdateBlockCache(std::filesystem::path const& workspace, std::filesystem::path const& existingFile,
        std::set<std::wstring, std::less<>>& neededHashes)
    {
        if (neededHashes.empty()) return;
        const auto blocksDirectory = workspace / L"blocks";
        RequirePlainPath(blocksDirectory);
        std::filesystem::create_directories(blocksDirectory);
        std::ifstream input(existingFile, std::ios::binary);
        if (!input) return;
        std::vector<std::byte> chunk(static_cast<std::size_t>(BlockMaximum));
        std::array<std::byte, 64 * 1024> buffer{};
        std::size_t chunkLength{};
        std::uint32_t rolling{};
        const auto& gear = ContentDefinedGear();
        auto saveChunk = [&]
        {
            if (!chunkLength) return;
            const auto digest = Digest(std::span<std::byte const>(chunk.data(), chunkLength));
            if (neededHashes.erase(digest)) WriteAtomicFile(blocksDirectory / digest,
                std::span<std::byte const>(chunk.data(), chunkLength));
            chunkLength = 0;
            rolling = 0;
        };
        while (!neededHashes.empty() && input)
        {
            input.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
            const auto count = static_cast<std::size_t>(input.gcount());
            for (std::size_t index = 0; index < count; ++index)
            {
                const auto byte = std::to_integer<std::uint8_t>(buffer[index]);
                chunk[chunkLength++] = buffer[index];
                rolling = (rolling << 1) + gear[byte];
                if (chunkLength == static_cast<std::size_t>(BlockMaximum) ||
                    (chunkLength >= static_cast<std::size_t>(BlockMinimum) && (rolling & BlockMask) == 0)) saveChunk();
            }
        }
        if (chunkLength && !neededHashes.empty()) saveChunk();
    }

    void AssembleVerifiedUpdateFile(std::filesystem::path const& workspace, WindowsRelease const& release,
        UpdateFile const& file, std::filesystem::path const& output)
    {
        if (!IsManagedPath(file.Path) || !IsHash(file.Sha256) || file.Size < 0 ||
            file.Size > 1024LL * 1024 * 1024) throw std::invalid_argument("Invalid update file descriptor");
        RequirePlainPath(output);
        std::filesystem::create_directories(output.parent_path());
        RequirePlainPath(output.parent_path());
        GUID id{};
        if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Could not create a staging file ID");
        wchar_t suffix[40]{};
        if (!StringFromGUID2(id, suffix, static_cast<int>(std::size(suffix)))) throw std::runtime_error("Could not format a staging file ID");
        auto temporary = output;
        temporary += L"." + std::wstring(suffix).substr(1, 36) + L".part";
        HANDLE target = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
        if (target == INVALID_HANDLE_VALUE) throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        try
        {
            std::int64_t writtenTotal{};
            for (auto const& block : file.Blocks)
            {
                const auto bytes = GetVerifiedUpdateBlock(workspace, release, block);
                if (writtenTotal + static_cast<std::int64_t>(bytes.size()) > file.Size)
                    throw std::invalid_argument("Update blocks exceed declared file size");
                std::size_t offset{};
                while (offset < bytes.size())
                {
                    const DWORD request = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, MAXDWORD));
                    DWORD written{};
                    if (!WriteFile(target, bytes.data() + offset, request, &written, nullptr) || !written)
                        throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                    offset += written;
                }
                writtenTotal += static_cast<std::int64_t>(bytes.size());
            }
            if (writtenTotal != file.Size || !FlushFileBuffers(target))
                throw std::invalid_argument("Assembled update file size mismatch");
            CloseHandle(target);
            target = INVALID_HANDLE_VALUE;
            if (!MatchesUpdateFile(temporary, file.Size, file.Sha256))
                throw std::invalid_argument("Assembled update file digest mismatch");
            if (!MoveFileExW(temporary.c_str(), output.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        }
        catch (...)
        {
            if (target != INVALID_HANDLE_VALUE) CloseHandle(target);
            DeleteFileW(temporary.c_str());
            throw;
        }
    }

    UpdateIndex PrepareVerifiedUpdateIndex(WindowsRelease const& release, std::filesystem::path const& workspace)
    {
        RequirePlainPath(workspace);
        std::filesystem::create_directories(workspace);
        const auto indexPath = workspace / L"index.json";
        RequirePlainPath(indexPath);
        std::vector<std::byte> bytes;
        if (MatchesUpdateFile(indexPath, release.Index.Size, release.Index.Sha256))
        {
            std::ifstream input(indexPath, std::ios::binary);
            bytes.resize(static_cast<std::size_t>(release.Index.Size));
            if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
                throw std::runtime_error("Could not read cached update index");
        }
        else
        {
            bytes = DownloadVerifiedArtifact(release.Index);
            WriteAtomicFile(indexPath, bytes);
        }
        return DecodeIndex(std::span<std::uint8_t const>(reinterpret_cast<std::uint8_t const*>(bytes.data()), bytes.size()), release);
    }

    UpdateIndex PrepareVerifiedUpdateFiles(std::filesystem::path const& installedRoot,
        std::filesystem::path const& workspaceRoot, WindowsRelease const& release,
        UpdateProgressHandler const& progress)
    {
        auto index = PrepareVerifiedUpdateIndex(release, workspaceRoot);
        const auto filesRoot = workspaceRoot / L"files";
        const auto missing = StageVerifiedLocalFiles(installedRoot, workspaceRoot, index.Files);
        const auto total = std::accumulate(missing.begin(), missing.end(), std::int64_t{},
            [](std::int64_t sum, UpdateFile const& item) { return sum + item.Size; });
        std::int64_t completed{};
        if (progress) progress({UpdateStage::Downloading, 0, total});
        try
        {
            for (auto const& file : missing)
            {
                std::set<std::wstring, std::less<>> neededHashes;
                for (auto const& block : file.Blocks) neededHashes.insert(block.Sha256);
                SeedUpdateBlockCache(workspaceRoot, FilePath(installedRoot, file.Path), neededHashes);
                AssembleVerifiedUpdateFile(workspaceRoot, release, file, FilePath(filesRoot, file.Path));
                completed += file.Size;
                if (progress) progress({UpdateStage::Downloading, completed, total});
            }
        }
        catch (std::system_error const&)
        {
            const auto unresolved = FindInvalidUpdateFiles(filesRoot, index.Files);
            ExtractVerifiedUpdateArchive(workspaceRoot, release, unresolved);
        }
        catch (std::runtime_error const&)
        {
            const auto unresolved = FindInvalidUpdateFiles(filesRoot, index.Files);
            ExtractVerifiedUpdateArchive(workspaceRoot, release, unresolved);
        }
        if (!FindInvalidUpdateFiles(filesRoot, index.Files, progress).empty())
            throw std::runtime_error("Prepared update workspace contains unverified files");
        return index;
    }

    void ExtractVerifiedUpdateArchive(std::filesystem::path const& workspace, WindowsRelease const& release,
        std::span<UpdateFile const> files)
    {
        if (files.empty()) return;
        const auto archivePath = workspace / L"fallback.zip";
        if (!MatchesUpdateFile(archivePath, release.Archive.Size, release.Archive.Sha256))
        {
            const auto bytes = DownloadVerifiedArtifact(release.Archive);
            WriteAtomicFile(archivePath, bytes);
        }
        int error{};
        const auto archiveName = ToUtf8(archivePath.native());
        ZipArchive archive(zip_open(archiveName.c_str(), ZIP_RDONLY, &error));
        if (!archive.Get()) throw std::runtime_error("Could not open verified update archive");
        const auto filesRoot = workspace / L"files";
        std::filesystem::create_directories(filesRoot);
        for (auto const& file : files)
        {
            if (!IsManagedPath(file.Path)) throw std::invalid_argument("Unsafe path in update archive request");
            const auto name = ToUtf8(file.Path);
            const auto index = zip_name_locate(archive.Get(), name.c_str(), ZIP_FL_ENC_GUESS);
            if (index < 0) throw std::invalid_argument("Update archive entry is missing");
            zip_stat_t stat{};
            zip_stat_init(&stat);
            if (zip_stat_index(archive.Get(), static_cast<zip_uint64_t>(index), 0, &stat) < 0 || stat.size != static_cast<zip_uint64_t>(file.Size))
                throw std::invalid_argument("Update archive entry size mismatch");
            const auto output = FilePath(filesRoot, file.Path);
            std::filesystem::create_directories(output.parent_path());
            RequirePlainPath(output.parent_path());
            GUID id{};
            if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Could not create archive extraction file ID");
            wchar_t suffix[40]{};
            if (!StringFromGUID2(id, suffix, static_cast<int>(std::size(suffix)))) throw std::runtime_error("Could not format archive extraction file ID");
            auto temporary = output;
            temporary += L"." + std::wstring(suffix).substr(1, 36) + L".part";
            zip_file* entry = zip_fopen_index(archive.Get(), static_cast<zip_uint64_t>(index), 0);
            if (!entry) throw std::runtime_error("Could not read update archive entry");
            HANDLE target = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
            if (target == INVALID_HANDLE_VALUE) { zip_fclose(entry); throw std::system_error(static_cast<int>(GetLastError()), std::system_category()); }
            try
            {
                std::array<std::byte, 128 * 1024> buffer{};
                std::int64_t total{};
                for (;;)
                {
                    const auto read = zip_fread(entry, buffer.data(), buffer.size());
                    if (read < 0) throw std::runtime_error("Error reading update archive entry");
                    if (read == 0) break;
                    total += read;
                    if (total > file.Size) throw std::invalid_argument("Update archive entry exceeded declared size");
                    DWORD written{};
                    if (!WriteFile(target, buffer.data(), static_cast<DWORD>(read), &written, nullptr) || written != static_cast<DWORD>(read))
                        throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                }
                if (total != file.Size || !FlushFileBuffers(target)) throw std::invalid_argument("Extracted update file size mismatch");
                CloseHandle(target);
                target = INVALID_HANDLE_VALUE;
                zip_fclose(entry);
                entry = nullptr;
                if (!MatchesUpdateFile(temporary, file.Size, file.Sha256)) throw std::invalid_argument("Extracted update file failed verification");
                if (!MoveFileExW(temporary.c_str(), output.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
            }
            catch (...)
            {
                if (target != INVALID_HANDLE_VALUE) CloseHandle(target);
                if (entry) zip_fclose(entry);
                DeleteFileW(temporary.c_str());
                throw;
            }
        }
    }

    bool MatchesUpdateFile(std::filesystem::path const& path, std::int64_t expectedSize,
        std::wstring_view expectedSha256) noexcept
    {
        if (expectedSize < 0 || !IsHash(expectedSha256)) return false;
        try
        {
            const auto fullPath = std::filesystem::absolute(path);
            RequirePlainPath(fullPath);
            NativeHandle file(CreateFileW(fullPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            if (file.Get() == INVALID_HANDLE_VALUE) return false;
            BY_HANDLE_FILE_INFORMATION info{};
            LARGE_INTEGER size{};
            if (!GetFileInformationByHandle(file.Get(), &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
                !GetFileSizeEx(file.Get(), &size) || size.QuadPart != expectedSize) return false;

            BCRYPT_ALG_HANDLE algorithm{};
            BCRYPT_HASH_HANDLE hash{};
            DWORD objectSize{};
            DWORD resultSize{};
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return false;
            if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &resultSize, 0) < 0)
            {
                BCryptCloseAlgorithmProvider(algorithm, 0);
                return false;
            }
            std::vector<std::byte> object(objectSize);
            if (BCryptCreateHash(algorithm, &hash, reinterpret_cast<PUCHAR>(object.data()), objectSize, nullptr, 0, 0) < 0)
            {
                BCryptCloseAlgorithmProvider(algorithm, 0);
                return false;
            }
            std::array<std::byte, 1024 * 1024> buffer{};
            bool valid = true;
            for (;;)
            {
                DWORD read{};
                if (!ReadFile(file.Get(), buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) { valid = false; break; }
                if (!read) break;
                if (BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()), read, 0) < 0) { valid = false; break; }
            }
            std::array<std::byte, 32> digest{};
            if (valid && BCryptFinishHash(hash, reinterpret_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()), 0) < 0) valid = false;
            BCryptDestroyHash(hash);
            BCryptCloseAlgorithmProvider(algorithm, 0);
            if (!valid) return false;
            constexpr wchar_t Hex[] = L"0123456789abcdef";
            std::wstring actual(digest.size() * 2, L'0');
            for (std::size_t index = 0; index < digest.size(); ++index)
            {
                const auto byte = std::to_integer<unsigned char>(digest[index]);
                actual[index * 2] = Hex[byte >> 4];
                actual[index * 2 + 1] = Hex[byte & 0x0f];
            }
            return actual == expectedSha256;
        }
        catch (...) { return false; }
    }

    std::vector<UpdateFile> FindInvalidUpdateFiles(std::filesystem::path const& root,
        std::span<UpdateFile const> files, UpdateProgressHandler const& progress)
    {
        std::vector<UpdateFile> invalid;
        invalid.reserve(files.size());
        std::int64_t total{};
        for (auto const& file : files) total += file.Size;
        std::int64_t completed{};
        if (progress) progress({UpdateStage::Verifying, 0, total});
        for (auto const& file : files)
        {
            if (!MatchesUpdateFile(FilePath(root, file.Path), file.Size, file.Sha256)) invalid.push_back(file);
            completed += file.Size;
            if (progress) progress({UpdateStage::Verifying, completed, total});
        }
        return invalid;
    }

    std::vector<UpdateFile> StageVerifiedLocalFiles(std::filesystem::path const& installedRoot,
        std::filesystem::path const& workspaceRoot, std::span<UpdateFile const> files)
    {
        RequirePlainPath(installedRoot);
        RequirePlainPath(workspaceRoot);
        std::filesystem::create_directories(workspaceRoot);
        const auto filesRoot = workspaceRoot / L"files";
        std::filesystem::create_directories(filesRoot);
        RequirePlainPath(filesRoot);
        std::vector<UpdateFile> missing;
        for (auto const& file : files)
        {
            const auto output = FilePath(filesRoot, file.Path);
            if (MatchesUpdateFile(output, file.Size, file.Sha256)) continue;
            const auto source = FilePath(installedRoot, file.Path);
            if (!MatchesUpdateFile(source, file.Size, file.Sha256))
            {
                missing.push_back(file);
                continue;
            }
            std::filesystem::create_directories(output.parent_path());
            RequirePlainPath(output.parent_path());
            GUID id{};
            if (FAILED(CoCreateGuid(&id))) throw std::runtime_error("Could not create a staging file ID");
            wchar_t suffix[40]{};
            if (!StringFromGUID2(id, suffix, static_cast<int>(std::size(suffix)))) throw std::runtime_error("Could not format a staging file ID");
            auto temporary = output;
            temporary += L"." + std::wstring(suffix).substr(1, 36) + L".part";
            try
            {
                if (!CopyFileW(source.c_str(), temporary.c_str(), TRUE))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
                if (!MatchesUpdateFile(temporary, file.Size, file.Sha256)) throw std::invalid_argument("Staged update file failed verification");
                if (!MoveFileExW(temporary.c_str(), output.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                    throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
            }
            catch (...)
            {
                DeleteFileW(temporary.c_str());
                throw;
            }
        }
        return missing;
    }
}

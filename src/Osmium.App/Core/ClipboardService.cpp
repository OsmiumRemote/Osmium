module;
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

module Osmium.Core.ClipboardService;
import std;
import winrt.Windows.Foundation;
import winrt.Windows.Graphics.Imaging;
import winrt.Windows.Storage.Streams;

namespace Osmium::Core
{
    namespace
    {
        constexpr UINT UnicodeText = CF_UNICODETEXT;
        constexpr UINT Dib = CF_DIB;
        constexpr UINT DibV5 = CF_DIBV5;
        constexpr UINT DropFiles = CF_HDROP;
        constexpr int OpenAttempts = 8;

        UINT PreferredDropEffectFormat() noexcept
        {
            return RegisterClipboardFormatW(L"Preferred DropEffect");
        }
        UINT PngFormat() noexcept
        {
            return RegisterClipboardFormatW(L"PNG");
        }
        UINT FileOfferFormat() noexcept
        {
            return RegisterClipboardFormatW(L"Osmium File Clipboard Offer");
        }

        HWND ClipboardOwner() noexcept
        {
            HWND owner = GetActiveWindow();
            return owner ? owner : GetForegroundWindow();
        }

        bool CopyClipboardFormat(UINT format, std::size_t maxBytes, std::vector<std::uint8_t>& output) noexcept
        {
            if (!IsClipboardFormatAvailable(format)) return false;
            HANDLE data = GetClipboardData(format);
            if (!data) return false;
            const auto size = GlobalSize(data);
            if (!size || size > maxBytes) return false;
            auto source = static_cast<std::uint8_t const*>(GlobalLock(data));
            if (!source) return false;
            output.assign(source, source + size);
            GlobalUnlock(data);
            return true;
        }

        bool WriteClipboardFormat(UINT format, std::span<std::uint8_t const> bytes) noexcept
        {
            if (!format || bytes.empty()) return false;
            HGLOBAL global = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes.size());
            if (!global) return false;
            auto destination = static_cast<std::uint8_t*>(GlobalLock(global));
            if (!destination)
            {
                GlobalFree(global); return false;
            }
            std::copy(bytes.begin(), bytes.end(), destination);
            GlobalUnlock(global);
            if (SetClipboardData(format, global)) return true;
            GlobalFree(global);
            return false;
        }

        void WriteU16(std::vector<std::uint8_t>& data, std::size_t offset, std::uint16_t value)
        {
            data[offset] = static_cast<std::uint8_t>(value);
            data[offset + 1] = static_cast<std::uint8_t>(value >> 8);
        }

        void WriteU32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value)
        {
            for (int i = 0; i < 4; ++i) data[offset + i] = static_cast<std::uint8_t>(value >> (i * 8));
        }

        std::uint32_t ReadU32(std::span<std::uint8_t const> data, std::size_t offset)
        {
            return static_cast<std::uint32_t>(data[offset]) |
                (static_cast<std::uint32_t>(data[offset + 1]) << 8) |
                (static_cast<std::uint32_t>(data[offset + 2]) << 16) |
                (static_cast<std::uint32_t>(data[offset + 3]) << 24);
        }

        std::uint16_t ReadU16(std::span<std::uint8_t const> data, std::size_t offset)
        {
            return static_cast<std::uint16_t>(data[offset] | (static_cast<std::uint16_t>(data[offset + 1]) << 8));
        }

        bool OpenClipboardWithRetry(HWND owner) noexcept
        {
            for (int attempt = 0; attempt < OpenAttempts; ++attempt)
            {
                if (OpenClipboard(owner)) return true;
                if (attempt + 1 < OpenAttempts) std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            return false;
        }
    }

    std::uint32_t ClipboardService::SequenceNumber() noexcept
    {
        return GetClipboardSequenceNumber();
    }

    std::optional<std::wstring> ClipboardService::ReadText() noexcept
    {
        if (!IsClipboardFormatAvailable(UnicodeText) || !OpenClipboardWithRetry(GetActiveWindow())) return std::nullopt;
        std::optional<std::wstring> result;
        HANDLE data = GetClipboardData(UnicodeText);
        if (data)
        {
            auto const text = static_cast<wchar_t const*>(GlobalLock(data));
            if (text)
            {
                const auto count = GlobalSize(data) / sizeof(wchar_t);
                const auto end = std::find(text, text + count, L'\0');
                if (end != text + count) result.emplace(text, end);
                GlobalUnlock(data);
            }
        }
        CloseClipboard();
        return result;
    }

    bool ClipboardService::WriteText(std::wstring_view text, std::uint32_t* writtenSequence) noexcept
    {
        return WriteText(text, std::nullopt, writtenSequence);
    }

    bool ClipboardService::WriteText(std::wstring_view text, std::optional<std::uint32_t> expectedSequence,
                                     std::uint32_t* writtenSequence) noexcept
    {
        if (!OpenClipboardWithRetry(ClipboardOwner())) return false;
        bool success = false;
        HANDLE global = nullptr;
        if ((!expectedSequence || GetClipboardSequenceNumber() == *expectedSequence) && EmptyClipboard())
        {
            const auto bytes = (text.size() + 1) * sizeof(wchar_t);
            global = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
            if (global)
            {
                auto destination = static_cast<wchar_t*>(GlobalLock(global));
                if (destination)
                {
                    std::copy(text.begin(), text.end(), destination);
                    GlobalUnlock(global);
                    if (SetClipboardData(UnicodeText, global))
                    {
                        global = nullptr;
                        if (writtenSequence) *writtenSequence = GetClipboardSequenceNumber();
                        success = true;
                    }
                }
            }
        }
        if (global) GlobalFree(global);
        CloseClipboard();
        return success;
    }

    bool ClipboardService::HasDropFiles() noexcept
    {
        return IsClipboardFormatAvailable(DropFiles) != FALSE;
    }

    bool ClipboardService::HasDibImage() noexcept
    {
        return IsClipboardFormatAvailable(Dib) || IsClipboardFormatAvailable(DibV5) ||
            IsClipboardFormatAvailable(PngFormat());
    }

    std::optional<std::vector<std::filesystem::path>> ClipboardService::ReadDropFiles(std::uint32_t* sequence) noexcept
    {
        if (!HasDropFiles() || !OpenClipboardWithRetry(ClipboardOwner())) return std::nullopt;
        std::optional<std::vector<std::filesystem::path>> result;
        try
        {
            HDROP drop = static_cast<HDROP>(GetClipboardData(DropFiles));
            if (drop)
            {
                const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
                bool valid = count > 0 && count <= 4096;
                std::vector<std::filesystem::path> paths;
                if (valid) paths.reserve(count);
                for (UINT i = 0; valid && i < count; ++i)
                {
                    const UINT length = DragQueryFileW(drop, i, nullptr, 0);
                    if (!length || length > 32767)
                    {
                        valid = false; break;
                    }
                    std::wstring path(length + 1, L'\0');
                    if (DragQueryFileW(drop, i, path.data(), length + 1) != length)
                    {
                        valid = false; break;
                    }
                    path.resize(length);
                    if (std::filesystem::exists(path)) paths.emplace_back(std::move(path));
                }
                if (valid && !paths.empty()) result.emplace(std::move(paths));
            }
        }
        catch (...)
        {
            result.reset();
        }
        CloseClipboard();
        if (result && sequence) *sequence = GetClipboardSequenceNumber();
        return result;
    }

    std::optional<std::vector<std::uint8_t>> ClipboardService::ReadDib(std::size_t maxBytes) noexcept
    {
        if (!HasDibImage() || !OpenClipboardWithRetry(GetActiveWindow())) return std::nullopt;
        std::optional<std::vector<std::uint8_t>> result;
        std::vector<std::uint8_t> bytes;
        std::vector<std::uint8_t> png;
        if (CopyClipboardFormat(Dib, maxBytes, bytes) && bytes.size() >= 40) result.emplace(std::move(bytes));
        else if (CopyClipboardFormat(DibV5, maxBytes, bytes) && bytes.size() >= 40) result.emplace(std::move(bytes));
        else if (CopyClipboardFormat(PngFormat(), maxBytes, png) && png.size() >= 8)
        {
        }
        CloseClipboard();
        if (!result && !png.empty()) result = ConvertPngToDib(png, maxBytes);
        return result;
    }

    std::optional<std::vector<std::uint8_t>> ClipboardService::ConvertPngToDib(
        std::span<std::uint8_t const> pngBytes, std::size_t maxBytes) noexcept
    {
        try
        {
            if (pngBytes.size() < 8 || pngBytes.size() > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
            using namespace winrt::Windows::Graphics::Imaging;
            using namespace winrt::Windows::Storage::Streams;
            auto stream = InMemoryRandomAccessStream();
            DataWriter writer(stream.GetOutputStreamAt(0));
            writer.WriteBytes(winrt::array_view<std::uint8_t const>(pngBytes.data(), static_cast<std::uint32_t>(pngBytes.size())));
            writer.StoreAsync().get();
            writer.DetachStream();
            stream.FlushAsync().get();
            stream.Seek(0);
            auto decoder = BitmapDecoder::CreateAsync(stream).get();
            const auto width = decoder.PixelWidth();
            const auto height = decoder.PixelHeight();
            const std::uint64_t pixelBytes = static_cast<std::uint64_t>(width) * height * 4;
            if (!width || !height || pixelBytes + 40 > maxBytes || pixelBytes > std::numeric_limits<std::uint32_t>::max())
                return std::nullopt;
            auto pixels = decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Straight,
                                                    BitmapTransform{}, ExifOrientationMode::RespectExifOrientation, ColorManagementMode::DoNotColorManage)
                .get().DetachPixelData();
            if (pixels.size() < pixelBytes) return std::nullopt;
            std::vector<std::uint8_t> dib(static_cast<std::size_t>(40 + pixelBytes));
            WriteU32(dib, 0, 40);
            WriteU32(dib, 4, width);
            WriteU32(dib, 8, height);
            WriteU16(dib, 12, 1);
            WriteU16(dib, 14, 32);
            WriteU32(dib, 16, 0);
            WriteU32(dib, 20, static_cast<std::uint32_t>(pixelBytes));
            const auto rowBytes = static_cast<std::size_t>(width) * 4;
            for (std::size_t y = 0; y < height; ++y)
                std::copy_n(pixels.begin() + (height - 1 - y) * rowBytes, rowBytes, dib.begin() + 40 + y * rowBytes);
            return dib;
        }
        catch (...)
        {
            return std::nullopt;
        }
    }

    std::optional<std::vector<std::uint8_t>> ClipboardService::ConvertDibToPng(
        std::span<std::uint8_t const> dibBytes) noexcept
    {
        try
        {
            if (dibBytes.size() < 40) return std::nullopt;
            const auto header = ReadU32(dibBytes, 0);
            if ((header != 40 && header != 52 && header != 56 && header != 108 && header != 124) || header >= dibBytes.size()) return std::nullopt;
            const auto width = static_cast<std::int32_t>(ReadU32(dibBytes, 4));
            const auto rawHeight = static_cast<std::int32_t>(ReadU32(dibBytes, 8));
            const auto height = std::llabs(static_cast<long long>(rawHeight));
            const auto depth = ReadU16(dibBytes, 14);
            const auto compression = ReadU32(dibBytes, 16);
            if (width <= 0 || height <= 0 || (depth != 1 && depth != 4 && depth != 8 && depth != 16 && depth != 24 && depth != 32) ||
                (compression != 0 && compression != 3 && compression != 6)) return std::nullopt;
            const auto palette = ReadU32(dibBytes, 32);
            if (palette > 256) return std::nullopt;
            const std::uint64_t paletteEntries = palette == 0 && depth <= 8 ? (1ull << depth) : palette;
            const std::uint64_t maskBytes = header == 40 && compression != 0 ? (compression == 6 ? 16 : 12) : 0;
            const std::uint64_t pixelOffset = header + paletteEntries * 4 + maskBytes;
            const std::uint64_t rowBytes = ((static_cast<std::uint64_t>(width) * depth + 31) / 32) * 4;
            if (pixelOffset + rowBytes * static_cast<std::uint64_t>(height) > dibBytes.size()) return std::nullopt;

            std::vector<std::uint8_t> bmp(14 + dibBytes.size());
            bmp[0] = 'B'; bmp[1] = 'M';
            WriteU32(bmp, 2, static_cast<std::uint32_t>(bmp.size()));
            WriteU32(bmp, 10, static_cast<std::uint32_t>(14 + pixelOffset));
            std::copy(dibBytes.begin(), dibBytes.end(), bmp.begin() + 14);
            using namespace winrt::Windows::Graphics::Imaging;
            using namespace winrt::Windows::Storage::Streams;
            auto input = InMemoryRandomAccessStream();
            DataWriter inputWriter(input.GetOutputStreamAt(0));
            inputWriter.WriteBytes(bmp);
            inputWriter.StoreAsync().get();
            inputWriter.DetachStream();
            input.FlushAsync().get();
            input.Seek(0);
            auto decoder = BitmapDecoder::CreateAsync(input).get();
            auto pixels = decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Straight,
                                                    BitmapTransform{}, ExifOrientationMode::IgnoreExifOrientation, ColorManagementMode::DoNotColorManage)
                .get().DetachPixelData();
            auto output = InMemoryRandomAccessStream();
            auto encoder = BitmapEncoder::CreateAsync(BitmapEncoder::PngEncoderId(), output).get();
            encoder.SetPixelData(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Straight,
                                 decoder.PixelWidth(), decoder.PixelHeight(), 96, 96, pixels);
            encoder.FlushAsync().get();
            output.Seek(0);
            const auto length = static_cast<std::uint32_t>(output.Size());
            if (length < 8) return std::nullopt;
            DataReader reader(output.GetInputStreamAt(0));
            reader.LoadAsync(length).get();
            std::vector<std::uint8_t> result(length);
            reader.ReadBytes(result);
            return result;
        }
        catch (...)
        {
            return std::nullopt;
        }
    }

    bool ClipboardService::WriteDropFiles(std::span<std::filesystem::path const> paths,
                                          std::optional<std::uint32_t> expectedSequence, std::uint32_t* writtenSequence) noexcept
    {
        if (paths.empty() || paths.size() > 4096) return false;
        try
        {
            std::wstring names;
            for (auto const& path : paths)
            {
                if (!std::filesystem::exists(path)) continue;
                names.append(std::filesystem::absolute(path).native());
                names.push_back(L'\0');
            }
            if (names.empty()) return false;
            names.push_back(L'\0');
            const auto headerBytes = sizeof(DROPFILES);
            const auto totalBytes = headerBytes + (names.size() * sizeof(wchar_t));
            if (!OpenClipboardWithRetry(ClipboardOwner())) return false;
            bool success = false;
            HGLOBAL global = nullptr;
            if ((!expectedSequence || GetClipboardSequenceNumber() == *expectedSequence) && EmptyClipboard())
            {
                global = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, totalBytes);
                if (global)
                {
                    auto drop = static_cast<DROPFILES*>(GlobalLock(global));
                    if (drop)
                    {
                        drop->pFiles = sizeof(DROPFILES);
                        drop->fWide = TRUE;
                        auto destination = reinterpret_cast<wchar_t*>(reinterpret_cast<std::byte*>(drop) + headerBytes);
                        std::copy(names.begin(), names.end(), destination);
                        GlobalUnlock(global);
                        if (SetClipboardData(DropFiles, global))
                        {
                            global = nullptr;
                            const auto effectFormat = PreferredDropEffectFormat();
                            HGLOBAL effect = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DWORD));
                            if (effect)
                            {
                                if (auto value = static_cast<DWORD*>(GlobalLock(effect)))
                                {
                                    *value = DROPEFFECT_COPY;
                                    GlobalUnlock(effect);
                                    if (!SetClipboardData(effectFormat, effect)) GlobalFree(effect);
                                }
                                else GlobalFree(effect);
                            }
                            if (writtenSequence) *writtenSequence = GetClipboardSequenceNumber();
                            success = true;
                        }
                    }
                }
            }
            if (global) GlobalFree(global);
            CloseClipboard();
            return success;
        }
        catch (...)
        {
            CloseClipboard(); return false;
        }
    }

    std::optional<std::uint32_t> ClipboardService::SetFileOffer(std::uint32_t expectedSequence) noexcept
    {
        const UINT format = FileOfferFormat();
        if (!format || !OpenClipboardWithRetry(ClipboardOwner())) return std::nullopt;

        HGLOBAL global = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 1);
        if (!global)
        {
            CloseClipboard();
            return std::nullopt;
        }
        auto data = static_cast<std::uint8_t*>(GlobalLock(global));
        if (!data)
        {
            GlobalFree(global);
            CloseClipboard();
            return std::nullopt;
        }
        *data = 1;
        GlobalUnlock(global);

        std::optional<std::uint32_t> sequence;
        if (GetClipboardSequenceNumber() == expectedSequence && EmptyClipboard() && SetClipboardData(format, global))
        {
            global = nullptr;
            sequence = GetClipboardSequenceNumber();
        }
        if (global) GlobalFree(global);
        CloseClipboard();
        return sequence;
    }

    bool ClipboardService::IsCurrentFileOffer(std::uint32_t sequence) noexcept
    {
        const UINT format = FileOfferFormat();
        return format && GetClipboardSequenceNumber() == sequence && IsClipboardFormatAvailable(format) != FALSE;
    }

    void ClipboardService::ClearFileOffer(std::uint32_t sequence, std::uint32_t* writtenSequence) noexcept
    {
        const UINT format = FileOfferFormat();
        if (!format || !OpenClipboardWithRetry(ClipboardOwner())) return;
        if (GetClipboardSequenceNumber() == sequence && IsClipboardFormatAvailable(format) && EmptyClipboard() && writtenSequence)
            *writtenSequence = GetClipboardSequenceNumber();
        CloseClipboard();
    }

    bool ClipboardService::WriteDib(std::span<std::uint8_t const> dibBytes, std::uint32_t* writtenSequence) noexcept
    {
        return WriteDib(dibBytes, std::nullopt, writtenSequence);
    }

    bool ClipboardService::WriteDib(std::span<std::uint8_t const> dibBytes,
                                    std::optional<std::uint32_t> expectedSequence, std::uint32_t* writtenSequence) noexcept
    {
        if (dibBytes.size() < 40 || dibBytes.size() > 64 * 1024 * 1024) return false;
        const auto png = ConvertDibToPng(dibBytes);
        if (!OpenClipboardWithRetry(ClipboardOwner())) return false;
        bool success = false;
        HGLOBAL global = nullptr;
        if ((!expectedSequence || GetClipboardSequenceNumber() == *expectedSequence) && EmptyClipboard())
        {
            global = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, dibBytes.size());
            if (global)
            {
                if (auto destination = static_cast<std::uint8_t*>(GlobalLock(global)))
                {
                    std::copy(dibBytes.begin(), dibBytes.end(), destination);
                    GlobalUnlock(global);
                    const auto headerSize = ReadU32(dibBytes, 0);
                    if (SetClipboardData(headerSize == 124 ? DibV5 : Dib, global))
                    {
                        global = nullptr;
                        if (png) WriteClipboardFormat(PngFormat(), *png);
                        if (writtenSequence) *writtenSequence = GetClipboardSequenceNumber();
                        success = true;
                    }
                }
            }
        }
        if (global) GlobalFree(global);
        CloseClipboard();
        return success;
    }

    std::filesystem::path ClipboardService::StagingRootDirectory()
    {
        return std::filesystem::temp_directory_path() / L"Osmium" / L"clipboard-staging";
    }

    bool ClipboardService::IsInsideStagingDirectory(std::filesystem::path const& path) noexcept
    {
        try
        {
            auto candidate = std::filesystem::weakly_canonical(path);
            auto root = std::filesystem::weakly_canonical(StagingRootDirectory());
            auto relative = candidate.lexically_relative(root);
            return !relative.empty() && *relative.begin() != L"..";
        }
        catch (...)
        {
            return false;
        }
    }

    void ClipboardService::CleanupOldStagingDirectories(std::chrono::hours maxAge) noexcept
    {
        try
        {
            const auto root = StagingRootDirectory();
            if (!std::filesystem::is_directory(root)) return;
            const auto cutoff = std::filesystem::file_time_type::clock::now() - maxAge;
            for (auto const& item : std::filesystem::directory_iterator(root))
                if (item.is_directory() && item.last_write_time() < cutoff)
                {
                    std::error_code ignored;
                    std::filesystem::remove_all(item.path(), ignored);
                }
        }
        catch (...)
        {
        }
    }
}

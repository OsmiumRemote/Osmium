module Osmium.Core.LanNames;

import std;

namespace Osmium::Core
{
    namespace
    {
        bool IsFormatCharacter(std::uint32_t value) noexcept
        {
            return value == 0x00AD || (value >= 0x0600 && value <= 0x0605) || value == 0x061C ||
                value == 0x06DD || value == 0x070F || (value >= 0x0890 && value <= 0x0891) ||
                value == 0x08E2 || value == 0x180E || (value >= 0x200B && value <= 0x200F) ||
                (value >= 0x202A && value <= 0x202E) || (value >= 0x2060 && value <= 0x2064) ||
                (value >= 0x2066 && value <= 0x206F) || value == 0xFEFF ||
                (value >= 0xFFF9 && value <= 0xFFFB) || value == 0x110BD || value == 0x110CD ||
                (value >= 0x13430 && value <= 0x1343F) || (value >= 0x1BCA0 && value <= 0x1BCA3) ||
                (value >= 0x1D173 && value <= 0x1D17A) || value == 0xE0001 ||
                (value >= 0xE0020 && value <= 0xE007F);
        }

        bool IsWhitespace(std::uint32_t value) noexcept
        {
            return (value >= 0x0009 && value <= 0x000D) || value == 0x0020 || value == 0x0085 ||
                value == 0x00A0 || value == 0x1680 || (value >= 0x2000 && value <= 0x200A) ||
                value == 0x2028 || value == 0x2029 || value == 0x202F || value == 0x205F || value == 0x3000;
        }

        std::uint32_t NextCodePoint(std::wstring_view text, std::size_t& offset) noexcept
        {
            const auto first = static_cast<std::uint16_t>(text[offset++]);
            if (first >= 0xD800 && first <= 0xDBFF)
            {
                if (offset == text.size()) return 0xFFFD;
                const auto second = static_cast<std::uint16_t>(text[offset]);
                if (second < 0xDC00 || second > 0xDFFF) return 0xFFFD;
                ++offset;
                return 0x10000 + ((first - 0xD800) << 10) + (second - 0xDC00);
            }
            if (first >= 0xDC00 && first <= 0xDFFF) return 0xFFFD;
            return first;
        }

        std::size_t Utf8Length(std::uint32_t value) noexcept
        {
            return value <= 0x7F ? 1 : value <= 0x7FF ? 2 : value <= 0xFFFF ? 3 : 4;
        }

        void AppendUtf8(std::uint32_t value, std::vector<std::byte>& output)
        {
            if (value <= 0x7F) output.push_back(static_cast<std::byte>(value));
            else if (value <= 0x7FF)
            {
                output.push_back(static_cast<std::byte>(0xC0 | (value >> 6)));
                output.push_back(static_cast<std::byte>(0x80 | (value & 0x3F)));
            }
            else if (value <= 0xFFFF)
            {
                output.push_back(static_cast<std::byte>(0xE0 | (value >> 12)));
                output.push_back(static_cast<std::byte>(0x80 | ((value >> 6) & 0x3F)));
                output.push_back(static_cast<std::byte>(0x80 | (value & 0x3F)));
            }
            else
            {
                output.push_back(static_cast<std::byte>(0xF0 | (value >> 18)));
                output.push_back(static_cast<std::byte>(0x80 | ((value >> 12) & 0x3F)));
                output.push_back(static_cast<std::byte>(0x80 | ((value >> 6) & 0x3F)));
                output.push_back(static_cast<std::byte>(0x80 | (value & 0x3F)));
            }
        }

        void AppendWide(std::uint32_t value, std::wstring& output)
        {
            if (value <= 0xFFFF) output.push_back(static_cast<wchar_t>(value));
            else
            {
                const auto adjusted = value - 0x10000;
                output.push_back(static_cast<wchar_t>(0xD800 + (adjusted >> 10)));
                output.push_back(static_cast<wchar_t>(0xDC00 + (adjusted & 0x3FF)));
            }
        }

        std::optional<std::wstring> DecodeUtf8(std::span<std::byte const> bytes)
        {
            std::wstring output;
            for (std::size_t offset = 0; offset < bytes.size();)
            {
                const auto first = std::to_integer<std::uint8_t>(bytes[offset++]);
                std::uint32_t codePoint{};
                std::size_t continuation{};
                std::uint32_t minimum{};
                if (first <= 0x7F) codePoint = first;
                else if (first >= 0xC2 && first <= 0xDF) { codePoint = first & 0x1F; continuation = 1; minimum = 0x80; }
                else if (first >= 0xE0 && first <= 0xEF) { codePoint = first & 0x0F; continuation = 2; minimum = 0x800; }
                else if (first >= 0xF0 && first <= 0xF4) { codePoint = first & 0x07; continuation = 3; minimum = 0x10000; }
                else return std::nullopt;

                if (continuation > bytes.size() - offset) return std::nullopt;
                for (std::size_t i = 0; i < continuation; ++i)
                {
                    const auto next = std::to_integer<std::uint8_t>(bytes[offset++]);
                    if ((next & 0xC0) != 0x80) return std::nullopt;
                    codePoint = (codePoint << 6) | (next & 0x3F);
                }
                if (codePoint < minimum || codePoint > 0x10FFFF ||
                    (codePoint >= 0xD800 && codePoint <= 0xDFFF)) return std::nullopt;
                AppendWide(codePoint, output);
            }
            return output;
        }
    }

    std::wstring SanitizeLanName(std::wstring_view name)
    {
        std::vector<std::uint32_t> codePoints;
        codePoints.reserve(std::min(name.size(), MaxLanNameBytes));
        std::size_t bytes{};
        for (std::size_t offset = 0; offset < name.size();)
        {
            const auto value = NextCodePoint(name, offset);
            if (value <= 0x1F || (value >= 0x7F && value <= 0x9F) || value == 0x2028 || value == 0x2029 ||
                IsFormatCharacter(value)) continue;
            const auto length = Utf8Length(value);
            if (bytes + length > MaxLanNameBytes) break;
            codePoints.push_back(value);
            bytes += length;
        }
        while (!codePoints.empty() && IsWhitespace(codePoints.front())) codePoints.erase(codePoints.begin());
        while (!codePoints.empty() && IsWhitespace(codePoints.back())) codePoints.pop_back();

        std::wstring result;
        for (const auto value : codePoints) AppendWide(value, result);
        return result.empty() ? L"Osmium" : result;
    }

    std::vector<std::byte> EncodeLanName(std::wstring_view name)
    {
        const auto sanitized = SanitizeLanName(name);
        std::vector<std::byte> output;
        output.reserve(MaxLanNameBytes);
        for (std::size_t offset = 0; offset < sanitized.size();)
            AppendUtf8(NextCodePoint(sanitized, offset), output);
        return output;
    }

    std::optional<std::wstring> DecodeLanName(std::span<std::byte const> bytes)
    {
        if (bytes.empty() || bytes.size() > MaxLanNameBytes) return std::nullopt;
        const auto decoded = DecodeUtf8(bytes);
        if (!decoded) return std::nullopt;
        return SanitizeLanName(*decoded);
    }
}

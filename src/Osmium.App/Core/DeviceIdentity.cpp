module;

#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>

module Osmium.Core.DeviceIdentity;

import std;
namespace Osmium::Core
{
    namespace
    {
        std::vector<std::uint8_t> RandomBytes(std::size_t count)
        {
            std::vector<std::uint8_t> result(count);
            if (BCryptGenRandom(nullptr, result.data(), static_cast<ULONG>(result.size()),
                BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) throw std::runtime_error("Cryptographic random generation failed");
            return result;
        }

        std::wstring Base64Url(std::span<std::uint8_t const> bytes)
        {
            DWORD chars = 0;
            if (!CryptBinaryToStringW(bytes.data(), static_cast<DWORD>(bytes.size()),
                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &chars)) throw std::runtime_error("Base64 encoding failed");
            std::wstring value(chars, L'\0');
            if (!CryptBinaryToStringW(bytes.data(), static_cast<DWORD>(bytes.size()),
                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, value.data(), &chars)) throw std::runtime_error("Base64 encoding failed");
            while (!value.empty() && (value.back() == L'\0' || value.back() == L'=')) value.pop_back();
            std::replace(value.begin(), value.end(), L'+', L'-');
            std::replace(value.begin(), value.end(), L'/', L'_');
            return value;
        }
    }

    std::wstring DeviceIdentity::NormalizeDeviceId(std::wstring_view input)
    {
        std::wstring digits;
        digits.reserve(input.size());
        for (wchar_t value : input) if (value >= L'0' && value <= L'9') digits.push_back(value);
        return digits;
    }

    std::wstring DeviceIdentity::FormatDeviceId(std::wstring_view raw)
    {
        auto digits = NormalizeDeviceId(raw);
        if (digits.size() != 9) return digits;
        digits.insert(6, 1, L' ');
        digits.insert(3, 1, L' ');
        return digits;
    }

    std::wstring DeviceIdentity::FormattedDeviceId() const { return FormatDeviceId(deviceId); }

    std::wstring DeviceIdentity::GenerateDeviceId()
    {
        constexpr std::uint32_t range = 900000000;
        constexpr std::uint64_t limit = ((std::uint64_t{1} << 32) / range) * range;
        for (;;)
        {
            const auto bytes = RandomBytes(sizeof(std::uint32_t));
            const std::uint32_t random = static_cast<std::uint32_t>(bytes[0]) |
                static_cast<std::uint32_t>(bytes[1]) << 8 | static_cast<std::uint32_t>(bytes[2]) << 16 |
                static_cast<std::uint32_t>(bytes[3]) << 24;
            if (random < limit) return std::to_wstring(100000000 + random % range);
        }
    }

    std::wstring DeviceIdentity::GenerateDeviceSecret()
    {
        const auto bytes = RandomBytes(32);
        return Base64Url(bytes);
    }

    std::wstring DeviceIdentity::GenerateAccessCode(std::size_t length)
    {
        constexpr wchar_t alphabet[] = L"23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
        static_assert(std::size(alphabet) - 1 == 32);
        const auto bytes = RandomBytes(length);
        std::wstring code;
        code.reserve(length);
        for (const auto value : bytes) code.push_back(alphabet[value & 31]);
        return code;
    }

    void DeviceIdentity::EnsureValid()
    {
        deviceId = NormalizeDeviceId(deviceId);
        if (deviceId.size() != 9) deviceId = GenerateDeviceId();
        if (deviceSecret.size() < 16) deviceSecret = GenerateDeviceSecret();
        if (deviceName.empty())
        {
            wchar_t name[MAX_COMPUTERNAME_LENGTH + 1]{};
            DWORD size = ARRAYSIZE(name);
            if (GetComputerNameW(name, &size)) deviceName.assign(name, size);
        }
        if (deviceName.empty()) deviceName = L"Windows device";
        if (temporaryAccessCode.empty()) temporaryAccessCode = GenerateAccessCode();
    }
}

module;

#undef GetObject

module Osmium.Core.AccountModels;

import std;
import winrt.Windows.Data.Json;

namespace Osmium::Core
{
    AccountApiResult ParseAccountResponse(unsigned statusCode, std::wstring_view jsonBody,
        std::optional<unsigned long long> retryAfterSeconds)
    {
        AccountApiResult result{};
        result.httpStatusCode = statusCode;
        result.retryAfterSeconds = retryAfterSeconds;
        if (statusCode == 0)
        {
            result.code = OsmiumErrorCode::NetworkError;
            return result;
        }
        try
        {
            const auto envelope = winrt::Windows::Data::Json::JsonObject::Parse(winrt::hstring(jsonBody));
            if (!envelope.HasKey(L"ok") || !envelope.HasKey(L"code"))
            {
                result.code = statusCode >= 500 ? OsmiumErrorCode::UpstreamError : OsmiumErrorCode::InvalidResponse;
                return result;
            }
            const auto ok = envelope.GetNamedValue(L"ok");
            const auto code = envelope.GetNamedValue(L"code");
            if (ok.ValueType() != winrt::Windows::Data::Json::JsonValueType::Boolean ||
                code.ValueType() != winrt::Windows::Data::Json::JsonValueType::Number)
            {
                result.code = OsmiumErrorCode::InvalidResponse;
                return result;
            }
            const double numericCode = code.GetNumber();
            if (!std::isfinite(numericCode) || numericCode < std::numeric_limits<int>::min() ||
                numericCode > std::numeric_limits<int>::max())
            {
                result.code = OsmiumErrorCode::InvalidResponse;
                return result;
            }
            result.ok = ok.GetBoolean();
            result.code = static_cast<int>(numericCode);
            if (envelope.HasKey(L"data")) result.data = envelope.GetNamedValue(L"data");
            if (result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
            {
                const auto data = result.data.GetObject();
                if (!result.retryAfterSeconds && data.HasKey(L"retry_after"))
                {
                    const auto retry = data.GetNamedValue(L"retry_after");
                    if (retry.ValueType() == winrt::Windows::Data::Json::JsonValueType::Number)
                    {
                        const double seconds = retry.GetNumber();
                        if (std::isfinite(seconds) && seconds > 0 && seconds <= std::numeric_limits<unsigned long long>::max())
                            result.retryAfterSeconds = static_cast<unsigned long long>(seconds);
                    }
                }
                if (statusCode == 202 && result.code == OsmiumErrorCode::CaptchaRequired)
                {
                    result.challenge = result.data;
                    result.ok = false;
                }
                if (result.code == OsmiumErrorCode::TwoFaRequired)
                {
                    result.twoFaChallenge = result.data;
                    result.ok = false;
                    if (data.HasKey(L"two_fa_token"))
                    {
                        const auto token = data.GetNamedValue(L"two_fa_token");
                        if (token.ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                            result.twoFaToken = token.GetString();
                    }
                }
            }
            return result;
        }
        catch (winrt::hresult_error const&)
        {
            result.code = jsonBody.empty() ?
                (statusCode >= 500 ? OsmiumErrorCode::UpstreamError : OsmiumErrorCode::InvalidResponse) :
                OsmiumErrorCode::ParseError;
            return result;
        }
    }

    std::optional<std::wstring> FlexibleTimestampString(std::wstring_view jsonValue)
    {
        try
        {
            const auto value = winrt::Windows::Data::Json::JsonValue::Parse(winrt::hstring(jsonValue));
            switch (value.ValueType())
            {
                case winrt::Windows::Data::Json::JsonValueType::Null:
                    return std::nullopt;
                case winrt::Windows::Data::Json::JsonValueType::String:
                    return std::wstring(value.GetString());
                case winrt::Windows::Data::Json::JsonValueType::Number:
                {
                    const double number = value.GetNumber();
                    if (!std::isfinite(number) || number > static_cast<double>(std::numeric_limits<std::int64_t>::max()) ||
                        number < static_cast<double>(std::numeric_limits<std::int64_t>::min())) return std::nullopt;
                    return std::to_wstring(static_cast<std::int64_t>(number));
                }
                default:
                    return std::nullopt;
            }
        }
        catch (winrt::hresult_error const&)
        {
            return std::nullopt;
        }
    }
}

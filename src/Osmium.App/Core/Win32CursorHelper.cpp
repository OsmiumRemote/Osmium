module;

#include <windows.h>
#include <roapi.h>
#include <winstring.h>

module Osmium.Core.Win32CursorHelper;

import std;
import winrt_base;
import winrt.Microsoft.UI.Input;

namespace Osmium::Core
{
    namespace
    {
        constexpr wchar_t InputCursorRuntimeClass[] = L"Microsoft.UI.Input.InputCursor";
        constexpr GUID InputCursorStaticsInteropId{0xac6f5065, 0x90c4, 0x46ce, {0xbe, 0xb7, 0x05, 0xe1, 0x38, 0xe5, 0x41, 0x17}};

        HCURSOR CreateMirroredArrow()
        {
            HCURSOR source = LoadCursorW(nullptr, IDC_ARROW);
            if (!source) return nullptr;
            ICONINFO sourceInfo{};
            if (!GetIconInfo(source, &sourceInfo)) return nullptr;
            HDC dc = GetDC(nullptr);
            HBITMAP color = nullptr;
            HBITMAP mask = nullptr;
            HCURSOR result = nullptr;
            BITMAP sourceBitmap{};
            BITMAP sourceMask{};
            int width{}, maskHeight{}, colorHeight{};
            if (!dc || !sourceInfo.hbmMask || !GetObjectW(sourceInfo.hbmMask, sizeof(sourceMask), &sourceMask)) goto cleanup;
            width = sourceMask.bmWidth;
            maskHeight = std::abs(sourceMask.bmHeight);
            if (sourceInfo.hbmColor)
            {
                if (!GetObjectW(sourceInfo.hbmColor, sizeof(sourceBitmap), &sourceBitmap)) goto cleanup;
                width = sourceBitmap.bmWidth;
                colorHeight = std::abs(sourceBitmap.bmHeight);
            }
            if (width <= 0 || width > 256 || maskHeight <= 0 || maskHeight > 512 || colorHeight > 256) goto cleanup;

            {
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = width;
                info.bmiHeader.biHeight = -maskHeight;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 1;
                info.bmiHeader.biCompression = BI_RGB;
                info.bmiColors[0].rgbReserved = 0;
                info.bmiColors[1].rgbRed = info.bmiColors[1].rgbGreen = info.bmiColors[1].rgbBlue = 255;
                const int sourceStride = ((width + 31) / 32) * 4;
                const int destinationStride = ((width + 15) / 16) * 2;
                std::vector<std::byte> sourceBits(static_cast<std::size_t>(sourceStride) * maskHeight);
                std::vector<std::byte> destinationBits(static_cast<std::size_t>(destinationStride) * maskHeight);
                if (!GetDIBits(dc, sourceInfo.hbmMask, 0, maskHeight, sourceBits.data(), &info, DIB_RGB_COLORS)) goto cleanup;
                for (int y = 0; y < maskHeight; ++y)
                    for (int x = 0; x < width; ++x)
                    {
                        const int sourceX = width - 1 - x;
                        const auto sourceByte = std::to_integer<unsigned char>(sourceBits[y * sourceStride + sourceX / 8]);
                        if ((sourceByte >> (7 - (sourceX & 7))) & 1)
                            destinationBits[y * destinationStride + x / 8] |= static_cast<std::byte>(1u << (7 - (x & 7)));
                    }
                mask = CreateBitmap(width, maskHeight, 1, 1, destinationBits.data());
                if (!mask) goto cleanup;
            }

            if (sourceInfo.hbmColor)
            {
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = width;
                info.bmiHeader.biHeight = -colorHeight;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * colorHeight);
                if (!GetDIBits(dc, sourceInfo.hbmColor, 0, colorHeight, pixels.data(), &info, DIB_RGB_COLORS)) goto cleanup;
                void* bits{};
                color = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (!color || !bits) goto cleanup;
                auto* output = static_cast<std::uint32_t*>(bits);
                for (int y = 0; y < colorHeight; ++y)
                    for (int x = 0; x < width; ++x)
                        output[y * width + x] = pixels[y * width + (width - 1 - x)];
            }

            {
                ICONINFO info{};
                info.fIcon = FALSE;
                info.xHotspot = static_cast<DWORD>(std::clamp(width - 1 - static_cast<int>(sourceInfo.xHotspot), 0, width - 1));
                info.yHotspot = sourceInfo.yHotspot;
                info.hbmMask = mask;
                info.hbmColor = color;
                result = static_cast<HCURSOR>(CreateIconIndirect(&info));
            }

        cleanup:
            if (color) DeleteObject(color);
            if (mask) DeleteObject(mask);
            if (dc) ReleaseDC(nullptr, dc);
            if (sourceInfo.hbmColor) DeleteObject(sourceInfo.hbmColor);
            if (sourceInfo.hbmMask) DeleteObject(sourceInfo.hbmMask);
            return result;
        }

        winrt::Microsoft::UI::Input::InputCursor CreateInputCursor(HCURSOR cursor)
        {
            HSTRING className{};
            winrt::check_hresult(WindowsCreateString(InputCursorRuntimeClass, static_cast<UINT32>(std::size(InputCursorRuntimeClass) - 1), &className));
            winrt::com_ptr<IInspectable> factory;
            const HRESULT activation = RoGetActivationFactory(className, InputCursorStaticsInteropId, factory.put_void());
            WindowsDeleteString(className);
            winrt::check_hresult(activation);
            auto** vtable = *reinterpret_cast<void***>(factory.get());
            using CreateFromHCursor = HRESULT(STDMETHODCALLTYPE*)(void*, HCURSOR, IInspectable**);
            auto create = reinterpret_cast<CreateFromHCursor>(vtable[6]);
            IInspectable* result{};
            winrt::check_hresult(create(factory.get(), cursor, &result));
            return winrt::Microsoft::UI::Input::InputCursor{result, winrt::take_ownership_from_abi};
        }
    }

    bool TryCreateMirroredSystemArrowCursor(void** cursorHandle, std::optional<winrt::Microsoft::UI::Input::InputCursor>* inputCursor) noexcept
    {
        if (!cursorHandle || !inputCursor) return false;
        *cursorHandle = nullptr;
        inputCursor->reset();
        HCURSOR cursor = CreateMirroredArrow();
        if (!cursor) return false;
        try
        {
            *inputCursor = CreateInputCursor(cursor);
            *cursorHandle = cursor;
            return true;
        }
        catch (...)
        {
            DestroyCursor(cursor);
            return false;
        }
    }

    void DestroyCursorHandle(void* cursorHandle) noexcept
    {
        if (cursorHandle) DestroyCursor(static_cast<HCURSOR>(cursorHandle));
    }
}

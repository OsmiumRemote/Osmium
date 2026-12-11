#pragma once

import winrt_base;
#include "ViewModels/FileTransferEntryRow.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct FileTransferEntryRow : FileTransferEntryRowT<FileTransferEntryRow>
    {
        FileTransferEntryRow(hstring const& name, bool isDirectory, hstring const& sizeText, hstring const& modifiedText)
            : m_name(name), m_sizeText(sizeText), m_modifiedText(modifiedText), m_isDirectory(isDirectory) {}
        hstring Name() const { return m_name; }
        bool IsDirectory() const noexcept { return m_isDirectory; }
        hstring Glyph() const { return m_isDirectory ? L"\uE8B7" : L"\uE8A5"; }
        hstring SizeText() const { return m_sizeText; }
        hstring ModifiedText() const { return m_modifiedText; }

    private:
        hstring m_name, m_sizeText, m_modifiedText;
        bool m_isDirectory{};
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct FileTransferEntryRow : FileTransferEntryRowT<FileTransferEntryRow, implementation::FileTransferEntryRow> {};
}

export module Osmium.Core.QrCodeEncoder;

import std;

export namespace Osmium::Core
{
    struct QrCode final
    {
        int Size{};
        std::vector<std::uint8_t> Modules;
        bool Dark(int x, int y) const noexcept;
    };

    class QrCodeEncoder final
    {
    public:
        static QrCode EncodeUtf8(std::string_view text);
    };
}

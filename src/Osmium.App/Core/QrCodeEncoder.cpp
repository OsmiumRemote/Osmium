module Osmium.Core.QrCodeEncoder;

import std;

namespace Osmium::Core
{
    namespace
    {
        constexpr std::array<int, 21> EccPerBlockM{0,10,16,26,18,24,16,18,22,22,26,30,22,22,24,24,28,28,26,26,26};
        constexpr std::array<int, 21> BlocksM{0,1,1,1,2,2,4,4,4,5,5,5,8,9,9,10,10,11,13,14,16};

        struct Grid final
        {
            int size{};
            std::vector<std::uint8_t> modules;
            std::vector<std::uint8_t> function;
            explicit Grid(int dimension) : size(dimension), modules(static_cast<std::size_t>(dimension * dimension)),
                function(static_cast<std::size_t>(dimension * dimension)) { }
            std::size_t At(int x, int y) const noexcept { return static_cast<std::size_t>(y * size + x); }
            bool Get(int x, int y) const noexcept { return modules[At(x, y)] != 0; }
            void Set(int x, int y, bool value) noexcept { modules[At(x, y)] = value ? 1 : 0; }
            bool IsFunction(int x, int y) const noexcept { return function[At(x, y)] != 0; }
            void SetFunction(int x, int y, bool value) noexcept
            {
                Set(x, y, value);
                function[At(x, y)] = 1;
            }
        };

        void AppendBits(std::vector<std::uint8_t>& bits, int value, int length)
        {
            for (int i = length - 1; i >= 0; --i) bits.push_back(static_cast<std::uint8_t>((value >> i) & 1));
        }

        int RawDataModules(int version)
        {
            int result = (16 * version + 128) * version + 64;
            if (version >= 2)
            {
                const int align = version / 7 + 2;
                result -= (25 * align - 10) * align - 55;
                if (version >= 7) result -= 36;
            }
            return result;
        }

        int DataCodewords(int version) { return RawDataModules(version) / 8 - EccPerBlockM[version] * BlocksM[version]; }

        int SelectVersion(std::size_t byteCount)
        {
            for (int version = 1; version <= 20; ++version)
            {
                const int capacity = DataCodewords(version) * 8;
                const int countBits = version <= 9 ? 8 : 16;
                if (4 + countBits + static_cast<int>(byteCount) * 8 <= capacity) return version;
            }
            throw std::length_error("QR payload exceeds Version 20-M capacity");
        }

        std::vector<std::uint8_t> BuildDataCodewords(std::string_view data, int version)
        {
            const int capacity = DataCodewords(version) * 8;
            std::vector<std::uint8_t> bits;
            bits.reserve(capacity);
            AppendBits(bits, 0b0100, 4);
            AppendBits(bits, static_cast<int>(data.size()), version <= 9 ? 8 : 16);
            for (unsigned char value : data) AppendBits(bits, value, 8);
            AppendBits(bits, 0, std::min(4, capacity - static_cast<int>(bits.size())));
            AppendBits(bits, 0, (8 - static_cast<int>(bits.size() % 8)) % 8);
            for (int pad = 0; static_cast<int>(bits.size()) < capacity; ++pad) AppendBits(bits, (pad & 1) ? 0x11 : 0xEC, 8);
            std::vector<std::uint8_t> result(static_cast<std::size_t>(capacity / 8));
            for (std::size_t i = 0; i < bits.size(); ++i)
                if (bits[i]) result[i >> 3] |= static_cast<std::uint8_t>(1 << (7 - (i & 7)));
            return result;
        }

        std::uint8_t GfMultiply(std::uint8_t x, std::uint8_t y)
        {
            int z = 0;
            for (int i = 7; i >= 0; --i)
            {
                z = (z << 1) ^ ((z >> 7) * 0x11D);
                z ^= ((y >> i) & 1) * x;
            }
            return static_cast<std::uint8_t>(z);
        }

        std::vector<std::uint8_t> RsDivisor(int degree)
        {
            std::vector<std::uint8_t> result(static_cast<std::size_t>(degree));
            result[degree - 1] = 1;
            int root = 1;
            for (int i = 0; i < degree; ++i)
            {
                for (int j = 0; j < degree; ++j)
                {
                    result[j] = GfMultiply(result[j], static_cast<std::uint8_t>(root));
                    if (j + 1 < degree) result[j] ^= result[j + 1];
                }
                root = GfMultiply(static_cast<std::uint8_t>(root), 0x02);
            }
            return result;
        }

        std::vector<std::uint8_t> RsRemainder(std::span<std::uint8_t const> data, std::span<std::uint8_t const> divisor)
        {
            std::vector<std::uint8_t> result(divisor.size());
            for (auto value : data)
            {
                const auto factor = static_cast<std::uint8_t>(value ^ result[0]);
                std::move(result.begin() + 1, result.end(), result.begin());
                result.back() = 0;
                for (std::size_t i = 0; i < result.size(); ++i) result[i] ^= GfMultiply(divisor[i], factor);
            }
            return result;
        }

        std::vector<std::uint8_t> AddErrorCorrection(std::span<std::uint8_t const> data, int version)
        {
            const int blocks = BlocksM[version], eccLength = EccPerBlockM[version];
            const int total = RawDataModules(version) / 8;
            const int shortBlocks = blocks - (total % blocks);
            const int shortLength = total / blocks;
            const auto divisor = RsDivisor(eccLength);
            std::vector<std::vector<std::uint8_t>> dataBlocks(static_cast<std::size_t>(blocks));
            std::vector<std::vector<std::uint8_t>> eccBlocks(static_cast<std::size_t>(blocks));
            std::size_t offset = 0;
            for (int i = 0; i < blocks; ++i)
            {
                const int length = shortLength - eccLength + (i < shortBlocks ? 0 : 1);
                dataBlocks[i].assign(data.begin() + offset, data.begin() + offset + length);
                offset += static_cast<std::size_t>(length);
                eccBlocks[i] = RsRemainder(dataBlocks[i], divisor);
            }
            std::vector<std::uint8_t> result;
            result.reserve(total);
            const int maxLength = shortLength - eccLength + (shortBlocks < blocks ? 1 : 0);
            for (int i = 0; i < maxLength; ++i)
                for (int b = 0; b < blocks; ++b)
                    if (i < static_cast<int>(dataBlocks[b].size())) result.push_back(dataBlocks[b][i]);
            for (int i = 0; i < eccLength; ++i)
                for (int b = 0; b < blocks; ++b) result.push_back(eccBlocks[b][i]);
            return result;
        }

        void DrawFinder(Grid& grid, int cx, int cy)
        {
            for (int dy = -4; dy <= 4; ++dy)
                for (int dx = -4; dx <= 4; ++dx)
                {
                    const int x = cx + dx, y = cy + dy;
                    if (x < 0 || x >= grid.size || y < 0 || y >= grid.size) continue;
                    const int distance = std::max(std::abs(dx), std::abs(dy));
                    grid.SetFunction(x, y, distance != 2 && distance != 4);
                }
        }

        void DrawAlignment(Grid& grid, int cx, int cy)
        {
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    grid.SetFunction(cx + dx, cy + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
        }

        std::vector<int> AlignmentPositions(int version)
        {
            if (version == 1) return {};
            const int count = version / 7 + 2;
            const int step = ((version * 4 + count * 2 + 1) / (count * 2 - 2)) * 2;
            std::vector<int> result(static_cast<std::size_t>(count));
            result[0] = 6;
            for (int i = count - 1, pos = version * 4 + 10; i >= 1; --i, pos -= step) result[i] = pos;
            return result;
        }

        void DrawFunctionPatterns(Grid& grid, int version)
        {
            for (int i = 0; i < grid.size; ++i)
            {
                grid.SetFunction(6, i, (i & 1) == 0);
                grid.SetFunction(i, 6, (i & 1) == 0);
            }
            DrawFinder(grid, 3, 3);
            DrawFinder(grid, grid.size - 4, 3);
            DrawFinder(grid, 3, grid.size - 4);
            const auto align = AlignmentPositions(version);
            for (std::size_t i = 0; i < align.size(); ++i)
                for (std::size_t j = 0; j < align.size(); ++j)
                {
                    if ((i == 0 && j == 0) || (i == 0 && j + 1 == align.size()) || (i + 1 == align.size() && j == 0)) continue;
                    DrawAlignment(grid, align[i], align[j]);
                }
            for (int i = 0; i <= 5; ++i) grid.SetFunction(8, i, false);
            grid.SetFunction(8, 7, false); grid.SetFunction(8, 8, false); grid.SetFunction(7, 8, false);
            for (int i = 0; i <= 5; ++i) grid.SetFunction(5 - i, 8, false);
            for (int i = 0; i < 8; ++i) grid.SetFunction(grid.size - 1 - i, 8, false);
            for (int i = 0; i < 7; ++i) grid.SetFunction(8, grid.size - 7 + i, false);
            grid.SetFunction(8, grid.size - 8, true);
            if (version >= 7)
                for (int i = 0; i < 18; ++i)
                {
                    const int a = grid.size - 11 + i % 3, b = i / 3;
                    grid.SetFunction(a, b, false); grid.SetFunction(b, a, false);
                }
        }

        void DrawCodewords(Grid& grid, std::span<std::uint8_t const> codewords)
        {
            int bit = 0;
            const int totalBits = static_cast<int>(codewords.size() * 8);
            for (int right = grid.size - 1; right >= 1; right -= 2)
            {
                if (right == 6) right = 5;
                const bool upward = ((right + 1) & 2) == 0;
                for (int vertical = 0; vertical < grid.size; ++vertical)
                {
                    const int y = upward ? grid.size - 1 - vertical : vertical;
                    for (int j = 0; j < 2; ++j)
                    {
                        const int x = right - j;
                        if (grid.IsFunction(x, y)) continue;
                        bool dark = false;
                        if (bit < totalBits)
                        {
                            dark = ((codewords[bit >> 3] >> (7 - (bit & 7))) & 1) != 0;
                            ++bit;
                        }
                        grid.Set(x, y, dark);
                    }
                }
            }
        }

        bool MaskBit(int mask, int x, int y)
        {
            const int product = x * y;
            switch (mask)
            {
            case 0: return ((x + y) & 1) == 0;
            case 1: return (y & 1) == 0;
            case 2: return x % 3 == 0;
            case 3: return (x + y) % 3 == 0;
            case 4: return (((y / 2) + (x / 3)) & 1) == 0;
            case 5: return product % 2 + product % 3 == 0;
            case 6: return ((product % 2 + product % 3) & 1) == 0;
            case 7: return (((x + y) % 2 + product % 3) & 1) == 0;
            default: return false;
            }
        }

        void ApplyMask(Grid& grid, int mask)
        {
            for (int y = 0; y < grid.size; ++y)
                for (int x = 0; x < grid.size; ++x)
                    if (!grid.IsFunction(x, y) && MaskBit(mask, x, y)) grid.Set(x, y, !grid.Get(x, y));
        }

        void DrawFormatBits(Grid& grid, int mask)
        {
            const int data = mask;
            int remainder = data;
            for (int i = 0; i < 10; ++i) remainder = (remainder << 1) ^ ((remainder >> 9) * 0x537);
            const int bits = ((data << 10) | remainder) ^ 0x5412;
            for (int i = 0; i <= 5; ++i) grid.Set(8, i, (bits >> i) & 1);
            grid.Set(8, 7, (bits >> 6) & 1); grid.Set(8, 8, (bits >> 7) & 1); grid.Set(7, 8, (bits >> 8) & 1);
            for (int i = 9; i < 15; ++i) grid.Set(14 - i, 8, (bits >> i) & 1);
            for (int i = 0; i < 8; ++i) grid.Set(grid.size - 1 - i, 8, (bits >> i) & 1);
            for (int i = 8; i < 15; ++i) grid.Set(8, grid.size - 15 + i, (bits >> i) & 1);
            grid.Set(8, grid.size - 8, true);
        }

        void DrawVersionBits(Grid& grid, int version)
        {
            int remainder = version;
            for (int i = 0; i < 12; ++i) remainder = (remainder << 1) ^ ((remainder >> 11) * 0x1F25);
            const int bits = (version << 12) | remainder;
            for (int i = 0; i < 18; ++i)
            {
                const bool bit = ((bits >> i) & 1) != 0;
                const int a = grid.size - 11 + i % 3, b = i / 3;
                grid.Set(b, a, bit); grid.Set(a, b, bit);
            }
        }

        void AddFinderHistory(int length, std::array<int, 7>& history)
        {
            std::move_backward(history.begin(), history.end() - 1, history.end());
            history[0] = length;
        }

        bool FinderPenaltyMatch(std::array<int, 7> const& history)
        {
            const int n = history[1];
            return n > 0 && history[2] == n && history[3] == 3 * n && history[4] == n && history[5] == n &&
                (history[0] >= 4 * n || history[6] >= 4 * n);
        }

        std::int64_t Penalty(Grid const& grid)
        {
            std::int64_t penalty = 0;
            for (int axis = 0; axis < 2; ++axis)
                for (int a = 0; a < grid.size; ++a)
                {
                    bool runColor = false;
                    int runLength = 0;
                    std::array<int, 7> history{};
                    for (int b = 0; b < grid.size; ++b)
                    {
                        const bool value = axis == 0 ? grid.Get(b, a) : grid.Get(a, b);
                        if (value == runColor)
                        {
                            if (++runLength == 5) penalty += 3;
                            else if (runLength > 5) ++penalty;
                        }
                        else
                        {
                            AddFinderHistory(runLength, history);
                            if (!runColor && FinderPenaltyMatch(history)) penalty += 40;
                            runColor = value;
                            runLength = 1;
                        }
                    }
                    AddFinderHistory(runLength, history);
                    if (!runColor && FinderPenaltyMatch(history)) penalty += 40;
                }
            for (int y = 0; y < grid.size - 1; ++y)
                for (int x = 0; x < grid.size - 1; ++x)
                {
                    const bool color = grid.Get(x, y);
                    if (color == grid.Get(x + 1, y) && color == grid.Get(x, y + 1) && color == grid.Get(x + 1, y + 1)) penalty += 3;
                }
            int dark{};
            for (auto value : grid.modules) dark += value != 0;
            const int total = grid.size * grid.size;
            const int k = (std::abs(dark * 20 - total * 10) + total - 1) / total - 1;
            if (k > 0) penalty += k * 10;
            return penalty;
        }
    }

    bool QrCode::Dark(int x, int y) const noexcept
    {
        return x >= 0 && y >= 0 && x < Size && y < Size && Modules[static_cast<std::size_t>(y * Size + x)] != 0;
    }

    QrCode QrCodeEncoder::EncodeUtf8(std::string_view text)
    {
        const int version = SelectVersion(text.size());
        Grid base(version * 4 + 17);
        const auto data = BuildDataCodewords(text, version);
        const auto codewords = AddErrorCorrection(data, version);
        DrawFunctionPatterns(base, version);
        DrawCodewords(base, codewords);
        std::int64_t bestPenalty = std::numeric_limits<std::int64_t>::max();
        Grid best = base;
        for (int mask = 0; mask < 8; ++mask)
        {
            Grid candidate = base;
            ApplyMask(candidate, mask);
            DrawFormatBits(candidate, mask);
            if (version >= 7) DrawVersionBits(candidate, version);
            const auto penalty = Penalty(candidate);
            if (penalty < bestPenalty) { bestPenalty = penalty; best = std::move(candidate); }
        }
        return {best.size, std::move(best.modules)};
    }
}

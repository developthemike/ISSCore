#include "png.hpp"

#include <algorithm>
#include <array>
#include <fstream>

namespace iss {

namespace {

uint32_t crc32(const std::vector<uint8_t>& bytes)
{
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int bit = 0; bit < 8; ++bit)
                c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t crc = ~0u;
    for (const uint8_t b : bytes)
        crc = table[(crc ^ b) & 255] ^ crc >> 8;
    return ~crc;
}

void append_be32(std::vector<uint8_t>& out, uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<uint8_t>(value >> shift));
}

void write_chunk(std::ofstream& file, const char* type, const std::vector<uint8_t>& data)
{
    std::vector<uint8_t> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    std::vector<uint8_t> chunk;
    append_be32(chunk, static_cast<uint32_t>(data.size()));
    chunk.insert(chunk.end(), body.begin(), body.end());
    append_be32(chunk, crc32(body));
    file.write(reinterpret_cast<const char*>(chunk.data()), static_cast<std::streamsize>(chunk.size()));
}

}  // namespace

bool write_png(const std::string& path, int width, int height, const std::vector<uint8_t>& rgb)
{
    const size_t row = static_cast<size_t>(width) * 3;

    // The rows, each after a byte saying "not filtered", in a zlib stream of stored blocks.
    std::vector<uint8_t> raw;
    raw.reserve((row + 1) * static_cast<size_t>(height));
    for (size_t y = 0; y < static_cast<size_t>(height); ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgb.begin() + static_cast<std::ptrdiff_t>(y * row),
                   rgb.begin() + static_cast<std::ptrdiff_t>((y + 1) * row));
    }
    std::vector<uint8_t> zlib = {0x78, 0x01};
    for (size_t at = 0; at < raw.size();) {
        const size_t size = std::min<size_t>(65535, raw.size() - at);
        zlib.push_back(at + size == raw.size());  // the last block?
        for (const size_t field : {size, ~size}) {
            zlib.push_back(static_cast<uint8_t>(field));
            zlib.push_back(static_cast<uint8_t>(field >> 8));
        }
        zlib.insert(zlib.end(), raw.begin() + static_cast<std::ptrdiff_t>(at),
                    raw.begin() + static_cast<std::ptrdiff_t>(at + size));
        at += size;
    }
    uint32_t a = 1, b = 0;
    for (const uint8_t value : raw) {
        a = (a + value) % 65521;
        b = (b + a) % 65521;
    }
    append_be32(zlib, b << 16 | a);

    std::vector<uint8_t> header;
    append_be32(header, static_cast<uint32_t>(width));
    append_be32(header, static_cast<uint32_t>(height));
    header.insert(header.end(), {8, 2, 0, 0, 0});  // 8-bit RGB

    std::ofstream file(path, std::ios::binary);
    file.write("\x89PNG\r\n\x1a\n", 8);
    write_chunk(file, "IHDR", header);
    write_chunk(file, "IDAT", zlib);
    write_chunk(file, "IEND", {});
    return static_cast<bool>(file.flush());
}

}  // namespace iss

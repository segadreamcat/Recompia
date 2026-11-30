// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cctype>
namespace nxrt::games::pkp::bitmap_font {
inline uint64_t glyph(char c) {
    constexpr char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+.:/%<>?!";
    // Seven rows of five bits, from the top. Horizontal runs share one quad.
    constexpr uint64_t bits[] = {
        0x3a31fc631ull, 0x7a31f463eull, 0x3e108420full, 0x7a318c63eull, 0x7e10f421full, 0x7e10f4210ull, 0x3e10bc62full, 0x4631fc631ull,
        0x38842108eull, 0x1c4210a4cull, 0x4654c5251ull, 0x42108421full, 0x4775ac631ull, 0x47359c631ull, 0x3a318c62eull, 0x7a31f4210ull,
        0x3a318d64dull, 0x7a31f5251ull, 0x3e107043eull, 0x7c8421084ull, 0x46318c62eull, 0x46318c544ull, 0x4631ad771ull, 0x462a22a31ull,
        0x462a21084ull, 0x7c222221full, 0x3a33ae62eull, 0x11842108eull, 0x3a211111full, 0x78217043eull, 0x8ca97c42ull,  0x7e10f043eull,
        0x3a10f462eull, 0x7c2222108ull, 0x3a317462eull, 0x3a317842eull, 0xf8000ull,     0x84f9080ull,   0xc6ull,        0xc6018c0ull,
        0x44222110ull,  0x672222273ull, 0x88882082ull,  0x208208888ull, 0x3a2111004ull, 0x108421004ull};
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (size_t i = 0; i < sizeof(chars) - 1; ++i)
        if (chars[i] == c)
            return bits[i];
    return 0;
}
}

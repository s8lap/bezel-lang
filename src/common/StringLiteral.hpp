#pragma once

// §4.6 / §18.8: the ONE decoder from a string-literal LEXEME to its code
// points, the twin of common/CharLiteral.hpp: codegen reads a literal of the
// source, and sema the operands of a constant string expression (§17.14).
// encodeStringLiteral is its inverse: the finished value of such an expression
// crosses a module boundary as a literal.

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace bezel::common {

// The code points of a string literal. `text` is the full source token
// including the surrounding quotes (and the `@` of a verbatim literal).
inline std::vector<uint32_t> decodeStringLiteral(std::string_view text,
                                                 bool verbatim) {
    size_t start = verbatim ? 2 : 1;
    if (text.size() < (verbatim ? 3u : 2u)) return {};
    text = text.substr(start, text.size() - start - 1);

    // §4.6 / #528: decode a UTF-8 multi-byte sequence starting at text[i]
    // into a single Unicode scalar value; i is advanced past any continuation
    // bytes consumed beyond the lead byte.  Malformed lead bytes fall through
    // as single-byte Latin-1 values so valid source (§1.1: UTF-8) always works.
    auto decodeUtf8 = [](std::string_view t, size_t& i) -> uint32_t {
        auto b0 = (unsigned char)t[i];
        // 1-byte ASCII: 0xxxxxxx
        if (b0 < 0x80) return b0;
        // 2-byte sequence: 110xxxxx 10xxxxxx
        if ((b0 & 0xE0) == 0xC0 && i + 1 < t.size() &&
                ((unsigned char)t[i+1] & 0xC0) == 0x80) {
            uint32_t cp = ((b0 & 0x1F) << 6) | ((unsigned char)t[i+1] & 0x3F);
            ++i; return cp;
        }
        // 3-byte sequence: 1110xxxx 10xxxxxx 10xxxxxx
        if ((b0 & 0xF0) == 0xE0 && i + 2 < t.size() &&
                ((unsigned char)t[i+1] & 0xC0) == 0x80 &&
                ((unsigned char)t[i+2] & 0xC0) == 0x80) {
            uint32_t cp = ((b0 & 0x0F) << 12) |
                          (((unsigned char)t[i+1] & 0x3F) << 6) |
                          ((unsigned char)t[i+2] & 0x3F);
            i += 2; return cp;
        }
        // 4-byte sequence: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx
        if ((b0 & 0xF8) == 0xF0 && i + 3 < t.size() &&
                ((unsigned char)t[i+1] & 0xC0) == 0x80 &&
                ((unsigned char)t[i+2] & 0xC0) == 0x80 &&
                ((unsigned char)t[i+3] & 0xC0) == 0x80) {
            uint32_t cp = ((b0 & 0x07) << 18) |
                          (((unsigned char)t[i+1] & 0x3F) << 12) |
                          (((unsigned char)t[i+2] & 0x3F) << 6) |
                          ((unsigned char)t[i+3] & 0x3F);
            i += 3; return cp;
        }
        // Malformed lead byte: fall back to single-byte Latin-1 value.
        return b0;
    };

    std::vector<uint32_t> cps;
    cps.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (verbatim) {
            if (text[i] == '"' && i+1 < text.size() && text[i+1] == '"') {
                cps.push_back('"'); ++i;
            } else {
                // Raw chars in verbatim — decode as UTF-8 code points (§4.6 / #528).
                cps.push_back(decodeUtf8(text, i));
            }
            continue;
        }
        if (text[i] != '\\') {
            // Non-backslash: decode as UTF-8 scalar (§4.6 / #528).
            cps.push_back(decodeUtf8(text, i));
            continue;
        }
        if (++i >= text.size()) break;
        switch (text[i]) {
            case 'n': cps.push_back(0x0A); break;
            case 'r': cps.push_back(0x0D); break;
            case 't': cps.push_back(0x09); break;
            case '\\': cps.push_back('\\'); break;
            case '"': cps.push_back('"'); break;
            case '\'': cps.push_back('\''); break;
            case '0': cps.push_back(0x00); break;
            case 'a': cps.push_back(0x07); break;
            case 'b': cps.push_back(0x08); break;
            case 'f': cps.push_back(0x0C); break;
            case 'v': cps.push_back(0x0B); break;
            case 'u': {
                // §18.8: \uXXXX — 4 hex digits, BMP code point
                if (i + 4 < text.size()) {
                    uint32_t cp = 0;
                    for (int k = 0; k < 4; ++k)
                        cp = (cp << 4) | (uint8_t)
                            (text[i+1+k] >= 'a' ? text[i+1+k]-'a'+10 :
                             text[i+1+k] >= 'A' ? text[i+1+k]-'A'+10 :
                             text[i+1+k] - '0');
                    i += 4;
                    cps.push_back(cp);  // raw code point, NOT UTF-8
                }
                break;
            }
            case 'U': {
                // §18.8: \UXXXXXXXX — 8 hex digits, full Unicode
                if (i + 8 < text.size()) {
                    uint32_t cp = 0;
                    for (int k = 0; k < 8; ++k)
                        cp = (cp << 4) | (uint8_t)
                            (text[i+1+k] >= 'a' ? text[i+1+k]-'a'+10 :
                             text[i+1+k] >= 'A' ? text[i+1+k]-'A'+10 :
                             text[i+1+k] - '0');
                    i += 8;
                    cps.push_back(cp);
                }
                break;
            }
            case 'x': {
                // §18.8: \xH..H — 1-4 hex digits, greedy
                uint32_t cp = 0; size_t count = 0;
                while (count < 4 && i+1 < text.size() &&
                       std::isxdigit((unsigned char)text[i+1])) {
                    cp = (cp << 4) | (uint8_t)
                        (text[i+1] >= 'a' ? text[i+1]-'a'+10 :
                         text[i+1] >= 'A' ? text[i+1]-'A'+10 :
                         text[i+1]-'0');
                    ++i; ++count;
                }
                if (count) cps.push_back(cp);
                break;
            }
            default: cps.push_back((unsigned char)text[i]); break;
        }
    }
    return cps;
}

// A literal that decodes to `codePoints`.
inline std::string encodeStringLiteral(
        const std::vector<uint32_t>& codePoints) {
    std::string out = "\"";
    for (uint32_t cp : codePoints) {
        if (cp >= 0x20 && cp < 0x7F && cp != '"' && cp != '\\') {
            out.push_back(static_cast<char>(cp));
            continue;
        }
        char digits[16];
        std::snprintf(digits, sizeof digits, cp > 0xFFFF ? "%08X" : "%04X", cp);
        out.push_back('\\');
        out.push_back(cp > 0xFFFF ? 'U' : 'u');
        out += digits;
    }
    return out + "\"";
}

}  // namespace bezel::common

#include "acquisition/pdf_text.hpp"

#include "acquisition/inflate.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace nexus::acquisition {
namespace {

// ------------------------------------------------------------------ helpers --

bool is_space(char c) {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\v' || c == '\0';
}
bool is_delim(char c) {
    return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' ||
           c == '}' || c == '/' || c == '%';
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp == 0) return;
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

/// Minimal WinAnsi (cp1252) table for 0x80..0x9F; everything else is Latin-1.
constexpr std::uint32_t kCp1252[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

std::string winansi_to_utf8(unsigned char c) {
    std::string out;
    if (c >= 0x80 && c <= 0x9F) {
        const std::uint32_t cp = kCp1252[c - 0x80];
        if (cp) append_utf8(out, cp);
        else out.push_back(' ');
    } else if (c < 0x80) {
        out.push_back(static_cast<char>(c));
    } else {
        append_utf8(out, c);
    }
    return out;
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string hex_to_utf16(const std::string& hex) {
    std::string bytes;
    bytes.reserve(hex.size() / 2);
    int hi = -1;
    for (char c : hex) {
        const int d = hex_digit(c);
        if (d < 0) continue;
        if (hi < 0) hi = d;
        else {
            bytes.push_back(static_cast<char>((hi << 4) | d));
            hi = -1;
        }
    }
    std::string out;
    if (bytes.size() % 2 == 0 && !bytes.empty()) {
        for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
            const std::uint32_t cp =
                (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i])) << 8) |
                static_cast<unsigned char>(bytes[i + 1]);
            append_utf8(out, cp);
        }
    } else {
        for (unsigned char c : bytes) append_utf8(out, c);
    }
    return out;
}

// ------------------------------------------------------------------- CMap ----

struct ToUnicodeMap {
    std::unordered_map<std::uint32_t, std::string> singles;
    struct Range {
        std::uint32_t lo;
        std::uint32_t hi;
        std::uint32_t dstStart;
    };
    std::vector<Range> ranges;
    bool two_byte{false};
    bool present{false};

    std::string lookup(std::uint32_t code) const {
        const auto it = singles.find(code);
        if (it != singles.end()) return it->second;
        for (const Range& r : ranges) {
            if (code >= r.lo && code <= r.hi) {
                std::string out;
                append_utf8(out, r.dstStart + (code - r.lo));
                return out;
            }
        }
        return {};
    }
};

std::uint32_t parse_hex_code(const std::string& s) {
    std::uint32_t v = 0;
    int digits = 0;
    for (char c : s) {
        const int d = hex_digit(c);
        if (d < 0) continue;
        v = (v << 4) | static_cast<std::uint32_t>(d);
        ++digits;
    }
    if (digits == 0) return 0;
    return v;
}

std::vector<std::string> hex_tokens(const std::string& block) {
    std::vector<std::string> out;
    std::string cur;
    bool in = false;
    for (char c : block) {
        if (c == '<') { cur.clear(); in = true; }
        else if (c == '>') {
            if (in) { out.push_back(cur); in = false; }
        } else if (in) {
            cur.push_back(c);
        }
    }
    return out;
}

void parse_tounicode(const std::string& cmapText, ToUnicodeMap& map) {
    map.present = true;

    std::size_t pos = 0;
    while (true) {
        const std::size_t bfchar = cmapText.find("beginbfchar", pos);
        const std::size_t bfrange = cmapText.find("beginbfrange", pos);
        if (bfchar == std::string::npos && bfrange == std::string::npos) break;

        const bool isChar = bfrange == std::string::npos ||
                            (bfchar != std::string::npos && bfchar < bfrange);
        const std::size_t start = (isChar ? bfchar : bfrange) + 11;
        const char* endKey = isChar ? "endbfchar" : "endbfrange";
        std::size_t end = cmapText.find(endKey, start);
        if (end == std::string::npos) end = cmapText.size();
        const std::string block = cmapText.substr(start, end - start);
        pos = end + 1;

        if (isChar) {
            // Pairs of <src> <dst>.
            std::vector<std::string> toks;
            std::string cur;
            bool in = false;
            for (char c : block) {
                if (c == '<') { cur.clear(); in = true; }
                else if (c == '>') { if (in) { toks.push_back(cur); in = false; } }
                else if (in) cur.push_back(c);
            }
            for (std::size_t i = 0; i + 1 < toks.size(); i += 2) {
                const std::uint32_t code = parse_hex_code(toks[i]);
                map.singles[code] = hex_to_utf16(toks[i + 1]);
                if (toks[i].size() > 2) map.two_byte = true;
            }
        } else {
            // <lo> <hi> <dst>  or  <lo> <hi> [ <d1> <d2> ... ]
            std::size_t i = 0;
            while (i < block.size()) {
                const std::size_t lt1 = block.find('<', i);
                if (lt1 == std::string::npos) break;
                const std::size_t gt1 = block.find('>', lt1);
                if (gt1 == std::string::npos) break;
                const std::size_t lt2 = block.find('<', gt1);
                if (lt2 == std::string::npos) break;
                const std::size_t gt2 = block.find('>', lt2);
                if (gt2 == std::string::npos) break;
                const std::string loHex = block.substr(lt1 + 1, gt1 - lt1 - 1);
                const std::string hiHex = block.substr(lt2 + 1, gt2 - lt2 - 1);
                const std::uint32_t lo = parse_hex_code(loHex);
                const std::uint32_t hi = parse_hex_code(hiHex);
                if (loHex.size() > 2) map.two_byte = true;

                std::size_t next = gt2 + 1;
                while (next < block.size() && is_space(block[next])) ++next;

                if (next < block.size() && block[next] == '[') {
                    const std::size_t close = block.find(']', next);
                    if (close == std::string::npos) break;
                    const std::string arr = block.substr(next + 1, close - next - 1);
                    const std::vector<std::string> items = hex_tokens(arr);
                    for (std::size_t k = 0; k < items.size() && lo + k <= hi; ++k)
                        map.singles[lo + static_cast<std::uint32_t>(k)] = hex_to_utf16(items[k]);
                    i = close + 1;
                } else if (next < block.size() && block[next] == '<') {
                    const std::size_t close = block.find('>', next);
                    if (close == std::string::npos) break;
                    const std::string dstHex = block.substr(next + 1, close - next - 1);
                    const std::string first = hex_to_utf16(dstHex);
                    // A range maps consecutive codes to consecutive code points.
                    std::uint32_t dstStart = 0;
                    for (unsigned char ch : first) dstStart = (dstStart << 8) | ch;
                    if (first.empty()) dstStart = 0;
                    map.ranges.push_back({lo, hi, dstStart});
                    i = close + 1;
                } else {
                    i = gt2 + 1;
                }
            }
        }
    }
}

// ------------------------------------------------------------- PDF objects ---

struct PdfObject {
    int number{0};
    std::string dict;
    bool hasStream{false};
    std::string decoded;
    bool decodedOk{false};
};

struct PdfDoc {
    std::vector<PdfObject> objects;
    std::unordered_map<int, std::size_t> byNumber;
};

bool dict_has(const std::string& dict, const char* key) {
    std::string needle(key);
    // Accept "/Key" followed by a delimiter.
    std::size_t pos = 0;
    while ((pos = dict.find(needle, pos)) != std::string::npos) {
        const std::size_t after = pos + needle.size();
        if (after >= dict.size() || is_space(dict[after]) || is_delim(dict[after])) return true;
        pos = after;
    }
    return false;
}

/// Reads the integer right after "/Key" in a dictionary. Returns -1 if absent.
int dict_int(const std::string& dict, const char* key) {
    const std::size_t pos = dict.find(key);
    if (pos == std::string::npos) return -1;
    std::size_t i = pos + std::strlen(key);
    while (i < dict.size() && is_space(dict[i])) ++i;
    bool neg = false;
    if (i < dict.size() && dict[i] == '-') { neg = true; ++i; }
    if (i >= dict.size() || !std::isdigit(static_cast<unsigned char>(dict[i]))) return -1;
    long v = 0;
    while (i < dict.size() && std::isdigit(static_cast<unsigned char>(dict[i]))) {
        v = v * 10 + (dict[i] - '0');
        ++i;
    }
    return static_cast<int>(neg ? -v : v);
}

/// Reads "/Key A B R" and returns the object number A, or -1.
int dict_ref(const std::string& dict, const char* key) {
    const std::size_t pos = dict.find(key);
    if (pos == std::string::npos) return -1;
    std::size_t i = pos + std::strlen(key);
    while (i < dict.size() && is_space(dict[i])) ++i;
    if (i >= dict.size() || !std::isdigit(static_cast<unsigned char>(dict[i]))) return -1;
    long num = 0;
    while (i < dict.size() && std::isdigit(static_cast<unsigned char>(dict[i]))) {
        num = num * 10 + (dict[i] - '0');
        ++i;
    }
    while (i < dict.size() && is_space(dict[i])) ++i;
    // Generation number then 'R'.
    while (i < dict.size() && std::isdigit(static_cast<unsigned char>(dict[i]))) ++i;
    while (i < dict.size() && is_space(dict[i])) ++i;
    if (i < dict.size() && dict[i] == 'R') return static_cast<int>(num);
    return -1;
}

/// Collects every "/Name N 0 R" pair inside the << >> that follows "/Font".
std::string dict_subdictionary(const std::string& dict, const char* key) {
    const std::size_t pos = dict.find(key);
    if (pos == std::string::npos) return {};
    std::size_t i = pos + std::strlen(key);
    while (i + 1 < dict.size() && !(dict[i] == '<' && dict[i + 1] == '<')) {
        if (!is_space(dict[i])) {
            // Reference instead of an inline dictionary: give up here, the
            // caller resolves it.
            return {};
        }
        ++i;
    }
    if (i + 1 >= dict.size()) return {};
    const std::size_t start = i + 2;
    int depth = 1;
    std::size_t j = start;
    while (j + 1 < dict.size() && depth > 0) {
        if (dict[j] == '<' && dict[j + 1] == '<') { ++depth; j += 2; continue; }
        if (dict[j] == '>' && dict[j + 1] == '>') { --depth; if (depth == 0) break; j += 2; continue; }
        ++j;
    }
    return dict.substr(start, j - start);
}

std::vector<std::pair<std::string, int>> parse_font_resources(const std::string& subdict) {
    std::vector<std::pair<std::string, int>> out;
    std::size_t i = 0;
    while (i < subdict.size()) {
        if (subdict[i] != '/') { ++i; continue; }
        std::size_t start = i + 1;
        std::size_t j = start;
        while (j < subdict.size() && !is_space(subdict[j]) && !is_delim(subdict[j])) ++j;
        const std::string name = subdict.substr(start, j - start);
        while (j < subdict.size() && is_space(subdict[j])) ++j;
        long num = 0;
        bool got = false;
        while (j < subdict.size() && std::isdigit(static_cast<unsigned char>(subdict[j]))) {
            num = num * 10 + (subdict[j] - '0');
            got = true;
            ++j;
        }
        if (got) {
            // Skip generation and 'R'.
            while (j < subdict.size() && is_space(subdict[j])) ++j;
            while (j < subdict.size() && std::isdigit(static_cast<unsigned char>(subdict[j]))) ++j;
            while (j < subdict.size() && is_space(subdict[j])) ++j;
            out.emplace_back(name, static_cast<int>(num));
        }
        i = j > i ? j : i + 1;
    }
    return out;
}

PdfDoc parse_document(const std::string& pdf) {
    PdfDoc doc;
    std::size_t pos = 0;
    while (pos < pdf.size()) {
        const std::size_t objPos = pdf.find("obj", pos);
        if (objPos == std::string::npos) break;

        // Walk back: generation number, then the object number.
        std::size_t k = objPos;
        while (k > 0 && is_space(pdf[k - 1])) --k;
        const std::size_t genEnd = k;
        while (k > 0 && std::isdigit(static_cast<unsigned char>(pdf[k - 1]))) --k;
        if (k == genEnd) { pos = objPos + 3; continue; }
        const std::size_t genStart = k;
        const std::size_t sp = k;
        while (k > 0 && is_space(pdf[k - 1])) --k;
        const std::size_t numEnd = k;
        while (k > 0 && std::isdigit(static_cast<unsigned char>(pdf[k - 1]))) --k;
        if (k == numEnd) { pos = objPos + 3; continue; }
        const int number = std::atoi(pdf.substr(k, numEnd - k).c_str());
        (void)genStart;
        (void)sp;

        const std::size_t bodyStart = objPos + 3;
        const std::size_t endobj = pdf.find("endobj", bodyStart);

        PdfObject obj;
        obj.number = number;

        const std::size_t streamKw = pdf.find("stream", bodyStart);
        if (streamKw != std::string::npos &&
            (endobj == std::string::npos || streamKw < endobj)) {
            obj.dict = pdf.substr(bodyStart, streamKw - bodyStart);
            std::size_t dataStart = streamKw + 6;
            if (dataStart < pdf.size() && pdf[dataStart] == '\r') ++dataStart;
            if (dataStart < pdf.size() && pdf[dataStart] == '\n') ++dataStart;

            // /Length (direct) gives an exact byte count; fall back to scanning.
            int length = dict_int(obj.dict, "/Length");
            std::size_t dataEnd = std::string::npos;
            if (length > 0 && dataStart + static_cast<std::size_t>(length) <= pdf.size()) {
                const std::size_t candidate = dataStart + static_cast<std::size_t>(length);
                const std::size_t near = pdf.find("endstream", candidate > 4 ? candidate - 4 : candidate);
                if (near != std::string::npos && near <= candidate + 8) dataEnd = candidate;
            }
            if (dataEnd == std::string::npos) {
                const std::size_t endstream = pdf.find("endstream", dataStart);
                dataEnd = endstream == std::string::npos ? pdf.size() : endstream;
                while (dataEnd > dataStart &&
                       (pdf[dataEnd - 1] == '\n' || pdf[dataEnd - 1] == '\r'))
                    --dataEnd;
            }
            obj.hasStream = true;
            obj.decoded = pdf.substr(dataStart, dataEnd - dataStart);
        } else {
            obj.dict = pdf.substr(bodyStart, (endobj == std::string::npos ? pdf.size() : endobj) - bodyStart);
        }

        // Decode the stream payload.
        if (obj.hasStream) {
            if (dict_has(obj.dict, "/FlateDecode")) {
                std::string inflated;
                if (zlib_inflate(obj.decoded, inflated)) {
                    obj.decoded = std::move(inflated);
                    obj.decodedOk = true;
                } else {
                    std::string raw;
                    if (raw_inflate(reinterpret_cast<const std::uint8_t*>(obj.decoded.data()),
                                    obj.decoded.size(), raw)) {
                        obj.decoded = std::move(raw);
                        obj.decodedOk = true;
                    }
                }
            } else if (!dict_has(obj.dict, "/Filter")) {
                obj.decodedOk = true;
            }
        }

        doc.byNumber[obj.number] = doc.objects.size();
        doc.objects.push_back(std::move(obj));
        pos = (endobj == std::string::npos) ? pdf.size() : endobj + 6;
    }
    return doc;
}

// --------------------------------------------------- content stream parsing --

struct FontInfo {
    ToUnicodeMap cmap;
    bool twoByte{false};
};

/// Decodes the bytes of a PDF string using the font's CMap or WinAnsi.
std::string decode_string(const std::string& raw, const FontInfo* font) {
    std::string out;
    if (font && font->cmap.present && font->cmap.two_byte) {
        for (std::size_t i = 0; i + 1 < raw.size(); i += 2) {
            const std::uint32_t code =
                (static_cast<std::uint32_t>(static_cast<unsigned char>(raw[i])) << 8) |
                static_cast<unsigned char>(raw[i + 1]);
            std::string mapped = font->cmap.lookup(code);
            if (!mapped.empty()) out += mapped;
            else append_utf8(out, code);
        }
        if (raw.size() % 2 == 1) {
            const unsigned char c = static_cast<unsigned char>(raw.back());
            std::string mapped = font->cmap.lookup(c);
            out += mapped.empty() ? winansi_to_utf8(c) : mapped;
        }
        return out;
    }
    if (font && font->cmap.present) {
        for (unsigned char c : raw) {
            std::string mapped = font->cmap.lookup(c);
            out += mapped.empty() ? winansi_to_utf8(c) : mapped;
        }
        return out;
    }
    for (unsigned char c : raw) out += winansi_to_utf8(c);
    return out;
}

struct Token {
    enum Kind { String, Name, Number, Operator, ArrayStart, ArrayEnd, DictStart, DictEnd, Other } kind{Other};
    std::string text;
    double num{0.0};
};

std::vector<Token> tokenize_content(const std::string& s) {
    std::vector<Token> out;
    std::size_t i = 0;
    while (i < s.size()) {
        const char c = s[i];
        if (is_space(c)) { ++i; continue; }
        if (c == '%') {
            while (i < s.size() && s[i] != '\n') ++i;
            continue;
        }
        if (c == '(') {
            ++i;
            int depth = 1;
            std::string val;
            while (i < s.size() && depth > 0) {
                char ch = s[i];
                if (ch == '\\') {
                    ++i;
                    if (i >= s.size()) break;
                    const char e = s[i];
                    switch (e) {
                        case 'n': val.push_back('\n'); ++i; break;
                        case 'r': val.push_back('\r'); ++i; break;
                        case 't': val.push_back('\t'); ++i; break;
                        case 'b': val.push_back('\b'); ++i; break;
                        case 'f': val.push_back('\f'); ++i; break;
                        case '(': val.push_back('('); ++i; break;
                        case ')': val.push_back(')'); ++i; break;
                        case '\\': val.push_back('\\'); ++i; break;
                        case '\n': ++i; break;
                        case '\r': ++i; if (i < s.size() && s[i] == '\n') ++i; break;
                        default:
                            if (e >= '0' && e <= '7') {
                                int v = 0, n = 0;
                                while (i < s.size() && n < 3 && s[i] >= '0' && s[i] <= '7') {
                                    v = v * 8 + (s[i] - '0');
                                    ++i;
                                    ++n;
                                }
                                val.push_back(static_cast<char>(v & 0xFF));
                            } else {
                                val.push_back(e);
                                ++i;
                            }
                    }
                    continue;
                }
                if (ch == '(') ++depth;
                else if (ch == ')') {
                    --depth;
                    if (depth == 0) { ++i; break; }
                }
                val.push_back(ch);
                ++i;
            }
            Token t;
            t.kind = Token::String;
            t.text = std::move(val);
            out.push_back(std::move(t));
            continue;
        }
        if (c == '<') {
            if (i + 1 < s.size() && s[i + 1] == '<') {
                out.push_back({Token::DictStart, "<<", 0});
                i += 2;
                continue;
            }
            const std::size_t close = s.find('>', i);
            if (close == std::string::npos) break;
            const std::string hex = s.substr(i + 1, close - i - 1);
            std::string bytes;
            int hi = -1;
            for (char h : hex) {
                const int d = hex_digit(h);
                if (d < 0) continue;
                if (hi < 0) hi = d;
                else { bytes.push_back(static_cast<char>((hi << 4) | d)); hi = -1; }
            }
            if (hi >= 0) bytes.push_back(static_cast<char>(hi << 4));
            Token t;
            t.kind = Token::String;
            t.text = std::move(bytes);
            out.push_back(std::move(t));
            i = close + 1;
            continue;
        }
        if (c == '>') {
            if (i + 1 < s.size() && s[i + 1] == '>') {
                out.push_back({Token::DictEnd, ">>", 0});
                i += 2;
            } else ++i;
            continue;
        }
        if (c == '[') { out.push_back({Token::ArrayStart, "[", 0}); ++i; continue; }
        if (c == ']') { out.push_back({Token::ArrayEnd, "]", 0}); ++i; continue; }
        if (c == '{' || c == '}' || c == ')') { ++i; continue; }
        if (c == '/') {
            std::size_t j = i + 1;
            std::string name;
            while (j < s.size() && !is_space(s[j]) && !is_delim(s[j])) {
                if (s[j] == '#' && j + 2 < s.size()) {
                    const int h1 = hex_digit(s[j + 1]);
                    const int h2 = hex_digit(s[j + 2]);
                    if (h1 >= 0 && h2 >= 0) {
                        name.push_back(static_cast<char>((h1 << 4) | h2));
                        j += 3;
                        continue;
                    }
                }
                name.push_back(s[j]);
                ++j;
            }
            out.push_back({Token::Name, name, 0});
            i = j;
            continue;
        }
        // Number or operator.
        std::size_t j = i;
        while (j < s.size() && !is_space(s[j]) && !is_delim(s[j])) ++j;
        const std::string word = s.substr(i, j - i);
        i = j > i ? j : i + 1;
        if (word.empty()) continue;
        const bool numeric =
            (std::isdigit(static_cast<unsigned char>(word[0])) || word[0] == '-' || word[0] == '+' ||
             word[0] == '.') &&
            word.find_first_not_of("0123456789+-.") == std::string::npos;
        if (numeric) out.push_back({Token::Number, word, std::atof(word.c_str())});
        else out.push_back({Token::Operator, word, 0});
    }
    return out;
}

std::string interpret_content(const std::string& content,
                              const std::unordered_map<std::string, const FontInfo*>& fonts) {
    std::vector<Token> tokens = tokenize_content(content);
    std::string out;
    const FontInfo* font = nullptr;
    std::vector<Token> operands;
    bool sawText = false;
    double lastY = 0.0;

    auto newline = [&] {
        while (!out.empty() && out.back() == ' ') out.pop_back();
        if (!out.empty() && out.back() != '\n') out.push_back('\n');
    };
    auto emit = [&](const std::string& s) {
        if (s.empty()) return;
        if (!out.empty() && out.back() != ' ' && out.back() != '\n' &&
            !std::isspace(static_cast<unsigned char>(s.front())))
            out.push_back(' ');
        out += s;
        sawText = true;
    };

    auto handle_show = [&](const std::string& raw, double kerning) {
        const std::string text = decode_string(raw, font);
        if (!text.empty()) emit(text);
        if (kerning < -180.0) out.push_back(' ');
    };

    for (const Token& t : tokens) {
        if (t.kind != Token::Operator) {
            operands.push_back(t);
            continue;
        }
        const std::string& op = t.text;
        if (op == "Tf") {
            if (operands.size() >= 2 && operands[operands.size() - 2].kind == Token::Name) {
                const std::string& name = operands[operands.size() - 2].text;
                const auto it = fonts.find(name);
                font = it != fonts.end() ? it->second : nullptr;
            }
        } else if (op == "Tj") {
            for (const Token& o : operands)
                if (o.kind == Token::String) handle_show(o.text, 0);
        } else if (op == "TJ") {
            for (const Token& o : operands) {
                if (o.kind == Token::String) handle_show(o.text, 0);
                else if (o.kind == Token::Number) handle_show(std::string(), o.num);
            }
        } else if (op == "'" || op == "\"") {
            newline();
            for (const Token& o : operands)
                if (o.kind == Token::String) handle_show(o.text, 0);
        } else if (op == "Td" || op == "TD") {
            if (operands.size() >= 2) {
                const double tx = operands[operands.size() - 2].num;
                const double ty = operands[operands.size() - 1].num;
                if (std::abs(ty) > 0.01 || std::abs(tx) > 60.0) newline();
                lastY += ty;
            }
        } else if (op == "T*") {
            newline();
        } else if (op == "Tm") {
            if (operands.size() >= 6) {
                const double y = operands[operands.size() - 1].num;
                if (std::abs(y - lastY) > 0.5 && sawText) newline();
                lastY = y;
            }
        } else if (op == "ET") {
            newline();
        } else if (op == "BT") {
            if (sawText && !out.empty() && out.back() != '\n') newline();
        }
        operands.clear();
    }
    return out;
}

bool looks_like_content(const std::string& s) {
    if (s.find("BT") == std::string::npos) return false;
    return s.find("Tj") != std::string::npos || s.find("TJ") != std::string::npos ||
           s.find("T*") != std::string::npos;
}

std::string tidy(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    bool prevSpace = true;
    int newlines = 0;
    for (char c : in) {
        if (c == '\r') continue;
        if (c == '\n') {
            if (newlines < 2) out.push_back('\n');
            ++newlines;
            prevSpace = true;
            continue;
        }
        if (c == ' ' || c == '\t') {
            if (prevSpace) continue;
            out.push_back(' ');
            prevSpace = true;
            continue;
        }
        newlines = 0;
        prevSpace = false;
        out.push_back(c);
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '\n')) out.pop_back();
    return out;
}

}  // namespace

bool looks_like_pdf(const std::string& data) {
    return data.size() >= 5 && data.compare(0, 5, "%PDF-") == 0;
}

PdfExtractResult extract_pdf_text(const std::string& pdf, std::size_t maxChars) {
    PdfExtractResult result;
    if (!looks_like_pdf(pdf)) {
        result.error = "no es un PDF (falta %PDF-)";
        return result;
    }

    PdfDoc doc = parse_document(pdf);
    if (doc.objects.empty()) {
        result.error = "no se encontraron objetos PDF";
        return result;
    }

    // Build the ToUnicode table for every font object.
    std::unordered_map<int, FontInfo> fontByObject;
    for (const PdfObject& obj : doc.objects) {
        const bool isFont = dict_has(obj.dict, "/Type") && obj.dict.find("/Font") != std::string::npos;
        if (!isFont) continue;
        FontInfo info;
        if (dict_has(obj.dict, "/Subtype") && obj.dict.find("/Type0") != std::string::npos)
            info.twoByte = true;
        const int tu = dict_ref(obj.dict, "/ToUnicode");
        if (tu > 0) {
            const auto it = doc.byNumber.find(tu);
            if (it != doc.byNumber.end() && doc.objects[it->second].decodedOk) {
                parse_tounicode(doc.objects[it->second].decoded, info.cmap);
                if (info.cmap.two_byte) info.twoByte = true;
            }
        }
        if (info.cmap.present || info.twoByte) fontByObject[obj.number] = std::move(info);
    }

    // Walk the pages in document order, resolving each page's font resources.
    std::vector<std::size_t> pageObjects;
    for (std::size_t i = 0; i < doc.objects.size(); ++i) {
        const std::string& dict = doc.objects[i].dict;
        if (dict.find("/Type") != std::string::npos && dict.find("/Page") != std::string::npos &&
            dict.find("/Pages") == std::string::npos)
            pageObjects.push_back(i);
    }

    std::string text;
    std::size_t streams = 0;

    auto process_stream = [&](const std::string& content,
                              const std::unordered_map<std::string, const FontInfo*>& fonts) {
        if (!looks_like_content(content)) return;
        text += interpret_content(content, fonts);
        text.push_back('\n');
        ++streams;
    };

    if (!pageObjects.empty()) {
        result.pages = pageObjects.size();
        for (std::size_t idx : pageObjects) {
            const PdfObject& page = doc.objects[idx];
            // Font resources: inline dictionary or an indirect /Resources object.
            std::string resources = dict_subdictionary(page.dict, "/Font");
            if (resources.empty()) {
                const int resRef = dict_ref(page.dict, "/Resources");
                if (resRef > 0) {
                    const auto it = doc.byNumber.find(resRef);
                    if (it != doc.byNumber.end())
                        resources = dict_subdictionary(doc.objects[it->second].dict, "/Font");
                }
            }
            std::unordered_map<std::string, const FontInfo*> pageFonts;
            for (const auto& [name, objNum] : parse_font_resources(resources)) {
                const auto it = fontByObject.find(objNum);
                if (it != fontByObject.end()) pageFonts[name] = &it->second;
            }

            // Contents: one reference or an array of references.
            std::vector<int> contentRefs;
            const std::size_t cpos = page.dict.find("/Contents");
            if (cpos != std::string::npos) {
                std::size_t i = cpos + 10;
                while (i < page.dict.size() && is_space(page.dict[i])) ++i;
                if (i < page.dict.size() && page.dict[i] == '[') {
                    const std::size_t close = page.dict.find(']', i);
                    const std::string arr = page.dict.substr(i, close == std::string::npos ? std::string::npos : close - i);
                    std::size_t j = 0;
                    while (j < arr.size()) {
                        while (j < arr.size() && !std::isdigit(static_cast<unsigned char>(arr[j]))) ++j;
                        long num = 0;
                        while (j < arr.size() && std::isdigit(static_cast<unsigned char>(arr[j]))) {
                            num = num * 10 + (arr[j] - '0');
                            ++j;
                        }
                        if (num > 0) contentRefs.push_back(static_cast<int>(num));
                    }
                } else {
                    const int ref = dict_ref(page.dict, "/Contents");
                    if (ref > 0) contentRefs.push_back(ref);
                }
            }
            for (int ref : contentRefs) {
                const auto it = doc.byNumber.find(ref);
                if (it == doc.byNumber.end()) continue;
                const PdfObject& content = doc.objects[it->second];
                if (content.hasStream && content.decodedOk) process_stream(content.decoded, pageFonts);
            }
        }
    }

    // Fallback: no page tree resolved (damaged or exotic file) — use every
    // stream that looks like a content stream, with no font resources.
    if (streams == 0) {
        std::unordered_map<std::string, const FontInfo*> none;
        for (const PdfObject& obj : doc.objects) {
            if (!obj.hasStream || !obj.decodedOk) continue;
            if (dict_has(obj.dict, "/Subtype") && obj.dict.find("/Image") != std::string::npos) continue;
            process_stream(obj.decoded, none);
        }
    }

    result.streamsDecoded = streams;
    result.text = tidy(text);
    if (result.text.size() > maxChars) {
        result.text.resize(maxChars);
        result.text += "\n[texto truncado]";
    }
    result.ok = !result.text.empty();
    if (!result.ok) result.error = "sin texto extraíble (¿PDF escaneado o cifrado?)";
    return result;
}

}  // namespace nexus::acquisition

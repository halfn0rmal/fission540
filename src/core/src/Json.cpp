#include "fission/core/Json.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>

namespace fission::core {

Json::Json(bool value) : m_type(Type::Bool), m_bool(value) {}
Json::Json(double value) : m_type(Type::Number), m_number(value) {}
Json::Json(int value) : m_type(Type::Number), m_number(value) {}
Json::Json(std::string value) : m_type(Type::String), m_string(std::move(value)) {}
Json::Json(const char* value) : m_type(Type::String), m_string(value) {}

Json Json::array() {
    Json j;
    j.m_type = Type::Array;
    return j;
}

Json Json::object() {
    Json j;
    j.m_type = Type::Object;
    return j;
}

void Json::expect(Type type, const char* what) const {
    if (m_type != type) {
        throw JsonError(std::string("expected ") + what);
    }
}

bool Json::boolean() const {
    expect(Type::Bool, "a boolean");
    return m_bool;
}

double Json::number() const {
    expect(Type::Number, "a number");
    return m_number;
}

int Json::integer() const { return static_cast<int>(std::lround(number())); }

const std::string& Json::string() const {
    expect(Type::String, "a string");
    return m_string;
}

const std::vector<Json>& Json::items() const {
    if (m_type != Type::Array && m_type != Type::Object) {
        throw JsonError("expected an array");
    }
    return m_items;
}

void Json::push(Json value) {
    if (m_type == Type::Null) {
        m_type = Type::Array;
    }
    expect(Type::Array, "an array");
    m_items.push_back(std::move(value));
}

Json& Json::operator[](const std::string& key) {
    if (m_type == Type::Null) {
        m_type = Type::Object;
    }
    expect(Type::Object, "an object");
    for (std::size_t i = 0; i < m_keys.size(); ++i) {
        if (m_keys[i] == key) {
            return m_items[i];
        }
    }
    m_keys.push_back(key);
    m_items.emplace_back();
    return m_items.back();
}

const Json& Json::at(const std::string& key) const {
    expect(Type::Object, "an object");
    for (std::size_t i = 0; i < m_keys.size(); ++i) {
        if (m_keys[i] == key) {
            return m_items[i];
        }
    }
    throw JsonError("missing member '" + key + "'");
}

bool Json::has(const std::string& key) const {
    if (m_type != Type::Object) {
        return false;
    }
    for (const std::string& k : m_keys) {
        if (k == key) {
            return true;
        }
    }
    return false;
}

double Json::number(const std::string& key, double fallback) const {
    return has(key) ? at(key).number() : fallback;
}

bool Json::boolean(const std::string& key, bool fallback) const {
    return has(key) ? at(key).boolean() : fallback;
}

std::string Json::string(const std::string& key, const std::string& fallback) const {
    return has(key) ? at(key).string() : fallback;
}

const std::vector<std::string>& Json::keys() const {
    expect(Type::Object, "an object");
    return m_keys;
}

// ---------------------------------------------------------------------------
// Writing

namespace {

void writeString(std::string& out, const std::string& s) {
    out += '"';
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20) {
                static const char* hex = "0123456789abcdef";
                out += "\\u00";
                out += hex[c >> 4];
                out += hex[c & 0xF];
            } else {
                out += ch;
            }
        }
    }
    out += '"';
}

void newline(std::string& out, int indent, int depth) {
    if (indent > 0) {
        out += '\n';
        out.append(static_cast<std::size_t>(indent * depth), ' ');
    }
}

} // namespace

void Json::dumpTo(std::string& out, int indent, int depth) const {
    switch (m_type) {
    case Type::Null:
        out += "null";
        return;
    case Type::Bool:
        out += m_bool ? "true" : "false";
        return;
    case Type::Number: {
        if (!std::isfinite(m_number)) {
            out += "null";
            return;
        }
        std::array<char, 32> buf{};
        const auto res = std::to_chars(buf.data(), buf.data() + buf.size(), m_number); // shortest round-trip
        out.append(buf.data(), res.ptr);
        return;
    }
    case Type::String:
        writeString(out, m_string);
        return;
    case Type::Array:
    case Type::Object: {
        const bool obj = m_type == Type::Object;
        out += obj ? '{' : '[';
        if (m_items.empty()) {
            out += obj ? '}' : ']';
            return;
        }
        for (std::size_t i = 0; i < m_items.size(); ++i) {
            if (i > 0) {
                out += ',';
            }
            newline(out, indent, depth + 1);
            if (obj) {
                writeString(out, m_keys[i]);
                out += indent > 0 ? ": " : ":";
            }
            m_items[i].dumpTo(out, indent, depth + 1);
        }
        newline(out, indent, depth);
        out += obj ? '}' : ']';
        return;
    }
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    if (indent > 0) {
        out += '\n';
    }
    return out;
}

// ---------------------------------------------------------------------------
// Parsing

namespace {

class Parser {
public:
    explicit Parser(const std::string& text) : m_text(text) {}

    Json document() {
        Json v = value();
        skipSpace();
        if (m_pos != m_text.size()) {
            fail("unexpected text after the value");
        }
        return v;
    }

private:
    [[noreturn]] void fail(const std::string& what) const {
        throw JsonError("JSON: " + what + " at offset " + std::to_string(m_pos));
    }

    void skipSpace() {
        while (m_pos < m_text.size() &&
               (m_text[m_pos] == ' ' || m_text[m_pos] == '\n' || m_text[m_pos] == '\r' || m_text[m_pos] == '\t')) {
            ++m_pos;
        }
    }

    char peek() {
        skipSpace();
        if (m_pos >= m_text.size()) {
            fail("unexpected end");
        }
        return m_text[m_pos];
    }

    void literal(const char* word) {
        for (const char* p = word; *p != '\0'; ++p) {
            if (m_pos >= m_text.size() || m_text[m_pos] != *p) {
                fail(std::string("expected ") + word);
            }
            ++m_pos;
        }
    }

    Json value() {
        if (++m_depth > 512) {
            fail("nested too deeply");
        }
        Json v;
        switch (peek()) {
        case '{':
            v = object();
            break;
        case '[':
            v = array();
            break;
        case '"':
            v = Json(string());
            break;
        case 't':
            literal("true");
            v = Json(true);
            break;
        case 'f':
            literal("false");
            v = Json(false);
            break;
        case 'n':
            literal("null");
            break;
        default:
            v = Json(number());
        }
        --m_depth;
        return v;
    }

    Json object() {
        Json obj = Json::object();
        ++m_pos; // {
        if (peek() == '}') {
            ++m_pos;
            return obj;
        }
        while (true) {
            if (peek() != '"') {
                fail("expected a member name");
            }
            std::string key = string();
            if (peek() != ':') {
                fail("expected ':'");
            }
            ++m_pos;
            obj[key] = value();
            const char c = peek();
            ++m_pos;
            if (c == '}') {
                return obj;
            }
            if (c != ',') {
                fail("expected ',' or '}'");
            }
        }
    }

    Json array() {
        Json arr = Json::array();
        ++m_pos; // [
        if (peek() == ']') {
            ++m_pos;
            return arr;
        }
        while (true) {
            arr.push(value());
            const char c = peek();
            ++m_pos;
            if (c == ']') {
                return arr;
            }
            if (c != ',') {
                fail("expected ',' or ']'");
            }
        }
    }

    double number() {
        skipSpace();
        double v = 0.0;
        const char* begin = m_text.data() + m_pos;
        const char* end = m_text.data() + m_text.size();
        const auto res = std::from_chars(begin, end, v);
        if (res.ec != std::errc() || res.ptr == begin) {
            fail("bad number");
        }
        m_pos += static_cast<std::size_t>(res.ptr - begin);
        return v;
    }

    unsigned hex4() {
        if (m_pos + 4 > m_text.size()) {
            fail("bad \\u escape");
        }
        unsigned v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = m_text[m_pos++];
            v <<= 4;
            if (c >= '0' && c <= '9') {
                v |= static_cast<unsigned>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                v |= static_cast<unsigned>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                v |= static_cast<unsigned>(c - 'A' + 10);
            } else {
                fail("bad \\u escape");
            }
        }
        return v;
    }

    static void appendUtf8(std::string& out, std::uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    std::string string() {
        ++m_pos; // opening quote
        std::string out;
        while (true) {
            if (m_pos >= m_text.size()) {
                fail("unterminated string");
            }
            const char c = m_text[m_pos++];
            if (c == '"') {
                return out;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (m_pos >= m_text.size()) {
                fail("unterminated string");
            }
            const char e = m_text[m_pos++];
            switch (e) {
            case '"':
            case '\\':
            case '/':
                out += e;
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                std::uint32_t cp = hex4();
                if (cp >= 0xD800 && cp < 0xDC00 && m_pos + 6 <= m_text.size() && m_text[m_pos] == '\\' &&
                    m_text[m_pos + 1] == 'u') {
                    m_pos += 2;
                    const std::uint32_t low = hex4();
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                }
                appendUtf8(out, cp);
                break;
            }
            default:
                fail("bad escape");
            }
        }
    }

    const std::string& m_text;
    std::size_t m_pos = 0;
    int m_depth = 0;
};

} // namespace

Json Json::parse(const std::string& text) { return Parser(text).document(); }

} // namespace fission::core

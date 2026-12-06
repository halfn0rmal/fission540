#pragma once

#include <stdexcept>
#include <string>
#include <vector>

namespace fission::core {

class JsonError : public std::runtime_error {
public:
    explicit JsonError(const std::string& what) : std::runtime_error(what) {}
};

// A small JSON value for the native file format: build, dump, parse. Objects keep
// insertion order so saved files diff cleanly.
class Json {
public:
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object,
    };

    Json() = default;
    Json(bool value);               // NOLINT(google-explicit-constructor)
    Json(double value);             // NOLINT(google-explicit-constructor)
    Json(int value);                // NOLINT(google-explicit-constructor)
    Json(std::string value);        // NOLINT(google-explicit-constructor)
    Json(const char* value);        // NOLINT(google-explicit-constructor)

    static Json array();
    static Json object();

    [[nodiscard]] Type type() const { return m_type; }
    [[nodiscard]] bool isNull() const { return m_type == Type::Null; }

    // Typed access; throws JsonError on a type mismatch.
    [[nodiscard]] bool boolean() const;
    [[nodiscard]] double number() const;
    [[nodiscard]] int integer() const;
    [[nodiscard]] const std::string& string() const;
    [[nodiscard]] const std::vector<Json>& items() const;

    // Arrays.
    void push(Json value);

    // Objects. operator[] inserts a null member if missing (turning a null value into an object).
    Json& operator[](const std::string& key);
    [[nodiscard]] const Json& at(const std::string& key) const; // throws if missing
    [[nodiscard]] bool has(const std::string& key) const;
    // Member value or `fallback` if absent.
    [[nodiscard]] double number(const std::string& key, double fallback) const;
    [[nodiscard]] bool boolean(const std::string& key, bool fallback) const;
    [[nodiscard]] std::string string(const std::string& key, const std::string& fallback) const;
    [[nodiscard]] const std::vector<std::string>& keys() const;

    [[nodiscard]] std::string dump(int indent = 2) const;
    static Json parse(const std::string& text);

private:
    void dumpTo(std::string& out, int indent, int depth) const;
    void expect(Type type, const char* what) const;

    Type m_type = Type::Null;
    bool m_bool = false;
    double m_number = 0.0;
    std::string m_string;
    std::vector<Json> m_items;     // array items, or object values
    std::vector<std::string> m_keys; // object keys, parallel to m_items
};

} // namespace fission::core

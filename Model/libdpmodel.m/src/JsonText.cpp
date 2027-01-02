// JSON from outside, its depth looked at before it is read.
#include <dp/Error.h>
#include <dp/JsonText.h>

namespace dp {

namespace {

/// Whether brackets go deeper than allowed, those in texts apart.
bool isTooDeep(const std::string &text)
{
    int depth = 0;
    bool quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quoted) {
            if (c == '\\')
                ++i;
            else if (c == '"')
                quoted = false;
        } else if (c == '"') {
            quoted = true;
        } else if (c == '[' || c == '{') {
            if (++depth > kMaxJsonDepth)
                return true;
        } else if (c == ']' || c == '}') {
            --depth;
        }
    }
    return false;
}

} // namespace

// @impl 0f87-6b38-eb2a-760c
nlohmann::json parseJson(const std::string &text)
{
    if (isTooDeep(text))
        throw Error("bad-json", "nested more than " +
                                    std::to_string(kMaxJsonDepth) +
                                    " deep");
    try {
        return nlohmann::json::parse(text);
    } catch (const nlohmann::json::exception &e) {
        throw Error("bad-json", e.what());
    }
}

// @impl 0f87-6b39-07d2-c2f3
std::string textOf(const nlohmann::json &value, int indent)
{
    return value.dump(indent, ' ', false,
                      nlohmann::json::error_handler_t::replace);
}

} // namespace dp

#include <dp/Error.h>

namespace dp {

Error::Error(std::string code, const std::string &message,
             nlohmann::json data)
    : std::runtime_error(message), code_(std::move(code)),
      data_(std::move(data))
{
}

} // namespace dp

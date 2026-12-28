#pragma once

#include <optional>

#include "ol_loader/http_message.hpp"

namespace ol::loader {

/* The page for phones, and its picture. Nothing for any other path. */
std::optional<HttpAnswer> webAnswer(const HttpRequest &request);

} // namespace ol::loader

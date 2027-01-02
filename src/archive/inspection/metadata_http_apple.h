#ifndef SPRING_METADATA_HTTP_APPLE_H_
#define SPRING_METADATA_HTTP_APPLE_H_

#include "apple_http_result.h"

#include <string>

namespace spring {
auto metadata_http_apple_request(const std::string &url) -> apple_http_result;
} // namespace spring

#endif

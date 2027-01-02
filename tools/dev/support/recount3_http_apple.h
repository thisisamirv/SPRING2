#ifndef SPRING_DEV_RECOUNT3_HTTP_APPLE_H_
#define SPRING_DEV_RECOUNT3_HTTP_APPLE_H_

#include "apple_http_result.h"

#include <string>

namespace recount3_http {
auto apple_request(const std::string &text) -> spring::apple_http_result;
} // namespace recount3_http

#endif

#ifndef SPRING_DEV_RECOUNT3_HTTP_H_
#define SPRING_DEV_RECOUNT3_HTTP_H_

#include <string>

namespace recount3_http {
struct Response {
  int status{};
  std::string body;
};

auto get(const std::string &path) -> Response;

#ifdef SPRING_RECOUNT3_HTTP_TESTING
auto get_for_test(const std::string &path, unsigned short port, bool secure)
    -> Response;
#endif
} // namespace recount3_http

#endif

#ifndef SPRING_METADATA_HTTP_H_
#define SPRING_METADATA_HTTP_H_

#include <string>

namespace spring {

struct metadata_http_response {
  int status = 0;
  std::string body;
};

auto metadata_http_get(const std::string &path) -> metadata_http_response;

#ifdef SPRING_METADATA_TESTING
auto metadata_http_get_for_test(const std::string &path, unsigned short port,
                                bool secure, bool openssl_fallback = false)
    -> metadata_http_response;
#endif

} // namespace spring

#endif // SPRING_METADATA_HTTP_H_

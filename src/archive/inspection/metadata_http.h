#ifndef SPRING_METADATA_HTTP_H_
#define SPRING_METADATA_HTTP_H_

#include <string>

namespace spring {

struct metadata_http_response {
  int status = 0;
  std::string body;
};

#ifdef __linux__
struct metadata_openssl_request_v2 {
  const char *path = nullptr;
  const char *host = nullptr;
  unsigned short port = 0;
  bool secure = false;
};
#endif

auto metadata_http_get(const std::string &path) -> metadata_http_response;

#ifdef SPRING_METADATA_TESTING
auto metadata_http_get_for_test(const std::string &path, unsigned short port,
                                bool secure, bool use_openssl = false)
    -> metadata_http_response;
#endif

} // namespace spring

#endif // SPRING_METADATA_HTTP_H_

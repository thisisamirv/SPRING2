#ifndef SPRING_APPLE_HTTP_RESULT_H_
#define SPRING_APPLE_HTTP_RESULT_H_

#include <exception>
#include <string>

namespace spring {

struct apple_http_result {
  std::string body;
  std::string error;
  std::exception_ptr exception;
  int status = 0;
  bool oversized = false;
};

} // namespace spring

#endif

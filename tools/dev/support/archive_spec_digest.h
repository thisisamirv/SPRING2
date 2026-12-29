#ifndef SPRING_DEV_ARCHIVE_SPEC_DIGEST_H_
#define SPRING_DEV_ARCHIVE_SPEC_DIGEST_H_

#include <string>
#include <string_view>

namespace archive_spec {
auto sha256(std::string_view input) -> std::string;
}

#endif

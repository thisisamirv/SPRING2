// Declares archive preview entry points used by the CLI preview and audit
// mode dispatch.

#ifndef SPRING_ARCHIVE_PREVIEW_H_
#define SPRING_ARCHIVE_PREVIEW_H_

#include <iosfwd>
#include <string>

namespace spring {

void preview(const std::string &archive_path);
void preview_json(const std::string &archive_path, std::ostream &out);

} // namespace spring

#endif // SPRING_ARCHIVE_PREVIEW_H_

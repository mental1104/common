#ifndef MENTAL1104_FILE_MOVE_H
#define MENTAL1104_FILE_MOVE_H

#include <string>
#include <system_error>

namespace mental1104 {
namespace file {

void move_file(const std::string& source, const std::string& target,
    bool overwrite = false);

}  // namespace file
}  // namespace mental1104

#endif

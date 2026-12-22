#ifndef MENTAL1104_STRING_UTILS_H
#define MENTAL1104_STRING_UTILS_H

#include <string>

#include "mental1104/foundation/std/string_view_support.h"

namespace mental1104 {

std::string to_lower(string_view text);

std::string to_upper(string_view text);

}  // namespace mental1104

#endif

#include <fstream>

#include "mental1104/os/native.h"
#include "move_consumer.h"

/// 在独立 TU 读取 target，并经本机派生类及基类入口核验身份；返回内容是否为
/// hello。
bool verify_move_consumer(const std::string& target) {
    std::ifstream input(target, std::ios::binary);
    std::string text;
    input >> text;
    mental1104::os::NativeOperatingSystem native;
    const mental1104::os::OperatingSystem<
        mental1104::os::NativeOperatingSystem>& system = native;
    const auto entry = system.inspect(target);
    return text == "hello" &&
           entry.kind() == mental1104::os::EntryKind::RegularFile &&
           entry.same_file_as(mental1104::os::current().inspect(target));
}

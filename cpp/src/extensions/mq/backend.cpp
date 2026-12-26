#include "mental1104/extensions/mq/backend.h"

namespace mental1104 {
namespace mq {

ReceiveResult ReceiveResult::success(const BackendMessage &value) {
    ReceiveResult result;
    result.ok = true;
    result.value = value;
    return result;
}

ReceiveResult ReceiveResult::failure(const MQError &error) {
    ReceiveResult result;
    result.ok = false;
    result.error = error;
    return result;
}

}  // namespace mq
}  // namespace mental1104

/// @file
/// 不依赖 GoogleTest 的消费端入口，仅以退出码报告跨翻译单元验证结果。
#include "consumer.h"

int main() { return json_consumer::verify() ? 0 : 1; }

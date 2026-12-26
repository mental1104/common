/// @file
/// 统一编解码入口：适配输入范围、选择内置解析器、构造错误并转发序列化。
/// 具体 DOM 与原生 SDK 生命周期由 detail 后端维护，公共入口不强转原生类型。
#include "mental1104/extensions/json/codec.h"

#include <cstring>
#include <utility>

#include "detail/backend.h"

namespace mental1104 {
namespace json_detail {
DumpResult dump_error(const char *message) {
    DumpResult result;
    result.error = message;
    return result;
}

ParseResult parse_error(const char *message, std::size_t offset) {
    ParseResult result;
    result.error = message;
    result.offset = offset;
    return result;
}
}  // namespace json_detail

ParseResult::ParseResult(JsonDoc document) noexcept
    : ok(document.valid()), document_(std::move(document)) {}

JsonValueView ParseResult::get() const noexcept {
    return this->document_.root();
}

JsonParser ParseResult::backend() const noexcept {
    return this->document_.backend();
}

ParseResult::operator bool() const noexcept {
    return this->ok && this->document_.valid();
}

DumpResult dump_json(const ParseResult &result) {
    if (!result) {
        // 失败或已移出的结果不能被误序列化为合法的 JSON null。
        return json_detail::dump_error("cannot dump an empty JSON result");
    }
    return dump_json(result.document_);
}

DumpResult IJsonDocument::do_dump() const {
    return json_detail::dump_error(
        "JSON backend does not support serialization");
}

DumpResult dump_json(const JsonDoc &document) {
    // 缺少文档或实际节点是 Missing，不能与应输出 null 的合法根混同。
    if (!document.valid() || !document.root().is_valid()) {
        return json_detail::dump_error("cannot dump an empty JSON document");
    }
    // 使用对象自己的后端分派，自定义文档也不需要枚举注册或原生类型强转。
    return document.document_->do_dump();
}

IJsonParser::~IJsonParser() = default;
ParseResult IJsonParser::input_error(std::size_t offset) {
    return json_detail::parse_error(
        "empty JSON input or embedded NUL byte", offset);
}

ParseResult load_json(const string_view &text, JsonParser parser) {
    switch (parser) {
        case JsonParser::CJSON:
            return CJsonParser{}.parse(text);
        case JsonParser::RapidJSON:
            return RapidJsonParser{}.parse(text);
        case JsonParser::NlohmannJSON:
            return NlohmannJsonParser{}.parse(text);
        case JsonParser::Custom:
            break;
    }
    // 枚举入口不能构造应用自有解析器，显式失败而不回退到某个内置库。
    return json_detail::parse_error(
        "use an IJsonParser instance for a custom backend");
}
ParseResult load_json(const char *text, JsonParser parser) {
    // 必须先检查空指针，不能把 nullptr 交给 strlen。
    if (!text) {
        return json_detail::parse_error("null JSON input");
    }
    return load_json(text, std::strlen(text), parser);
}
ParseResult load_json(const char *data, std::size_t len, JsonParser parser) {
    // 构造视图前拒绝空指针；len=0 仍按无 JSON 内容的错误输入处理。
    if (!data) {
        return json_detail::parse_error("null JSON input");
    }
    return load_json(string_view(data, len), parser);
}
ParseResult load_json(const std::string &text, JsonParser parser) {
    return load_json(string_view(text), parser);
}
}  // namespace mental1104

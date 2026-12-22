/// @file
/// cJSON 后端：独占原生树，在同一处实现节点访问和 JSON 编解码。
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

#include "backend.h"
#include "mental1104/extensions/json/codec.h"

#if M1104_HAS_JSON_CJSON
#include "mental1104/foundation/c_api/c_api_compat.h"
COMMON_EXTERN_C_BEGIN
#if M1104_HAS_INCLUDE("cJSON/cJSON.h")
#include <cJSON/cJSON.h>
#else
#include <cJSON.h>
#endif
COMMON_EXTERN_C_END
#endif

namespace mental1104 {
#if M1104_HAS_JSON_CJSON
namespace {
/// 原生根节点的独占所有权，解析后任何 C++ 失败路径都由 RAII 回收。
/// 删除函数读取全局 hooks，因此整个树存活期间必须保持分配/释放配置一致。
using CJsonTree = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

bool contains_non_finite(const cJSON *node) {
    // 按兄弟链和子树遍历，任何一处非法数值都会阻止整份输出，不能只检查根。
    for (const auto *current = node; current; current = current->next) {
        if ((cJSON_IsNumber(current) && !std::isfinite(current->valuedouble)) ||
            contains_non_finite(current->child)) {
            return true;
        }
    }
    return false;
}

DumpResult dump_cjson_document(const cJSON *document) {
    // cJSON 会把非有限数值写成 null，提前拒绝以免静默改变原值的类型。
    if (contains_non_finite(document)) {
        return json_detail::dump_error(
            "cannot serialize a non-finite JSON number");
    }
    // 原生缓冲始终由 cJSON_free 释放，std::string 复制抛异常时也不会泄漏。
    const std::unique_ptr<char, decltype(&cJSON_free)> buffer(
        cJSON_PrintUnformatted(document), &cJSON_free);
    // 打印失败时不构造成功文本；仍让原文档保持可读且由原拥有者管理。
    if (!buffer) {
        return json_detail::dump_error("cJSON serialization failed");
    }
    DumpResult result;
    result.text = buffer.get();
    result.ok = true;
    return result;
}

/// cJSON 文档实现；每个句柄都借用 root_ 独占的树。
/// 只在此文件解释原生指针；JsonDoc 移动不会移动树，析构通过 cJSON_Delete
/// 回收子树。
class CJsonDocument final : public IJsonDocument {
public:
    explicit CJsonDocument(CJsonTree root) : root_(std::move(root)) {}

private:
    DumpResult do_dump() const override {
        return dump_cjson_document(this->root_.get());
    }
    Node do_root() const noexcept override { return this->root_.get(); }
    JsonType do_type(Node node) const noexcept override {
        const auto *value = static_cast<const cJSON *>(node);
        if (cJSON_IsNull(value)) return JsonType::Null;
        if (cJSON_IsBool(value)) return JsonType::Bool;
        if (cJSON_IsNumber(value)) return JsonType::Number;
        if (cJSON_IsString(value)) return JsonType::String;
        if (cJSON_IsArray(value)) return JsonType::Array;
        if (cJSON_IsObject(value)) return JsonType::Object;
        return JsonType::Missing;
    }
    Node do_get(Node node, const string_view &key) const override {
        const auto *value = static_cast<const cJSON *>(node);
        // 非对象统一表现为缺失，不把数组或标量当作对象成员链解释。
        if (!cJSON_IsObject(value)) return nullptr;
        // 比较调用方键的完整字节数；原生键自身仍受 cJSON 的 NUL 结束语义限制。
        for (auto *child = value->child; child; child = child->next) {
            if (child->string && std::strlen(child->string) == key.size() &&
                (key.empty() ||
                    std::memcmp(child->string, key.data(), key.size()) == 0)) {
                return child;
            }
        }
        return nullptr;
    }
    std::size_t do_size(Node node) const noexcept override {
        const auto *value = static_cast<const cJSON *>(node);
        return cJSON_IsArray(value)
                   ? static_cast<std::size_t>(cJSON_GetArraySize(value))
                   : 0;
    }
    Node do_at(Node node, std::size_t index) const noexcept override {
        const auto *value = static_cast<const cJSON *>(node);
        // 收窄前拦截无法由 int 表示的下标，避免 size_t 被截断或变为负数。
        if (!cJSON_IsArray(value) ||
            index >
                static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
            return nullptr;
        }
        return cJSON_GetArrayItem(value, static_cast<int>(index));
    }
    JsonOptional<string_view> do_string(Node node) const override {
        const auto *value = static_cast<const cJSON *>(node);
        if (!cJSON_IsString(value) || !value->valuestring) return {};
        return string_view(value->valuestring);
    }
    JsonOptional<bool> do_bool(Node node) const override {
        const auto *value = static_cast<const cJSON *>(node);
        if (!cJSON_IsBool(value)) return {};
        return cJSON_IsTrue(value) != 0;
    }
    JsonOptional<long long> do_i64(Node node) const override {
        const auto *value = static_cast<const cJSON *>(node);
        return cJSON_IsNumber(value)
                   ? json_detail::signed_integer(value->valuedouble)
                   : JsonOptional<long long>{};
    }
    JsonOptional<unsigned long long> do_u64(Node node) const override {
        const auto *value = static_cast<const cJSON *>(node);
        return cJSON_IsNumber(value)
                   ? json_detail::unsigned_integer(value->valuedouble)
                   : JsonOptional<unsigned long long>{};
    }
    JsonOptional<double> do_f64(Node node) const override {
        const auto *value = static_cast<const cJSON *>(node);
        if (!cJSON_IsNumber(value)) return {};
        return value->valuedouble;
    }
    /// 唯一拥有的原生根；释放根会递归释放所有被视图借用的子节点。
    CJsonTree root_;
};
}  // namespace

ParseResult CJsonParser::do_parse(const string_view &text) const {
    // end 只属于本次调用；原生树一创建就进入 RAII，后续失败也不会遗留资源。
    const char *end = nullptr;
    CJsonTree tree(
        cJSON_ParseWithLengthOpts(text.data(), text.size(), &end, false),
        &cJSON_Delete);
    if (!tree) {
        // 使用本次调用的 end，而不读取线程间共享的 cJSON_GetErrorPtr。
        return json_detail::parse_error("cJSON parse error",
            end ? static_cast<std::size_t>(end - text.data()) : 0);
    }
    std::size_t offset = static_cast<std::size_t>(end - text.data());
    // cJSON 默认接受根之后的额外内容；统一入口要求只剩 JSON 空白。
    while (offset < text.size() &&
           (text[offset] == ' ' || text[offset] == '\t' ||
               text[offset] == '\n' || text[offset] == '\r')) {
        ++offset;
    }
    // 找到根不等于消费了完整输入；尾部垃圾必须按统一契约报告错误。
    if (offset != text.size()) {
        return json_detail::parse_error(
            "unexpected content after JSON root", offset);
    }
    // 最后把树转入地址固定的多态文档，由结果构造函数确认成功所有权。
    return ParseResult(JsonDoc(
        std::unique_ptr<IJsonDocument>(new CJsonDocument(std::move(tree))),
        JsonParser::CJSON));
}

#else
ParseResult CJsonParser::do_parse(const string_view &) const {
    return json_detail::parse_error("cJSON backend is not built");
}
#endif
}  // namespace mental1104

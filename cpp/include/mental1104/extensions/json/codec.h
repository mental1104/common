#pragma once

/// @file
/// JSON 编解码边界：加载文本为独占文档，并将只读文档序列化为独立文本。
#include "mental1104/extensions/json/access.h"
#include "mental1104/foundation/std/string_view_support.h"

namespace mental1104 {
/// 单次序列化结果；成功时 ok=true，text 独占紧凑 JSON 文本。
/// 失败时 text 为空，error 提供 ASCII 诊断；结果不借用输入文档。
struct DumpResult {
    /// 仅完整文本生成成功时为 true，不能以 text 是否为空替代状态检查。
    bool ok{false};
    /// 成功时为空，失败时提供可读诊断，不要求调用方解析错误文案。
    std::string error;
    /// 独立持有的完整 JSON 文本；失败时为空，不借用文档或后端缓冲。
    std::string text;
    explicit operator bool() const noexcept { return this->ok; }
};

DumpResult dump_json(const JsonDoc &document);

/// 单次解析结果，内部独占文档，通过 get() 直接取得借用的根节点。
/// error 用于诊断，offset 是从输入起点计算的错误字节偏移。
struct ParseResult {
    ParseResult() noexcept = default;
    explicit ParseResult(JsonDoc document) noexcept;
    /// 本次输入是否被完整接受；移动后另由布尔判断检查文档是否仍存在。
    bool ok{false};
    /// 成功时为空，失败时保存后端诊断的独立副本。
    std::string error;
    /// 错误相对于输入起点的字节偏移，仅失败时有意义；0 也可能是首字节错误。
    std::size_t offset{0};
    JsonValueView get() const noexcept;
    JsonParser backend() const noexcept;
    explicit operator bool() const noexcept;

private:
    /// 独占后端文档；移动结果保留节点地址，销毁或覆盖结果使旧视图失效。
    JsonDoc document_;
    friend DumpResult dump_json(const ParseResult &result);
};

DumpResult dump_json(const ParseResult &result);
/// 可替换的解析入口；每次产生独立文档，文档不依赖解析器存活。
/// 公共入口固定输入校验，派生类仅实现 do_parse，不能覆写 parse 绕过校验。
/// 并发限制由具体后端决定；const 入口不代表第三方库没有进程级状态。
class IJsonParser {
public:
    virtual ~IJsonParser();
    virtual ParseResult parse(const string_view &text) const final {
        // 空输入不能构成 JSON，也不能交给依赖有效首字节的后端。
        if (text.empty()) return input_error(0);
        const auto nul = text.find('\0');
        // 原始 NUL 会让部分 SDK 提前结束；转义的 \\u0000 不受此检查影响。
        if (nul != string_view::npos) return input_error(nul);
        return this->do_parse(text);
    }

protected:
    virtual ParseResult do_parse(const string_view &text) const = 0;

private:
    static ParseResult input_error(std::size_t offset);
};
ParseResult load_json(
    const string_view &text, JsonParser parser = JsonParser::CJSON);
ParseResult load_json(const char *text, JsonParser parser = JsonParser::CJSON);
ParseResult load_json(
    const char *data, std::size_t len, JsonParser parser = JsonParser::CJSON);
ParseResult load_json(
    const std::string &text, JsonParser parser = JsonParser::CJSON);

/// 无实例缓存的 cJSON 适配器，原生节点和释放规则仅存在于实现文件。
/// 底层仍写进程级错误状态，不承诺并发解析。
/// 原生文档及打印缓冲全部释放之前，不得切换 cJSON 全局内存 hooks。
class CJsonParser final : public IJsonParser {
private:
    ParseResult do_parse(const string_view &text) const override;
};

/// 无状态 RapidJSON 适配器，每次创建独立 Document 与 allocator。
/// 文档解析后保持只读，已有文档不会被后续 parse 调用复用或覆盖。
class RapidJsonParser final : public IJsonParser {
private:
    ParseResult do_parse(const string_view &text) const override;
};

/// 无状态 nlohmann JSON 适配器，原生类型仅在私有实现中使用。
/// 每次解析创建独立且只读的 DOM，保留对象成员顺序及完整的 64 位整数。
class NlohmannJsonParser final : public IJsonParser {
private:
    ParseResult do_parse(const string_view &text) const override;
};
}  // namespace mental1104

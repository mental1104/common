/// @file
/// nlohmann JSON 后端：独占 DOM，适配只读节点访问和紧凑文本输出。
/// 原生异常在编解码边界转成统一错误，调用方不需要依赖第三方类型。
#include <algorithm>
#include <limits>
#include <utility>

#include "backend.h"
#include "mental1104/extensions/json/codec.h"
#if M1104_HAS_JSON_NLOHMANN
#include <nlohmann/json.hpp>
#endif

namespace mental1104 {
#if M1104_HAS_JSON_NLOHMANN
namespace {
/// 仅在后端内部使用的 DOM 类型；只读后保持节点地址稳定并保留对象成员顺序。
using NativeJson = nlohmann::ordered_json;

/// 固定地址的原生 DOM 拥有者，所有节点和字符串视图均借用其存储。
/// 不提供原生节点注入或修改入口，解析后不会插入元素或重新分配节点。
class NlohmannJsonDocument final : public IJsonDocument {
public:
    explicit NlohmannJsonDocument(NativeJson &&document)
        : document_(std::move(document)) {}

private:
    DumpResult do_dump() const override {
        try {
            DumpResult result;
            result.text = this->document_.dump();
            result.ok = true;
            return result;
        } catch (const NativeJson::exception &) {
            // 原生编码等错误统一返回诊断，不能把部分输出当作成功结果。
            return json_detail::dump_error(
                "nlohmann JSON serialization failed");
        }
    }
    Node do_root() const noexcept override { return &this->document_; }
    JsonType do_type(Node node) const noexcept override {
        const auto &value = *static_cast<const NativeJson *>(node);
        if (value.is_null()) return JsonType::Null;
        if (value.is_boolean()) return JsonType::Bool;
        if (value.is_number()) return JsonType::Number;
        if (value.is_string()) return JsonType::String;
        if (value.is_array()) return JsonType::Array;
        if (value.is_object()) return JsonType::Object;
        return JsonType::Missing;
    }
    Node do_get(Node node, const string_view &key) const override {
        const auto &value = *static_cast<const NativeJson *>(node);
        if (!value.is_object()) return nullptr;
        const auto found = value.find(key);
        return found == value.end() ? nullptr : &*found;
    }
    std::size_t do_size(Node node) const noexcept override {
        const auto &value = *static_cast<const NativeJson *>(node);
        const auto *array = value.get_ptr<const NativeJson::array_t *>();
        return array ? array->size() : 0;
    }
    Node do_at(Node node, std::size_t index) const noexcept override {
        const auto &value = *static_cast<const NativeJson *>(node);
        const auto *array = value.get_ptr<const NativeJson::array_t *>();
        return array && index < array->size() ? &(*array)[index] : nullptr;
    }
    JsonOptional<string_view> do_string(Node node) const override {
        const auto &value = *static_cast<const NativeJson *>(node);
        const auto *text = value.get_ptr<const NativeJson::string_t *>();
        if (!text) return {};
        return string_view(text->data(), text->size());
    }
    JsonOptional<bool> do_bool(Node node) const override {
        const auto &value = *static_cast<const NativeJson *>(node);
        const auto *flag = value.get_ptr<const NativeJson::boolean_t *>();
        return flag ? JsonOptional<bool>(*flag) : JsonOptional<bool>{};
    }
    JsonOptional<long long> do_i64(Node node) const override {
        const auto &value = *static_cast<const NativeJson *>(node);
        if (const auto *number =
                value.get_ptr<const NativeJson::number_integer_t *>()) {
            return static_cast<long long>(*number);
        }
        if (const auto *number =
                value.get_ptr<const NativeJson::number_unsigned_t *>()) {
            // 无符号整数只在有符号范围内才转换，不依赖原生 get 的隐式收窄。
            if (*number > static_cast<unsigned long long>(
                              (std::numeric_limits<long long>::max)()))
                return {};
            return static_cast<long long>(*number);
        }
        const auto *number =
            value.get_ptr<const NativeJson::number_float_t *>();
        return number ? json_detail::signed_integer(*number)
                      : JsonOptional<long long>{};
    }
    JsonOptional<unsigned long long> do_u64(Node node) const override {
        const auto &value = *static_cast<const NativeJson *>(node);
        if (const auto *number =
                value.get_ptr<const NativeJson::number_unsigned_t *>()) {
            return static_cast<unsigned long long>(*number);
        }
        if (const auto *number =
                value.get_ptr<const NativeJson::number_integer_t *>()) {
            if (*number < 0) return {};
            return static_cast<unsigned long long>(*number);
        }
        const auto *number =
            value.get_ptr<const NativeJson::number_float_t *>();
        return number ? json_detail::unsigned_integer(*number)
                      : JsonOptional<unsigned long long>{};
    }
    JsonOptional<double> do_f64(Node node) const override {
        const auto &value = *static_cast<const NativeJson *>(node);
        if (const auto *number =
                value.get_ptr<const NativeJson::number_float_t *>()) {
            return *number;
        }
        if (const auto *number =
                value.get_ptr<const NativeJson::number_integer_t *>()) {
            return static_cast<double>(*number);
        }
        const auto *number =
            value.get_ptr<const NativeJson::number_unsigned_t *>();
        return number ? JsonOptional<double>(static_cast<double>(*number))
                      : JsonOptional<double>{};
    }
    /// 唯一拥有的 DOM；析构时递归释放节点，所有借用视图随之失效。
    NativeJson document_;
};
}  // namespace

ParseResult NlohmannJsonParser::do_parse(const string_view &text) const {
    try {
        auto document =
            NativeJson::parse(text.data(), text.data() + text.size());
        return ParseResult(
            JsonDoc(std::unique_ptr<IJsonDocument>(
                        new NlohmannJsonDocument(std::move(document))),
                JsonParser::NlohmannJSON));
    } catch (const NativeJson::parse_error &error) {
        // 原生位置从 1 开始，EOF 为 size+1；统一为从 0 开始的有界字节偏移。
        const auto offset =
            error.byte ? (std::min)(error.byte - 1, text.size()) : 0;
        return json_detail::parse_error("nlohmann JSON parse error", offset);
    } catch (const NativeJson::out_of_range &) {
        // 数值溢出异常不提供字节位置；使用 0，而不暴露原生异常或伪造定位。
        return json_detail::parse_error("nlohmann JSON number out of range");
    }
}
#else
ParseResult NlohmannJsonParser::do_parse(const string_view &text) const {
    (void)text;
    return json_detail::parse_error("nlohmann JSON backend is not built");
}
#endif
}  // namespace mental1104

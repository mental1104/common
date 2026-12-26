#pragma once

/// @file
/// JSON 对象访问：逻辑类型、文档所有权、节点视图及调用方类型转换。
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>

#include "mental1104/foundation/std/string_view_support.h"
#include <optional>

namespace mental1104 {
/// 内置后端标识；Custom 用于应用自行实现的解析器，不参与全局注册。
enum class JsonParser { CJSON, RapidJSON, Custom, NlohmannJSON };
/// 节点逻辑类型；Missing 表示查找失败，与有效的 JSON null 区分。
enum class JsonType { Missing, Null, Bool, Number, String, Array, Object };
/// 可选读取结果。
/// 空结果表示缺失或转换失败，合法的 false、0、空字符串仍包含值。
template <typename T>
using JsonOptional = std::optional<T>;

class IJsonDocument;
class JsonDoc;
struct DumpResult;
/// 调用方可特化的转换入口；自定义类型组合公共读取接口，不依赖原生 JSON。
/// @tparam T 调用方需要的具体值类型，成功结果保留该静态类型。
/// @tparam Enable 内置 traits 特化的选择条件，普通调用方沿用默认 void。
/// 预期的类型错误返回空结果；自定义转换及内存分配异常不在统一层吞掉。
template <typename T, typename Enable = void>
struct JsonValueReader;

/// 不拥有资源的只读节点视图；所属文档销毁后不得再使用视图或借用字符串。
/// 复制和遍历视图不会复制 JSON 树，节点句柄仅由所属文档解释。
class JsonValueView {
public:
    /// 数组范围遍历的借用游标，仅供 range-for；不延长所属文档生命周期。
    class ArrayIterator;
    JsonValueView() noexcept = default;
    JsonType type() const noexcept;
    bool is_valid() const noexcept;
    bool is_null() const noexcept;
    bool is_object() const noexcept;
    bool is_array() const noexcept;
    bool is_string() const noexcept;
    bool is_bool() const noexcept;
    bool is_number() const noexcept;

    JsonValueView get(const string_view &key) const;
    JsonValueView get(std::initializer_list<string_view> path) const;
    bool has(const string_view &key) const;
    std::size_t size() const noexcept;
    JsonValueView at(std::size_t index) const noexcept;

    ArrayIterator begin() const noexcept;
    ArrayIterator end() const noexcept;

    template <typename T>
    JsonOptional<T> get_optional() const;
    template <typename T>
    JsonOptional<T> get_optional(const string_view &key) const;
    template <typename T>
    JsonOptional<T> get_optional(std::initializer_list<string_view> path) const;

    string_view as_string(const string_view &def = {}) const;
    std::string as_string_copy(const std::string &def = {}) const;
    bool as_bool(bool def = false) const;
    long long as_i64(long long def = 0) const;
    double as_f64(double def = 0.0) const;

private:
    JsonValueView(const IJsonDocument *owner, const void *node) noexcept;
    JsonOptional<string_view> read_string() const;
    JsonOptional<bool> read_bool() const;
    JsonOptional<long long> read_i64() const;
    JsonOptional<unsigned long long> read_u64() const;
    JsonOptional<double> read_f64() const;

    /// 只读借用的所属文档；该指针不参与引用计数或延长 DOM 生命周期。
    const IJsonDocument *owner_{nullptr};
    /// 只允许 owner_ 解释的原生句柄；nullptr 表示 Missing，不能跨文档混用。
    const void *node_{nullptr};
    friend class IJsonDocument;
    template <typename T, typename Enable>
    friend struct JsonValueReader;
};

/// 按索引借用数组元素的轻量范围游标，不复制数组或缓存元素。
/// 每步读取使用后端 at()，复杂度取决于后端；cJSON 的索引访问需要遍历链表。
class JsonValueView::ArrayIterator {
public:
    JsonValueView operator*() const noexcept;
    ArrayIterator &operator++() noexcept;
    bool operator==(const ArrayIterator &other) const noexcept;
    bool operator!=(const ArrayIterator &other) const noexcept;

private:
    ArrayIterator(JsonValueView array, std::size_t index) noexcept;
    /// 借用所属数组，游标复制不会取得文档所有权。
    JsonValueView array_;
    /// 当前元素索引，必须在解引用前保证未到达末尾。
    std::size_t index_;
    friend class JsonValueView;
};

/// 后端扩展边界：拥有只读 DOM，解释节点句柄并实现基础读取。
/// 派生文档地址固定；存在借用视图时不得修改或销毁 DOM。
/// 统一视图负责拦截空句柄；do_* 接收的非空节点必须属于当前文档。
/// 后端仍需检查节点逻辑类型与索引范围，不能直接触发原生 SDK 断言。
class IJsonDocument {
public:
    virtual ~IJsonDocument();
    IJsonDocument(const IJsonDocument &) = delete;
    IJsonDocument &operator=(const IJsonDocument &) = delete;
    JsonValueView root() const noexcept;

protected:
    /// 句柄只在所属派生文档解释，nullptr 始终表示 Missing。
    using Node = const void *;
    IJsonDocument() = default;
    virtual Node do_root() const noexcept = 0;
    virtual JsonType do_type(Node node) const noexcept = 0;
    virtual Node do_get(Node node, const string_view &key) const = 0;
    virtual std::size_t do_size(Node node) const noexcept = 0;
    virtual Node do_at(Node node, std::size_t index) const noexcept = 0;
    virtual JsonOptional<string_view> do_string(Node node) const = 0;
    virtual JsonOptional<bool> do_bool(Node node) const = 0;
    virtual JsonOptional<long long> do_i64(Node node) const = 0;
    virtual JsonOptional<unsigned long long> do_u64(Node node) const = 0;
    virtual JsonOptional<double> do_f64(Node node) const = 0;
    virtual DumpResult do_dump() const;
    friend class JsonValueView;
    friend DumpResult dump_json(const JsonDoc &document);
};

/// 可移动的独占文档；移动拥有指针不会改变后端地址，已有视图仍有效。
class JsonDoc {
public:
    JsonDoc() noexcept;
    explicit JsonDoc(std::unique_ptr<IJsonDocument> document,
        JsonParser backend = JsonParser::Custom) noexcept;
    ~JsonDoc();
    JsonDoc(JsonDoc &&other) noexcept;
    JsonDoc &operator=(JsonDoc &&other) noexcept;
    JsonDoc(const JsonDoc &) = delete;
    JsonDoc &operator=(const JsonDoc &) = delete;
    bool valid() const noexcept;
    JsonParser backend() const noexcept;
    JsonValueView root() const noexcept;

private:
    /// 唯一资源拥有者；释放或替换该指针会使旧文档的所有借用视图失效。
    std::unique_ptr<IJsonDocument> document_;
    /// 独立保存的诊断标识，不能用于判断 document_ 是否有效或强制转换其类型。
    JsonParser backend_{JsonParser::Custom};
    friend DumpResult dump_json(const JsonDoc &document);
};

/// 布尔读取只接受 JSON 布尔，不转换数值 0/1。
template <>
struct JsonValueReader<bool> {
    static JsonOptional<bool> read(const JsonValueView &value) {
        return value.read_bool();
    }
};

/// 有符号整数读取保留目标类型，收窄前检查范围。
template <typename T>
struct JsonValueReader<T,
    typename std::enable_if<std::is_integral<T>::value &&
                            std::is_signed<T>::value>::type> {
    static JsonOptional<T> read(const JsonValueView &value) {
        const auto number = value.read_i64();
        // 收窄发生在范围检查之后，小数和原生数值越界已由后端严格读取拒绝。
        if (!number || *number < (std::numeric_limits<T>::min)() ||
            *number > (std::numeric_limits<T>::max)()) {
            return {};
        }
        return static_cast<T>(*number);
    }
};

/// 无符号整数读取拒绝负数，并检查目标类型上界。
template <typename T>
struct JsonValueReader<T,
    typename std::enable_if<std::is_integral<T>::value &&
                            std::is_unsigned<T>::value &&
                            !std::is_same<T, bool>::value>::type> {
    static JsonOptional<T> read(const JsonValueView &value) {
        const auto number = value.read_u64();
        // 后端先检查负数与小数，这里继续检查具体无符号目标类型的上界。
        if (!number || *number > (std::numeric_limits<T>::max)()) {
            return {};
        }
        return static_cast<T>(*number);
    }
};

/// 浮点读取允许普通浮点舍入，拒绝非有限值及目标类型溢出。
template <typename T>
struct JsonValueReader<T,
    typename std::enable_if<std::is_floating_point<T>::value>::type> {
    static JsonOptional<T> read(const JsonValueView &value) {
        const auto number = value.read_f64();
        // 先拒绝非有限值与目标类型溢出；其余转换允许普通浮点舍入。
        if (!number || !std::isfinite(*number) ||
            static_cast<long double>(*number) >
                (std::numeric_limits<T>::max)() ||
            static_cast<long double>(*number) <
                -(std::numeric_limits<T>::max)()) {
            return {};
        }
        return static_cast<T>(*number);
    }
};

/// 字符串读取返回独立副本，结果可以比文档活得更久。
template <>
struct JsonValueReader<std::string> {
    static JsonOptional<std::string> read(const JsonValueView &value) {
        const auto text = value.read_string();
        // 空 optional 才是失败；即使字符串长度为 0，也必须返回成功副本。
        if (!text) {
            return {};
        }
        return std::string(text->data(), text->size());
    }
};
/// 标准 string_view 借用文档存储，不延长文档生命周期。
template <>
struct JsonValueReader<std::string_view> {
    static JsonOptional<std::string_view> read(const JsonValueView &value) {
        return value.read_string();
    }
};

template <typename T>
JsonOptional<T> JsonValueView::get_optional() const {
    return JsonValueReader<T>::read(*this);
}
template <typename T>
JsonOptional<T> JsonValueView::get_optional(const string_view &key) const {
    return this->get(key).template get_optional<T>();
}
template <typename T>
JsonOptional<T> JsonValueView::get_optional(
    std::initializer_list<string_view> path) const {
    return this->get(path).template get_optional<T>();
}
}  // namespace mental1104

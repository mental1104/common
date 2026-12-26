/// @file
/// 统一只读访问层：管理文档拥有者、节点借用、类型化读取与默认值语义。
/// 原生句柄只经所属文档的虚函数解释，文档及视图的所有权边界在此集中维护。
#include "mental1104/extensions/json/access.h"

#include <cmath>
#include <limits>
#include <utility>

#include "detail/backend.h"

namespace mental1104 {
namespace json_detail {
JsonOptional<long long> signed_integer(double value) {
    const double bound =
        std::ldexp(1.0, std::numeric_limits<long long>::digits);
    // 正上界不能用 double(LLONG_MAX)：它可能舍入到不可转换的 2^63。
    if (!std::isfinite(value) || std::trunc(value) != value || value < -bound ||
        value >= bound) {
        return {};
    }
    return static_cast<long long>(value);
}
JsonOptional<unsigned long long> unsigned_integer(double value) {
    const double bound =
        std::ldexp(1.0, std::numeric_limits<unsigned long long>::digits);
    // 必须在转换前检查非负性和右开上界，避免浮点转整数触发未定义行为。
    if (!std::isfinite(value) || std::trunc(value) != value || value < 0 ||
        value >= bound) {
        return {};
    }
    return static_cast<unsigned long long>(value);
}

}  // namespace json_detail

IJsonDocument::~IJsonDocument() = default;

JsonValueView IJsonDocument::root() const noexcept {
    return JsonValueView(this, this->do_root());
}

JsonDoc::JsonDoc() noexcept = default;
JsonDoc::JsonDoc(
    std::unique_ptr<IJsonDocument> document, JsonParser backend) noexcept
    : document_(std::move(document)), backend_(backend) {}
JsonDoc::~JsonDoc() = default;
JsonDoc::JsonDoc(JsonDoc &&other) noexcept = default;
JsonDoc &JsonDoc::operator=(JsonDoc &&other) noexcept = default;

bool JsonDoc::valid() const noexcept {
    return static_cast<bool>(this->document_);
}
JsonParser JsonDoc::backend() const noexcept { return this->backend_; }
JsonValueView JsonDoc::root() const noexcept {
    return this->document_ ? this->document_->root() : JsonValueView{};
}

JsonValueView::JsonValueView(
    const IJsonDocument *owner, const void *node) noexcept
    : owner_(owner), node_(node) {}
JsonType JsonValueView::type() const noexcept {
    return this->is_valid() ? this->owner_->do_type(this->node_)
                            : JsonType::Missing;
}
bool JsonValueView::is_valid() const noexcept {
    return this->owner_ && this->node_;
}
bool JsonValueView::is_null() const noexcept {
    return this->type() == JsonType::Null;
}
bool JsonValueView::is_object() const noexcept {
    return this->type() == JsonType::Object;
}
bool JsonValueView::is_array() const noexcept {
    return this->type() == JsonType::Array;
}
bool JsonValueView::is_string() const noexcept {
    return this->type() == JsonType::String;
}
bool JsonValueView::is_bool() const noexcept {
    return this->type() == JsonType::Bool;
}
bool JsonValueView::is_number() const noexcept {
    return this->type() == JsonType::Number;
}
JsonValueView JsonValueView::get(const string_view &key) const {
    return this->is_valid() ? JsonValueView(this->owner_,
                                  this->owner_->do_get(this->node_, key))
                            : JsonValueView{};
}
JsonValueView JsonValueView::get(
    std::initializer_list<string_view> path) const {
    auto current = *this;
    for (const auto &key : path) {
        current = current.get(key);
        // 缺失会沿路径传播，不能把中间节点当成目标类型提前转换。
        if (!current.is_valid()) {
            return {};
        }
    }
    return current;
}
bool JsonValueView::has(const string_view &key) const {
    return this->get(key).is_valid();
}
std::size_t JsonValueView::size() const noexcept {
    return this->is_valid() ? this->owner_->do_size(this->node_) : 0;
}
JsonValueView JsonValueView::at(std::size_t index) const noexcept {
    return this->is_valid() ? JsonValueView(this->owner_,
                                  this->owner_->do_at(this->node_, index))
                            : JsonValueView{};
}
JsonValueView::ArrayIterator JsonValueView::begin() const noexcept {
    return ArrayIterator(*this, 0);
}
JsonValueView::ArrayIterator JsonValueView::end() const noexcept {
    return ArrayIterator(*this, this->size());
}
JsonValueView::ArrayIterator::ArrayIterator(
    JsonValueView array, std::size_t index) noexcept
    : array_(array), index_(index) {}
JsonValueView JsonValueView::ArrayIterator::operator*() const noexcept {
    return this->array_.at(this->index_);
}
JsonValueView::ArrayIterator &
JsonValueView::ArrayIterator::operator++() noexcept {
    ++this->index_;
    return *this;
}
bool JsonValueView::ArrayIterator::operator==(
    const ArrayIterator &other) const noexcept {
    return this->array_.owner_ == other.array_.owner_ &&
           this->array_.node_ == other.array_.node_ &&
           this->index_ == other.index_;
}
bool JsonValueView::ArrayIterator::operator!=(
    const ArrayIterator &other) const noexcept {
    return !(*this == other);
}
JsonOptional<string_view> JsonValueView::read_string() const {
    return this->is_valid() ? this->owner_->do_string(this->node_)
                            : JsonOptional<string_view>{};
}
JsonOptional<bool> JsonValueView::read_bool() const {
    return this->is_valid() ? this->owner_->do_bool(this->node_)
                            : JsonOptional<bool>{};
}
JsonOptional<long long> JsonValueView::read_i64() const {
    return this->is_valid() ? this->owner_->do_i64(this->node_)
                            : JsonOptional<long long>{};
}
JsonOptional<unsigned long long> JsonValueView::read_u64() const {
    return this->is_valid() ? this->owner_->do_u64(this->node_)
                            : JsonOptional<unsigned long long>{};
}
JsonOptional<double> JsonValueView::read_f64() const {
    return this->is_valid() ? this->owner_->do_f64(this->node_)
                            : JsonOptional<double>{};
}
string_view JsonValueView::as_string(const string_view &def) const {
    const auto value = this->read_string();
    return value ? *value : def;
}
std::string JsonValueView::as_string_copy(const std::string &def) const {
    const auto value = this->get_optional<std::string>();
    return value ? *value : def;
}
bool JsonValueView::as_bool(bool def) const {
    const auto value = this->read_bool();
    return value ? *value : def;
}
long long JsonValueView::as_i64(long long def) const {
    const auto integer = this->read_i64();
    if (integer) {
        return *integer;
    }
    const auto number = this->read_f64();
    // 仅为旧默认值接口保留小数截断，严格 optional 读取不走这条路径。
    const auto truncated =
        number ? json_detail::signed_integer(std::trunc(*number))
               : JsonOptional<long long>{};
    return truncated ? *truncated : def;
}
double JsonValueView::as_f64(double def) const {
    const auto value = this->read_f64();
    return value ? *value : def;
}
}  // namespace mental1104

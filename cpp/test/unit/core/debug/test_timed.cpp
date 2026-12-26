#include <gtest/gtest.h>

#include <chrono>
#include <iostream>
#include <memory>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include "mental1104/core/debug/timed.h"
#include "mental1104/foundation/std/environment/compiler_support.h"

/// Timed 行为测试共享的框架入口，无额外准备或清理状态。
class TimedTest : public ::testing::Test {};

int add(int a, int b) { return a + b; }

void dummy_task(int delay_ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
}

TEST_F(TimedTest, MinimalCompleteUsage) {
    // 第三参替代默认控制台观察者；需保留事件时复制值，不保存回调引用。
    std::vector<mental1104::TimedEvent> events;
    /// 保存同步事件快照。
    /// @param event 只在当前回调内有效的借用事件。
    auto observed = mental1104::make_timed(
        add, [&events](const mental1104::TimedEvent &event) {
            events.push_back(event);
        });
    EXPECT_EQ(observed(2, 5), 7);
    ASSERT_EQ(events.size(), 2u);
    EXPECT_EQ(events[0].type, mental1104::TimedEventType::Enter);
    EXPECT_EQ(events[1].type, mental1104::TimedEventType::Exit);
    // duration 仅在 Exit 有效；直接读取原始数据，无需解析控制台文本。
    const std::chrono::duration<double> elapsed = events[1].duration;
    EXPECT_GE(elapsed.count(), 0.0);  // count() 的单位是秒，不设置耗时上限。
}

TEST_F(TimedTest, VoidFunctionExecutesCorrectly) {
    int calls = 0;
    /// 递增外部计数，调用方保证计数器在包装器使用期间存活。
    auto timed_action = mental1104::make_timed([&calls]() { ++calls; },
        mental1104::make_console_timed_observer("VoidFunction"));
    timed_action();
    EXPECT_EQ(calls, 1);
    timed_action();
    EXPECT_EQ(calls, 2);
}

TEST_F(TimedTest, MeasuresExecutionTime) {
    std::vector<mental1104::TimedEvent> events;
    /// @param event 同步事件，复制后用于校验名称、顺序和原始耗时。
    auto timed_dummy = mental1104::make_timed(
        dummy_task, [&events](const mental1104::TimedEvent &event) {
            events.push_back(event);
        });
    timed_dummy(100);
    ASSERT_EQ(events.size(), 2u);
    EXPECT_EQ(events[0].type, mental1104::TimedEventType::Enter);
    EXPECT_EQ(events[1].type, mental1104::TimedEventType::Exit);
    const double seconds = events[1].duration.count();
    EXPECT_GE(seconds, 0.0);
    // 任务等待 100 ms，使用宽松的 50 ms 下限；调度延迟不设上限。
    EXPECT_GE(seconds, 0.05);
}

TEST_F(TimedTest, ThreadSafetyTest) {
    auto timed_add = mental1104::make_timed(
        add, mental1104::make_console_timed_observer("ThreadSafeAdd"));

    std::thread t1([&]() { EXPECT_EQ(timed_add(5, 5), 10); });
    std::thread t2([&]() { EXPECT_EQ(timed_add(10, 20), 30); });

    t1.join();
    t2.join();
}

/// 通过同一组原始名称验证两种偏特化的完整输出格式。
class TimedOutputTest : public ::testing::TestWithParam<std::string> {};

TEST_P(TimedOutputTest, ValueFunctionOutputFormat) {
    const std::string &name = GetParam();
    auto timed_add = mental1104::make_timed(
        add, mental1104::make_console_timed_observer(name));

    // 通过公开 API 捕获进入与退出消息，耗时只约束格式而不约束实际数值。
    testing::internal::CaptureStdout();
    const int result = timed_add(2, 3);
    const std::string output = testing::internal::GetCapturedStdout();

    EXPECT_EQ(result, 5);
    const std::string prefix =
        "Entering " + name + "\nExiting " + (name.empty() ? "" : name + " ");
    EXPECT_TRUE(std::regex_match(
        output, std::regex(prefix + "with [0-9]+\\.[0-9]{10} seconds\n")))
        << output;
}

TEST_P(TimedOutputTest, VoidFunctionOutputFormat) {
    const std::string &name = GetParam();
    auto timed_dummy = mental1104::make_timed(
        dummy_task, mental1104::make_console_timed_observer(name));

    // 无需等待实际时间，直接验证完整输出中的名称、空格和固定精度。
    testing::internal::CaptureStdout();
    timed_dummy(0);
    const std::string output = testing::internal::GetCapturedStdout();

    const std::string prefix =
        "Entering " + name + "\nExiting " + (name.empty() ? "" : name + " ");
    EXPECT_TRUE(std::regex_match(
        output, std::regex(prefix + "with [0-9]+\\.[0-9]{10} seconds\n")))
        << output;
}

INSTANTIATE_TEST_SUITE_P(EmptyAndNamed, TimedOutputTest,
    ::testing::Values(std::string(), std::string("NamedFunction")));

TEST_F(TimedTest, ForwardsMoveOnlyValue) {
    /// 读取转入的独占资源。
    /// @param value 非空独占指针，按值接收所有权。
    /// @return 资源中保存的整数。
    auto timed_value = mental1104::make_timed(
        +[](std::unique_ptr<int> value) -> int { return *value; });
    std::unique_ptr<int> value(new int(37));
    EXPECT_EQ(timed_value(std::move(value)), 37);
    EXPECT_EQ(value, nullptr);

    /// 验证资源已转入 void 函数，返回时释放资源。
    /// @param value 非空独占指针，按值接收所有权。
    auto timed_void = mental1104::make_timed(+[](std::unique_ptr<int> value) {
        ASSERT_NE(value, nullptr);
        EXPECT_EQ(*value, 53);
    });
    std::unique_ptr<int> void_value(new int(53));
    timed_void(std::move(void_value));
    EXPECT_EQ(void_value, nullptr);
}

TEST_F(TimedTest, ForwardsMutableLvalueReference) {
    /// 递增调用方对象并返回修改后的值。
    /// @param value 调用期间有效的可写整数引用。
    /// @return 递增后的整数。
    auto timed_value =
        mental1104::make_timed(+[](int &value) -> int { return ++value; });
    int value = 10;
    EXPECT_EQ(timed_value(value), 11);
    EXPECT_EQ(value, 11);

    /// 递增调用方对象。
    /// @param value 调用期间有效的可写整数引用。
    auto timed_void = mental1104::make_timed(+[](int &value) { ++value; });
    timed_void(value);
    EXPECT_EQ(value, 12);
}

TEST_F(TimedTest, ForwardsConstLvalueReference) {
    /// 返回借用对象的地址以核对身份。
    /// @param value 调用期间有效的只读整数引用。
    /// @return 原对象的只读指针，不转移所有权。
    auto timed_value = mental1104::make_timed(
        +[](const int &value) -> const int * { return &value; });
    const int value = 42;
    EXPECT_EQ(timed_value(value), &value);

    /// 在 void 调用内部核对只读对象的身份与值。
    /// @param value 调用期间有效的只读整数引用。
    /// @param expected 原对象的非空借用指针，不转移所有权。
    auto timed_void =
        mental1104::make_timed(+[](const int &value, const int *expected) {
            EXPECT_EQ(&value, expected);
            EXPECT_EQ(value, 42);
        });
    timed_void(value, &value);
}

TEST_F(TimedTest, ForwardsRvalueReference) {
    /// 在借用字符串末尾追加字符。
    /// @param value 调用期间有效的字符串右值引用，会修改原对象。
    /// @return 追加后的字符串长度。
    auto timed_value = mental1104::make_timed(
        +[](std::string &&value) -> std::string::size_type {
            value += "!";
            return value.size();
        });
    std::string value = "value";
    EXPECT_EQ(timed_value(std::move(value)), 6u);
    EXPECT_EQ(value, "value!");

    /// 在借用字符串末尾追加字符。
    /// @param value 调用期间有效的字符串右值引用，会修改原对象。
    auto timed_void =
        mental1104::make_timed(+[](std::string &&value) { value += "?"; });
    std::string void_value = "void";
    timed_void(std::move(void_value));
    EXPECT_EQ(void_value, "void?");
}

/// 记录目标构造时的复制/移动次数，并维护独立的累计状态。
struct TimedCountingFunctor {
    int *copies;
    int *moves;
    int total;

    TimedCountingFunctor(int &copies, int &moves)
        : copies(&copies), moves(&moves), total(0) {}

    TimedCountingFunctor(const TimedCountingFunctor &other)
        : copies(other.copies), moves(other.moves), total(other.total) {
        ++*this->copies;
    }

    TimedCountingFunctor(TimedCountingFunctor &&other) noexcept
        : copies(other.copies), moves(other.moves), total(other.total) {
        ++*this->moves;
    }

    int operator()(int value) {
        this->total += value;
        return this->total;
    }
};

/// void 仿函数保存独立累计状态，并借用外部整数观测调用结果。
struct TimedVoidFunctor {
    int total;
    int *observed;
    explicit TimedVoidFunctor(int &observed) : total(0), observed(&observed) {}
    void operator()(int value) {
        this->total += value;
        *this->observed = this->total;
    }
};

/// 重载调用运算符的对象必须通过显式签名入口选择适配方式。
struct TimedOverloadedFunctor {
    int operator()(int value) const { return value + 1; }
    void operator()(int &value, int increment) const { value += increment; }
};

/// 独占资源使目标本身不可复制，必须被新入口拒绝。
struct TimedMoveOnlyFunctor {
    std::unique_ptr<int> state;
    int operator()(int value) const { return value; }
};

template <typename Signature, typename F>
auto can_make_timed(
    int) -> decltype(mental1104::make_timed<Signature>(std::declval<F>()),
             std::true_type());
template <typename Signature, typename F>
std::false_type can_make_timed(...);

template <typename F>
auto can_deduce_timed(
    int) -> decltype(mental1104::make_timed(std::declval<F>()),
             std::true_type());
template <typename F>
std::false_type can_deduce_timed(...);

TEST_F(TimedTest, CallableConstraints) {
    static_assert(
        !decltype(can_make_timed<int(int), TimedMoveOnlyFunctor>(0))::value,
        "Move-only callables must be rejected");
    static_assert(!decltype(can_make_timed<int(int), int>(0))::value,
        "Non-callables must be rejected");
    static_assert(
        !decltype(can_make_timed<int(int), decltype(&dummy_task)>(0))::value,
        "Incompatible return types must be rejected");
    static_assert(
        !decltype(can_make_timed<std::string, decltype(&add)>(0))::value,
        "Non-function signatures must be rejected");
    // int 在旧函数指针入口中表示返回类型，不能被新约束误伤。
    static_assert(decltype(can_make_timed<int, decltype(&add)>(0))::value,
        "Explicit return types select the pointer overload");
    EXPECT_TRUE(
        (decltype(can_make_timed<int(int), TimedCountingFunctor>(0))::value));
    static_assert(!decltype(can_deduce_timed<TimedMoveOnlyFunctor>(0))::value,
        "Automatic deduction must reject move-only targets");
    static_assert(!decltype(can_deduce_timed<TimedOverloadedFunctor>(0))::value,
        "Overloaded call operators require an explicit signature");
    using Bound = decltype(std::bind(add, 1, std::placeholders::_1));
    static_assert(!decltype(can_deduce_timed<Bound>(0))::value,
        "Bind objects require an explicit signature");
}

TEST_F(TimedTest, DeducesCapturelessLambdas) {
    /// @param value 输入整数。
    /// @return 输入增加一后的值。
    auto timed_value =
        mental1104::make_timed([](int value) -> int { return value + 1; });
    EXPECT_EQ(timed_value(4), 5);
    /// @param value 将被递增的原对象。
    auto timed_void = mental1104::make_timed([](int &value) { ++value; });
    int value = 8;
    timed_void(value);
    EXPECT_EQ(value, 9);
    static_assert(
        std::is_same<decltype(timed_value), mental1104::Timed<int(int)>>::value,
        "The lambda signature must be deduced");
}

TEST_F(TimedTest, CopiesCapturedState) {
    int initial = 0;
    /// @param step 累加量。
    /// @return 包装器自身捕获的累计值。
    auto timed_value =
        mental1104::make_timed([initial](int step) mutable -> int {
            initial += step;
            return initial;
        });
    EXPECT_EQ(timed_value(2), 2);
    auto value_copy = timed_value;
    EXPECT_EQ(timed_value(3), 5);
    EXPECT_EQ(value_copy(4), 6);
    EXPECT_EQ(initial, 0);

    int observed = 0;
    /// @param step 累加量；内部值状态独立，外部观测引用显式共享。
    auto timed_void =
        mental1104::make_timed([initial, &observed](int step) mutable {
            initial += step;
            observed = initial;
        });
    timed_void(2);
    EXPECT_EQ(observed, 2);
    auto void_copy = timed_void;
    timed_void(3);
    EXPECT_EQ(observed, 5);
    void_copy(4);
    EXPECT_EQ(observed, 6);
}

TEST_F(TimedTest, PreservesFunctorStateAndAvoidsExtraCopies) {
    int copies = 0;
    int moves = 0;
    TimedCountingFunctor source(copies, moves);
    auto timed = mental1104::make_timed(source);
    EXPECT_EQ(copies, 1);
    EXPECT_EQ(timed(2), 2);
    EXPECT_EQ(timed(3), 5);
    EXPECT_EQ(source.total, 0);
    auto copied = timed;
    EXPECT_EQ(copies, 2);
    EXPECT_EQ(copied(4), 9);
    EXPECT_EQ(timed(1), 6);

    copies = 0;
    auto moved = mental1104::make_timed<int(int)>(std::move(source));
    EXPECT_EQ(copies, 0);
    EXPECT_GE(moves, 1);
    EXPECT_EQ(moved(7), 7);
}

TEST_F(TimedTest, CopiesVoidFunctorState) {
    int observed = 0;
    TimedVoidFunctor source(observed);
    auto timed = mental1104::make_timed(source);
    timed(2);
    EXPECT_EQ(observed, 2);
    auto copied = timed;
    timed(3);
    EXPECT_EQ(observed, 5);
    copied(4);
    EXPECT_EQ(observed, 6);
    EXPECT_EQ(source.total, 0);
}

TEST_F(TimedTest, AdaptsFunctionAndBindObjects) {
    std::function<int(int, int)> value_function = add;
    std::function<void(int)> void_function = dummy_task;
    auto timed_value = mental1104::make_timed(value_function);
    auto timed_void = mental1104::make_timed(std::move(void_function));
    EXPECT_EQ(timed_value(2, 5), 7);
    timed_void(0);

    auto bound_value = mental1104::make_timed<int(int)>(
        std::bind(add, std::placeholders::_1, 10));
    int observed = 1;
    auto bound_void = mental1104::make_timed<void(int)>(std::bind(
        TimedOverloadedFunctor(), std::ref(observed), std::placeholders::_1));
    EXPECT_EQ(bound_value(4), 14);
    bound_void(5);
    EXPECT_EQ(observed, 6);
}

TEST_F(TimedTest, SelectsFactoryOverloads) {
    auto typed_return = mental1104::make_timed<int>(add);
    // 指针入口允许显式指定返回类型及全部参数，void 专用入口指定参数包。
    auto typed_args = mental1104::make_timed<int, int, int>(add);
    auto void_args = mental1104::make_timed<int>(dummy_task);
    auto pointer = mental1104::make_timed(&add);
    auto explicit_pointer = mental1104::make_timed<int(int, int)>(add);
    auto void_pointer = mental1104::make_timed(dummy_task);
    auto explicit_void = mental1104::make_timed<void(int)>(dummy_task);
    EXPECT_EQ(typed_return(1, 2), 3);
    EXPECT_EQ(typed_args(7, 8), 15);
    EXPECT_EQ(pointer(3, 4), 7);
    EXPECT_EQ(explicit_pointer(5, 6), 11);
    void_pointer(0);
    void_args(0);
    explicit_void(0);

    TimedOverloadedFunctor overloaded;
    auto value = mental1104::make_timed<int(int)>(overloaded);
    auto action = mental1104::make_timed<void(int &, int)>(overloaded);
    EXPECT_EQ(value(5), 6);
    int target = 4;
    action(target, 3);
    EXPECT_EQ(target, 7);
}

TEST_F(TimedTest, EmptyCallablesThrowWithoutExitMessage) {
    std::function<int(int)> empty_value;
    std::function<void(int)> empty_void;
    int (*null_value)(int) = nullptr;
    void (*null_void)(int) = nullptr;
    auto value = mental1104::make_timed(
        empty_value, mental1104::make_console_timed_observer("EmptyValue"));
    auto action = mental1104::make_timed(
        empty_void, mental1104::make_console_timed_observer("EmptyVoid"));
    auto pointer_value = mental1104::make_timed(
        null_value, mental1104::make_console_timed_observer("NullValue"));
    auto pointer_void = mental1104::make_timed(
        null_void, mental1104::make_console_timed_observer("NullVoid"));
    auto explicit_null = mental1104::make_timed<int(int)>(
        nullptr, mental1104::make_console_timed_observer("Null"));
    auto explicit_null_void = mental1104::make_timed<void(int)>(
        nullptr, mental1104::make_console_timed_observer("NullVoidExplicit"));
    testing::internal::CaptureStdout();
    EXPECT_THROW(value(0), std::bad_function_call);
    EXPECT_THROW(action(0), std::bad_function_call);
    EXPECT_THROW(pointer_value(0), std::bad_function_call);
    EXPECT_THROW(pointer_void(0), std::bad_function_call);
    EXPECT_THROW(explicit_null(0), std::bad_function_call);
    EXPECT_THROW(explicit_null_void(0), std::bad_function_call);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ(output,
        "Entering EmptyValue\nEntering EmptyVoid\n"
        "Entering NullValue\nEntering NullVoid\nEntering Null\nEntering "
        "NullVoidExplicit\n");
}

TEST_F(TimedTest, GenericFactoriesForwardArgumentsAndExceptions) {
    int offset = 2;
    /// @param value 按值接收非空独占资源。
    /// @return 资源值与偏移量之和。
    auto value =
        mental1104::make_timed([offset](std::unique_ptr<int> value) -> int {
            return *value + offset;
        });
    EXPECT_EQ(value(std::unique_ptr<int>(new int(5))), 7);
    int observed = 0;
    /// @param value 按值接收非空独占资源并保存其值。
    auto action = mental1104::make_timed<void(std::unique_ptr<int>)>(
        [&observed](std::unique_ptr<int> value) { observed = *value; });
    action(std::unique_ptr<int>(new int(9)));
    EXPECT_EQ(observed, 9);

    /// @return 不返回，始终抛出目标异常。
    auto throwing_value = mental1104::make_timed(
        []() -> int { throw std::runtime_error("target failure"); },
        mental1104::make_console_timed_observer("ThrowsValue"));
    /// 始终抛出目标异常。
    auto throwing_void = mental1104::make_timed(
        []() { throw std::runtime_error("target failure"); },
        mental1104::make_console_timed_observer("ThrowsVoid"));
    testing::internal::CaptureStdout();
    EXPECT_THROW(throwing_value(), std::runtime_error);
    EXPECT_THROW(throwing_void(), std::runtime_error);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ(output, "Entering ThrowsValue\nEntering ThrowsVoid\n");
}

TEST_F(TimedTest, GenericFactoriesPreserveReferenceCategories) {
    const int increment = 3;
    int target = 2;
    std::string text = "value";
    /// 更新调用方对象并返回只读参数身份。
    /// @param target 可写整数引用，将增加 increment。
    /// @param increment 只读整数引用，不复制原对象。
    /// @param text 字符串右值引用，将追加字符。
    /// @return increment 的借用地址，不转移所有权。
    auto value = mental1104::make_timed([](int &target, const int &increment,
                                            std::string &&text) -> const int * {
        target += increment;
        text += "!";
        return &increment;
    });
    EXPECT_EQ(value(target, increment, std::move(text)), &increment);
    EXPECT_EQ(target, 5);
    EXPECT_EQ(text, "value!");

    const int *observed = nullptr;
    /// 更新调用方对象并通过捕获引用记录只读参数身份。
    /// @param target 可写整数引用，将增加 increment。
    /// @param increment 只读整数引用，不复制原对象。
    /// @param text 字符串右值引用，将追加字符。
    auto action =
        mental1104::make_timed<void(int &, const int &, std::string &&)>(
            [&observed](int &target, const int &increment, std::string &&text) {
                target += increment;
                text += "?";
                observed = &increment;
            });
    action(target, increment, std::move(text));
    EXPECT_EQ(observed, &increment);
    EXPECT_EQ(target, 8);
    EXPECT_EQ(text, "value!?");
}

/// 引用转换测试中的基类对象。
struct TimedReturnBase {
    int value;
};

/// 派生对象到基类的引用转换无需生成临时对象。
struct TimedReturnDerived : TimedReturnBase {};

/// 用户定义转换可以返回稳定引用，但无法仅凭可转换性证明其通用安全性。
struct TimedReferenceProxy {
    int *value;
    operator int &() const { return *this->value; }
};

TEST_F(TimedTest, ReturnsValuesAndMoveOnlyValues) {
    /// @return 新的字符串值，所有权属于调用方。
    auto value =
        mental1104::make_timed([]() -> std::string { return "result"; });
    EXPECT_EQ(value(), "result");

    int target = 17;
    /// @return 新建的独占资源，所有权转移给调用方。
    auto owned = mental1104::make_timed([&target]() -> std::unique_ptr<int> {
        return std::unique_ptr<int>(new int(target));
    });
    std::unique_ptr<int> result = owned();
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(*result, 17);
    EXPECT_NE(result.get(), &target);
}

TEST_F(TimedTest, ReturnsLvalueAndConstLvalueReferences) {
    int target = 11;
    /// @return 借用 target 的可写引用，target 必须比调用结果存活更久。
    auto value =
        mental1104::make_timed([&target]() -> int & { return target; });
    int &result = value();
    EXPECT_EQ(&result, &target);
    result = 23;
    EXPECT_EQ(target, 23);

    /// @return 借用 target 的只读引用，不延长其生命周期。
    auto const_value =
        mental1104::make_timed([&target]() -> const int & { return target; });
    const int &const_result = const_value();
    EXPECT_EQ(&const_result, &target);

    // 显式增加 const 仍直接绑定原对象，不创建整数副本。
    auto added_const = mental1104::make_timed<const int &()>(value);
    EXPECT_EQ(&added_const(), &target);
}

TEST_F(TimedTest, ReturnsRvalueReferences) {
    std::string target = "original";
    /// @return 借用 target 的右值引用，不移动对象也不延长其生命周期。
    auto value = mental1104::make_timed(
        [&target]() -> std::string && { return std::move(target); });
    std::string &&result = value();
    EXPECT_EQ(&result, &target);
    result += "!";
    EXPECT_EQ(target, "original!");

    auto explicit_value = mental1104::make_timed < std::string && () > (value);
    std::string &&explicit_result = explicit_value();
    EXPECT_EQ(&explicit_result, &target);
}

TEST_F(TimedTest, PreservesSafeReferenceConversions) {
    TimedReturnDerived target;
    target.value = 31;
    /// @return 借用派生对象的可写引用。
    auto source = [&target]() -> TimedReturnDerived & { return target; };
    auto base = mental1104::make_timed<TimedReturnBase &()>(source);
    auto const_base = mental1104::make_timed<const TimedReturnBase &()>(source);
    EXPECT_EQ(&base(), static_cast<TimedReturnBase *>(&target));
    EXPECT_EQ(&const_base(), static_cast<const TimedReturnBase *>(&target));
    base().value = 47;
    EXPECT_EQ(target.value, 47);
    // std::function 的 INVOKE 成员指针适配同样能返回稳定的成员引用。
    auto member = mental1104::make_timed<int &(TimedReturnBase &)>(
        &TimedReturnBase::value);
    EXPECT_EQ(&member(target), &target.value);

    /// @return 借用派生对象的右值引用，不移动所指对象。
    auto rvalue_source = [&target]() -> TimedReturnDerived && {
        return std::move(target);
    };
    auto rvalue_base =
        mental1104::make_timed < TimedReturnBase && () > (rvalue_source);
    TimedReturnBase &&result = rvalue_base();
    EXPECT_EQ(&result, static_cast<TimedReturnBase *>(&target));
}

TEST_F(TimedTest, RejectsUnsafeReferenceReturnAdaptations) {
    using Value = int (*)();
    using Lvalue = int &(*)();
    using ConstLvalue = const int &(*)();
    using Rvalue = int && (*)();
    using Derived = TimedReturnDerived &(*)();
    using Proxy = TimedReferenceProxy &(*)();
    static_assert(!decltype(can_make_timed<const int &(), Value>(0))::value,
        "Values must not bind to reference return signatures");
    static_assert(!decltype(can_make_timed < int && (), Value > (0))::value,
        "Values must not bind to rvalue reference return signatures");
    static_assert(!decltype(can_make_timed<const double &(), Lvalue>(0))::value,
        "Numeric conversions must not create reference-bound temporaries");
    static_assert(!decltype(can_make_timed < double && (), Rvalue > (0))::value,
        "Numeric rvalue reference conversions must not create temporaries");
    static_assert(!decltype(can_make_timed<int &(), ConstLvalue>(0))::value,
        "Reference conversions must not remove const");
    static_assert(!decltype(can_make_timed < int && (), Lvalue > (0))::value,
        "Lvalues must not become rvalue references");
    static_assert(!decltype(can_make_timed<int &(), Proxy>(0))::value,
        "User-defined conversions are conservatively rejected");
    static_assert(decltype(can_make_timed<const int &(), Lvalue>(0))::value,
        "Adding const must preserve reference compatibility");
    static_assert(decltype(can_make_timed < int && (), Rvalue > (0))::value,
        "Matching rvalue references must be accepted");
    static_assert(
        decltype(can_make_timed<TimedReturnBase &(), Derived>(0))::value,
        "Derived-to-base references must be accepted");
    static_assert(
        decltype(can_make_timed<const int &(), std::nullptr_t>(0))::value,
        "An empty target is safe because invocation throws");
    EXPECT_TRUE((decltype(can_make_timed<int(), Value>(0))::value));
}

TEST_F(TimedTest, ReferenceReturnExceptionsHaveNoExitMessage) {
    /// @return 不返回引用，始终抛出目标异常。
    auto lvalue = mental1104::make_timed(
        []() -> int & { throw std::runtime_error("reference failure"); },
        mental1104::make_console_timed_observer("LvalueFailure"));
    /// @return 不返回引用，始终抛出目标异常。
    auto rvalue = mental1104::make_timed(
        []() -> int && { throw std::runtime_error("reference failure"); },
        mental1104::make_console_timed_observer("RvalueFailure"));
    testing::internal::CaptureStdout();
    EXPECT_THROW(lvalue(), std::runtime_error);
    EXPECT_THROW(rvalue(), std::runtime_error);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ(output, "Entering LvalueFailure\nEntering RvalueFailure\n");
}

TEST_F(TimedTest, ObserverSelectionAndDisabledNotifications) {
    std::vector<mental1104::TimedEvent> events;
    /// @param event 当前借用事件，保存独立快照。
    mental1104::TimedObserver observer =
        [&events](
            const mental1104::TimedEvent &event) { events.push_back(event); };
    auto pointer = mental1104::make_timed<int, int, int>(add, observer);
    auto action = mental1104::make_timed<int>(dummy_task, observer);
    auto explicit_value = mental1104::make_timed<int(int)>(
        std::bind(add, 2, std::placeholders::_1), observer);
    /// @param value 输入整数。
    /// @return 输入增加一后的值。
    auto deduced = mental1104::make_timed(
        [](int value) -> int { return value + 1; }, observer);
    auto disabled = mental1104::make_timed(add, mental1104::TimedObserver());
    auto disabled_void = mental1104::make_timed<void(int)>(
        dummy_task, mental1104::TimedObserver());
    testing::internal::CaptureStdout();
    EXPECT_EQ(pointer(1, 2), 3);
    action(0);
    EXPECT_EQ(explicit_value(3), 5);
    EXPECT_EQ(deduced(4), 5);
    EXPECT_EQ(disabled(5, 6), 11);
    disabled_void(0);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_TRUE(output.empty());
    ASSERT_EQ(events.size(), 8u);
}

TEST_F(TimedTest, ConsoleObserverOwnsName) {
    std::string name = "OwnedName";
    auto observer = mental1104::make_console_timed_observer(name);
    name = "Changed";
    auto timed = mental1104::make_timed(add, observer);
    auto copied = timed;
    testing::internal::CaptureStdout();
    EXPECT_EQ(timed(1, 2), 3);
    EXPECT_EQ(copied(3, 4), 7);
    const std::string output = testing::internal::GetCapturedStdout();
    const std::string call =
        "Entering OwnedName\nExiting OwnedName with [0-9]+\\.[0-9]{10} "
        "seconds\n";
    EXPECT_TRUE(std::regex_match(output, std::regex(call + call))) << output;
}

TEST_F(TimedTest, CustomObserverOwnsBusinessContext) {
    std::vector<std::string> contexts;
    std::vector<mental1104::TimedEvent> events;
    std::string context = "Request42";
    /// @param event 只消费类型与原始耗时；业务上下文是回调自己的值状态。
    auto timed = mental1104::make_timed(add,
        [context, &contexts, &events](const mental1104::TimedEvent &event) {
            contexts.push_back(context);
            events.push_back(event);
        });
    context = "Other";
    testing::internal::CaptureStdout();
    EXPECT_EQ(timed(2, 5), 7);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_TRUE(output.empty());
    EXPECT_EQ(contexts, (std::vector<std::string>{"Request42", "Request42"}));
    ASSERT_EQ(events.size(), 2u);
    EXPECT_EQ(events[0].type, mental1104::TimedEventType::Enter);
    EXPECT_EQ(events[1].type, mental1104::TimedEventType::Exit);
    EXPECT_GE(events[1].duration.count(), 0.0);
}

TEST_F(TimedTest, ObserverExceptionsAreBestEffort) {
    int notifications = 0;
    /// @param event 当前事件；Enter/Exit 都模拟观测失败。
    mental1104::TimedObserver throwing = [&notifications](
                                             const mental1104::TimedEvent &) {
        ++notifications;
        throw std::bad_alloc();
    };
    auto value = mental1104::make_timed(add, throwing);
    auto action = mental1104::make_timed(dummy_task, throwing);
    int target = 7;
    /// @return 借用 target，观测失败不应影响引用身份。
    auto reference = mental1104::make_timed(
        [&target]() -> int & { return target; }, throwing);
    /// @return 独占资源，所有权转移给调用方。
    auto owned = mental1104::make_timed(
        []() -> std::unique_ptr<int> {
            return std::unique_ptr<int>(new int(9));
        },
        throwing);
    EXPECT_EQ(value(2, 3), 5);
    EXPECT_NO_THROW(action(0));
    EXPECT_EQ(&reference(), &target);
    std::unique_ptr<int> result = owned();
    ASSERT_NE(result, nullptr);
    EXPECT_EQ(*result, 9);
    EXPECT_EQ(notifications, 8);

    /// @return 不返回，目标异常必须穿过失败的 Enter 通知。
    auto failure = mental1104::make_timed(
        []() -> int { throw std::logic_error("target failure"); }, throwing);
    EXPECT_THROW(failure(), std::logic_error);
    EXPECT_EQ(notifications, 9);  // 目标失败后不发送 Exit。
}

TEST_F(TimedTest, CopiesObserverStatePerInstance) {
    std::vector<int> seen;
    int sequence = 0;
    /// @param event 当前事件；每次通知递增本实例的值状态。
    mental1104::TimedObserver observer =
        [sequence, &seen](const mental1104::TimedEvent &) mutable {
            seen.push_back(++sequence);
        };
    auto first = mental1104::make_timed(dummy_task, observer);
    first(0);
    auto copied = first;
    first(0);
    copied(0);
    EXPECT_EQ(seen, (std::vector<int>{1, 2, 3, 4, 3, 4}));
}

TEST_F(TimedTest, ObserverTimeIsExcluded) {
    std::chrono::duration<double> observer_time(0);
    std::chrono::duration<double> measured(0);
    int notifications = 0;
    /// @param event Exit 时保存原始耗时，两种事件都模拟慢观察者。
    auto observer = [&observer_time, &measured, &notifications](
                        const mental1104::TimedEvent &event) {
        const auto start = std::chrono::steady_clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        if (event.type == mental1104::TimedEventType::Exit) {
            measured = event.duration;
        }
        ++notifications;
        observer_time += std::chrono::steady_clock::now() - start;
    };
    auto timed = mental1104::make_timed(dummy_task, observer);
    const auto start = std::chrono::steady_clock::now();
    timed(0);
    const std::chrono::duration<double> total =
        std::chrono::steady_clock::now() - start;
    EXPECT_EQ(notifications, 2);
    EXPECT_GE(measured.count(), 0.0);
    // 不给目标或墙钟设置上限，只检查已知观测时间没有被计入目标区间。
    EXPECT_GE((total - measured).count(), observer_time.count() * 0.9);
}

/// 恢复测试临时改变的 cout 缓冲区、格式、状态和异常掩码。
class TimedCoutGuard {
    std::streambuf *buffer = std::cout.rdbuf();
    std::ios::fmtflags flags = std::cout.flags();
    std::streamsize precision = std::cout.precision();
    std::streamsize width = std::cout.width();
    char fill = std::cout.fill();
    std::ios::iostate state = std::cout.rdstate();
    std::ios::iostate exceptions = std::cout.exceptions();

public:
    ~TimedCoutGuard() {
        std::cout.exceptions(std::ios::goodbit);
        std::cout.rdbuf(this->buffer);
        std::cout.clear(this->state);
        std::cout.flags(this->flags);
        std::cout.precision(this->precision);
        std::cout.width(this->width);
        std::cout.fill(this->fill);
        std::cout.exceptions(this->exceptions);
    }
};

/// 模拟控制台底层写入异常。
class TimedFailingBuffer : public std::streambuf {
protected:
    std::streamsize xsputn(const char *, std::streamsize) override {
        throw std::runtime_error("output failure");
    }
};

TEST_F(TimedTest, DefaultObserverPreservesStreamFormatting) {
    TimedCoutGuard restore;
    std::cout.setf(std::ios::scientific, std::ios::floatfield);
    std::cout.precision(3);
    std::cout.width(17);
    std::cout.fill('#');
    const std::ios::fmtflags flags = std::cout.flags();
    auto timed = mental1104::make_timed(
        add, mental1104::make_console_timed_observer("Format"));
    testing::internal::CaptureStdout();
    EXPECT_EQ(timed(1, 2), 3);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ(std::cout.flags(), flags);
    EXPECT_EQ(std::cout.precision(), 3);
    EXPECT_EQ(std::cout.width(), 17);
    EXPECT_EQ(std::cout.fill(), '#');
    EXPECT_TRUE(std::regex_match(
        output, std::regex("Entering Format\nExiting Format with "
                           "[0-9]+\\.[0-9]{10} seconds\n")));
}

TEST_F(TimedTest, ConsoleOutputExceptionsAreIsolated) {
    TimedFailingBuffer failing;
    TimedCoutGuard restore;
    std::cout.rdbuf(&failing);
    std::cout.exceptions(std::ios::badbit | std::ios::failbit);
    auto timed = mental1104::make_timed(
        add, mental1104::make_console_timed_observer("Failure"));
    EXPECT_EQ(timed(2, 3), 5);
    /// 始终抛出目标异常。
    auto target_failure = mental1104::make_timed(
        []() { throw std::logic_error("target failure"); });
    EXPECT_THROW(target_failure(), std::logic_error);
}

TEST_F(TimedTest, ConsoleMessagesRemainCompleteAcrossThreads) {
    testing::internal::CaptureStdout();
    std::vector<std::thread> workers;
    for (int worker = 0; worker < 4; ++worker) {
        /// 每个线程持有自己的默认包装器，连续执行多次以形成输出竞争。
        workers.emplace_back([worker]() {
            auto timed = mental1104::make_timed(
                dummy_task, mental1104::make_console_timed_observer(
                                "Worker" + std::to_string(worker)));
            for (int call = 0; call < 16; ++call) {
                timed(0);
            }
        });
    }
    for (auto &worker : workers) {
        worker.join();
    }
    const std::string output = testing::internal::GetCapturedStdout();
    std::istringstream lines(output);
    const std::regex enter("Entering Worker([0-3])");
    const std::regex exit(
        "Exiting Worker([0-3]) with [0-9]+\\.[0-9]{10} seconds");
    int enters[4] = {};
    int exits[4] = {};
    std::string line;
    while (std::getline(lines, line)) {
        std::smatch match;
        if (std::regex_match(line, match, enter)) {
            ++enters[std::stoi(match[1].str())];
        } else if (std::regex_match(line, match, exit)) {
            ++exits[std::stoi(match[1].str())];
        } else {
            ADD_FAILURE() << line;
        }
    }
    for (int worker = 0; worker < 4; ++worker) {
        EXPECT_EQ(enters[worker], 16);
        EXPECT_EQ(exits[worker], 16);
    }
}

TEST_F(TimedTest, ObserverCanReenterConsole) {
    auto inner = mental1104::make_timed(
        dummy_task, mental1104::make_console_timed_observer("Inner"));
    /// @param event Enter 时重入默认观察者。
    auto outer = mental1104::make_timed(
        dummy_task, [&inner](const mental1104::TimedEvent &event) {
            if (event.type == mental1104::TimedEventType::Enter) {
                inner(0);
            }
        });
    testing::internal::CaptureStdout();
    outer(0);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_TRUE(std::regex_match(
        output, std::regex("Entering Inner\nExiting Inner with "
                           "[0-9]+\\.[0-9]{10} seconds\n")));
}

TEST_F(TimedTest, DeducesNoexceptSignatures) {
    /// @param value 输入整数。
    /// @return 输入增加一后的值。
    auto callable = [](int value) noexcept -> int { return value + 1; };
    auto value = mental1104::make_timed(callable);
    auto pointer = mental1104::make_timed(+callable);
    EXPECT_EQ(value(4), 5);
    EXPECT_EQ(pointer(5), 6);
    /// @param value 要修改的原对象。
    auto action = mental1104::make_timed([](int &value) noexcept { ++value; });
    int target = 3;
    action(target);
    EXPECT_EQ(target, 4);
}

TEST_F(TimedTest, ExplicitSignatureSupportsGenericLambdas) {
    /// @param value 输入值。
    /// @return 输入增加一后的值。
    auto generic = [](auto value) { return value + 1; };
    auto value = mental1104::make_timed<int(int)>(generic);
    // std::function<void(int)> 按标准语义丢弃目标返回值。
    auto action = mental1104::make_timed<void(int)>(generic);
    EXPECT_EQ(value(5), 6);
    action(5);
}

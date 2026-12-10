#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <regex>
#include <thread>
#include <utility>

#include "mental1104/timed.h" // 假设上面的代码保存在 timed.h 中

using ::testing::HasSubstr;

class TimedTest : public ::testing::Test {
protected:
  void SetUp() override {
    // 在测试前准备工作
  }

  void TearDown() override {
    // 在测试后清理工作
  }
};

// 一个简单的函数：用于返回一个加法结果
int add(int a, int b) { return a + b; }

// 一个简单的函数：用于测试 void 返回值
void dummy_task(int delay_ms) {
  std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));
}

// 测试函数返回值正确性
TEST_F(TimedTest, FunctionReturnsCorrectValue) {
  auto timed_add = mental1104::make_timed(add, "AddFunction");
  EXPECT_EQ(timed_add(2, 3), 5); // 验证返回值
}

// 测试 void 返回值函数的正确性
TEST_F(TimedTest, VoidFunctionExecutesCorrectly) {
  auto timed_dummy = mental1104::make_timed(dummy_task, "VoidFunction");
  timed_dummy(100); // 不验证返回值，仅验证不抛异常
}

/// 解析秒级耗时，验证计时覆盖实际等待且结果非负。
TEST_F(TimedTest, MeasuresExecutionTime) {
  auto timed_dummy = mental1104::make_timed(dummy_task, "TimedTask");

  // 捕获标准输出
  testing::internal::CaptureStdout();
  timed_dummy(100);
  std::string output = testing::internal::GetCapturedStdout();

  // 验证输出日志包含时间
  EXPECT_THAT(output, HasSubstr("Entering TimedTask"));
  EXPECT_THAT(output, HasSubstr("Exiting TimedTask with "));

  // 解析实际输出，避免只有消息前缀正确却没有有效计时结果。
  std::smatch match;
  ASSERT_TRUE(std::regex_search(
      output, match,
      std::regex("Exiting TimedTask with ([+-]?[0-9]+\\.[0-9]+) seconds\n")));
  const double seconds = std::stod(match[1].str());
  EXPECT_GE(seconds, 0.0);
  // 任务等待 100 ms，使用宽松的 50 ms 下限；调度延迟不设上限。
  EXPECT_GE(seconds, 0.05);
}

// 测试辅助函数是否正确包装
TEST_F(TimedTest, MakeTimedHelperWorks) {
  auto timed_add = mental1104::make_timed(add, "AddHelper");
  EXPECT_EQ(timed_add(10, 20), 30);
}

// 测试多线程场景
TEST_F(TimedTest, ThreadSafetyTest) {
  auto timed_add = mental1104::make_timed(add, "ThreadSafeAdd");

  std::thread t1([&]() { EXPECT_EQ(timed_add(5, 5), 10); });
  std::thread t2([&]() { EXPECT_EQ(timed_add(10, 20), 30); });

  t1.join();
  t2.join();
}

/// 通过同一组原始名称验证两种偏特化的完整输出格式。
class TimedOutputTest : public ::testing::TestWithParam<std::string> {};

/// 验证返回值包装器保留结果，并且退出消息使用单个分隔空格。
TEST_P(TimedOutputTest, ValueFunctionOutputFormat) {
  const std::string &name = GetParam();
  auto timed_add = mental1104::make_timed(add, name);

  // 通过公开 API 捕获进入与退出消息，耗时只约束格式而不约束实际数值。
  testing::internal::CaptureStdout();
  const int result = timed_add(2, 3);
  const std::string output = testing::internal::GetCapturedStdout();

  EXPECT_EQ(result, 5);
  const std::string prefix = "Entering " + name + "\nExiting " +
                             (name.empty() ? "" : name + " ");
  EXPECT_TRUE(std::regex_match(
      output, std::regex(prefix + "with [0-9]+\\.[0-9]{10} seconds\n")))
      << output;
}

/// 验证 void 包装器与返回值包装器使用相同的退出消息格式。
TEST_P(TimedOutputTest, VoidFunctionOutputFormat) {
  const std::string &name = GetParam();
  auto timed_dummy = mental1104::make_timed(dummy_task, name);

  // 无需等待实际时间，直接验证完整输出中的名称、空格和固定精度。
  testing::internal::CaptureStdout();
  timed_dummy(0);
  const std::string output = testing::internal::GetCapturedStdout();

  const std::string prefix = "Entering " + name + "\nExiting " +
                             (name.empty() ? "" : name + " ");
  EXPECT_TRUE(std::regex_match(
      output, std::regex(prefix + "with [0-9]+\\.[0-9]{10} seconds\n")))
      << output;
}

INSTANTIATE_TEST_SUITE_P(EmptyAndNamed, TimedOutputTest,
                        ::testing::Values(std::string(),
                                          std::string("NamedFunction")));

/// 验证旧内部接口继续原样消费标签，避免保留旧符号却改变参数语义。
TEST_F(TimedTest, LegacyExitLabelRemainsVerbatim) {
  testing::internal::CaptureStdout();
  mental1104::detail::print_timed_exit("Legacy with ", 0.25);
  mental1104::detail::print_timed_exit("", 0.5);
  const std::string output = testing::internal::GetCapturedStdout();

  EXPECT_EQ(output, "Exiting Legacy with 0.2500000000 seconds\n"
                    "Exiting 0.5000000000 seconds\n");
}

/// 验证两种包装器均能按值接收独占指针，调用后原指针失去所有权。
TEST_F(TimedTest, ForwardsMoveOnlyValue) {
  /// 读取转入的独占资源。
  /// @param value 非空独占指针，按值接收所有权。
  /// @return 资源中保存的整数。
  auto timed_value = mental1104::make_timed(+[](std::unique_ptr<int> value) -> int {
    return *value;
  });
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

/// 验证两种包装器保留左值引用，修改直接作用于原始对象。
TEST_F(TimedTest, ForwardsMutableLvalueReference) {
  /// 递增调用方对象并返回修改后的值。
  /// @param value 调用期间有效的可写整数引用。
  /// @return 递增后的整数。
  auto timed_value = mental1104::make_timed(+[](int &value) -> int {
    return ++value;
  });
  int value = 10;
  EXPECT_EQ(timed_value(value), 11);
  EXPECT_EQ(value, 11);

  /// 递增调用方对象。
  /// @param value 调用期间有效的可写整数引用。
  auto timed_void = mental1104::make_timed(+[](int &value) { ++value; });
  timed_void(value);
  EXPECT_EQ(value, 12);
}

/// 验证两种包装器按 const 左值引用访问原对象，不产生参数副本。
TEST_F(TimedTest, ForwardsConstLvalueReference) {
  /// 返回借用对象的地址以核对身份。
  /// @param value 调用期间有效的只读整数引用。
  /// @return 原对象的只读指针，不转移所有权。
  auto timed_value = mental1104::make_timed(+[](const int &value) -> const int * {
    return &value;
  });
  const int value = 42;
  EXPECT_EQ(timed_value(value), &value);

  /// 在 void 调用内部核对只读对象的身份与值。
  /// @param value 调用期间有效的只读整数引用。
  /// @param expected 原对象的非空借用指针，不转移所有权。
  auto timed_void = mental1104::make_timed(
      +[](const int &value, const int *expected) {
        EXPECT_EQ(&value, expected);
        EXPECT_EQ(value, 42);
      });
  timed_void(value, &value);
}

/// 验证两种包装器保留右值引用，修改仍作用于传入的原始字符串。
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
  auto timed_void = mental1104::make_timed(+[](std::string &&value) {
    value += "?";
  });
  std::string void_value = "void";
  timed_void(std::move(void_value));
  EXPECT_EQ(void_value, "void?");
}

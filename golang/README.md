# Go 工具库

## 核心与扩展

核心包 `github.com/mental1104/common/golang/mental1104` 和子包 `retry` 只使用标准库。原根包的 `MoveFile` 迁至子包 `platform`，Redis 锁和缓存协调迁至 `redisext`。调用方须更新导入路径，消息队列仍按需导入 `mq` 下的实现。在 `golang` 目录可用 `GOWORK=off GOPROXY=off go test ./mental1104 ./mental1104/retry` 验证核心。

## 文件与路径移动

| 类别 | 名称 | 类型 | 定义 / 导入 | 用途 |
|---|---|---|---|---|
| 文件处理 | `MoveFile` | 函数 | `mental1104/platform/file.go`；`github.com/mental1104/common/golang/mental1104/platform` | 文件、目录和链接移动，失败走统一错误通道 |

```go
import (
    "os"
    "path/filepath"
    common "github.com/mental1104/common/golang/mental1104/platform"
)

// example 展示从资源准备到回收的公开调用；返回任一阶段的错误。
func example() error {
    root, err := os.MkdirTemp("", "move-example-")
    if err != nil { return err }
    defer os.RemoveAll(root)
    source, target := filepath.Join(root, "source"), filepath.Join(root, "target")
    if err := os.WriteFile(source, []byte("hello"), 0600); err != nil { return err }
    if err := common.MoveFile(source, target); err != nil { return err }
    data, err := os.ReadFile(target)
    if err != nil { return err }
    if string(data) != "hello" { panic("unexpected move result") }
    if _, err := os.Stat(source); !os.IsNotExist(err) { panic("source remains") }
    return nil
}
```

示例结果：POSIX 返回 `nil`，无标准输出，目标曾包含 `hello`，退出后资源自动回收。
`MoveFile(source, target string, overwrite ...bool) error` 最多接受一个覆盖值，
省略时禁止覆盖，显式覆盖传 `true`；成功返回 `nil`，任一阶段失败返回非空 `error`。
首例见 `mental1104/platform/file_test.go`。

平台：Linux 使用 x/sys 的 `Renameat2`；macOS 排他调用需要 cgo，禁用 cgo 时默认调用明确失败，
显式覆盖仍使用原生 rename。Windows 仅支持同卷，跳过不支持的目录同步。

**成功与失败：** 返回 `nil` 表示目标已就位、源已移除。POSIX 额外执行目录同步；Windows 跳过不支持的目录同步。
本接口不承诺断电持久化。
任一阶段失败均返回非空 `error`。发布前失败保留源和旧目标，尽力回收本次临时项；
发布后失败可能已有目标或部分源残留，错误注明阶段与路径，不回滚已发布目标。
目标发布后的同步失败会停止源清理；源删除后的同步失败同样报告失败。
恢复前先核对两端路径，不能因为失败就假定文件尚未移动，也不能盲目重试。

**调用约束：** `target` 是最终路径，父目录必须存在，不追加文件名、不合并目录。
默认禁止覆盖，由内核原子排他重命名裁决竞争；能力不支持时明确失败，不退化为“先检查再覆盖”。
显式覆盖遵守原生类型规则：POSIX 可替换空目录，非空目录不会被合并。
同路径、硬链接别名和将源目录移入自身后代均拒绝；顶层特殊类型及跨卷树内的 FIFO、设备、socket 等明确拒绝。

**跨卷与元信息：** 只有明确的跨卷错误才进入复制流程。在目标父目录独占创建私有临时容器，
按 64 KiB 分块复制、核对长度并逐字节读回，恢复普通 rwx 权限和 mtime，完成文件/目录同步后原子发布，
再按已核验清单后序删除源并同步目录。不跟随符号链接，仅保留链接文本和 mtime。
跨卷不具备端到端原子性；不保证 uid/gid、ACL、xattr、特权位、稀疏布局或硬链接拓扑。
同卷保留原生 rename 的行为；不额外替调用方刷新之前尚未持久化的源内容。

**并发与中断：** 调用方必须独占源树，并保证祖先目录和目标父目录稳定可信。
身份、大小和时间快照只能发现可观察变化，无法证明复制期间从未发生写入，不能代替排他访问。
清理时不递归删除清单外的新项；清理错误可能留下部分源树。进程崩溃或断电可能遗留私有临时目录，
需要人工核对后回收；本 API 不提供跨卷事务日志或自动重试。



模块路径：`github.com/mental1104/common/golang`。

## 维护规则

新增导出函数、类型、方法、包级工具、命令或可复用实验入口时，必须在同一次变更中更新此 README，写明类别、包路径、用途、最小用法示例和备注。如果 API 已导出但稳定性尚不明确，请标记为 `待复核`。

## 分类

- 集合与字符串包含判断
- HTTP 调用结果分类
- CLI 与实验
- 重试与退避
- Redis 与缓存协调
- 并发与缓存协调
- 并发与韧性

## 用法索引

| 类别 | 名称 | 类型 | 导入 / 路径 | 用途 |
|---|---|---|---|---|
| 集合与字符串包含判断 | `Contains` | 函数 | `github.com/mental1104/common/golang/mental1104` | 对字符串、rune、切片、数组、map 键以及受支持容器指针进行便捷包含判断。 |
| 集合与字符串包含判断 | `InSlice` | 泛型函数 | `github.com/mental1104/common/golang/mental1104` | 以类型安全方式检查切片中是否存在指定值。 |
| 集合与字符串包含判断 | `InMapKey` | 泛型函数 | `github.com/mental1104/common/golang/mental1104` | 以类型安全方式检查 map 中是否存在指定键。 |
| 集合与字符串包含判断 | `InMapValue` | 泛型函数 | `github.com/mental1104/common/golang/mental1104` | 以类型安全方式检查 map 值中是否存在指定值。 |
| 集合与字符串包含判断 | `InString` | 函数 | `github.com/mental1104/common/golang/mental1104` | 检查字符串是否包含子串。 |
| 集合与字符串包含判断 | `InRune` | 函数 | `github.com/mental1104/common/golang/mental1104` | 检查字符串是否包含指定 rune。 |
| 并发与限流 | `TokenBucket`, `ErrNilContext` | 结构体 / 错误值 | `github.com/mental1104/common/golang/mental1104` | 单进程内阻塞获取令牌，并支持 Context 取消。 |
| 并发与韧性 | `CircuitBreaker`, `CircuitBreakerConfig`, `CircuitPermit`, `ErrCircuitOpen`, `Execute` | 状态 / 结构体 / 错误值 / 泛型函数 | `github.com/mental1104/common/golang/mental1104` | 基于失败率和慢调用率保护本地的下游接口调用。 |
| HTTP 调用结果分类 | `ClassifyHTTPOutcome`, `WrapHTTPTransport`, `HTTPOutcome` | 函数 / 类型 | `github.com/mental1104/common/golang/mental1104` | 区分 HTTP 状态失败与网络失败，并包装现有 `http.RoundTripper` 上报结果。 |
| CLI 与实验 | `labctl`, `labs/*` | 命令 | `./golang/cmd/labctl`, `./golang/labs/*` | 可运行的实验 / 演示入口。 |
| 重试与退避 | `retry.Do` | 函数 | `github.com/mental1104/common/golang/mental1104/retry` | 以最大尝试次数、指数退避、抖动、错误分类和 context deadline 控制重试。 |

| 并发与缓存协调 | `SingleFlightGroup`, `SingleFlightResult`, `ErrSingleFlightNilContext` | 泛型结构体 / 错误值 | `github.com/mental1104/common/golang/mental1104` | 合并同一进程内同 Key 的并发调用，等待者可取消等待。 |
| Redis 与缓存协调 | `RedisLock`, `NewRedisLock`, `ErrRedisLockNilContext` | 结构体 / 构造函数 / 错误值 | `github.com/mental1104/common/golang/mental1104/redisext` | 使用 `SET NX PX` 与 owner-check Lua 脚本实现非可重入 Redis 分布式锁。 |
| Redis 与缓存协调 | `RedisSingleFlight`, `NewRedisSingleFlight`, `RedisSingleFlightOptions`, `CacheLookup`, `CacheHit`, `CacheMiss`, `ErrRebuildTimeout` | 泛型结构体 / 函数 / 错误值 | `github.com/mental1104/common/golang/mental1104/redisext` | 组合本地 singleflight、Redis 缓存、分布式锁、轮询等待与可选旧值兜底。 |

## 详情

### AES 加解密

- **类别 / 类型：** 对称加密；`CipherAlgorithm` 枚举型及 `Encrypt`、`Decrypt` 函数。
- **定义位置 / 导入：** `golang/mental1104/encryption.go`；`github.com/mental1104/common/golang/mental1104`。
- **用途：** 使用 Go 标准库兼容 Python 历史 CBC 与六种语言统一的 AES-256-GCM 封装，不新增依赖。

```go
package main

import (
    "fmt"
    mental1104 "github.com/mental1104/common/golang/mental1104"
)

// main 展示公开 API 往返；示例密钥仅用于展示，生产中从安全存储读取。
func main() {
    key := []byte("0123456789abcdef0123456789abcdef")
    ciphertext, err := mental1104.Encrypt("secret", key, nil, mental1104.AESGCM)
    if err != nil { panic(err) }
    plaintext, err := mental1104.Decrypt(ciphertext, key, nil)
    if err != nil { panic(err) }
    fmt.Println(plaintext)
}
```

示例输出：`secret`。加密返回 Base64 `[]byte`，解密返回 UTF-8 `string`；失败返回 `error`，不修改输入切片。
`Encrypt(plaintext, key, salt, algorithms...)` 的算法可省略（`LegacyCBC`），`Decrypt(ciphertext, key, salt, algorithms...)`
省略算法则自动识别 Magic；最多指定一个算法。CBC 的 nil Key 使用 `0ePThPnLaJcWFcRc`，加密必须显式提供 16 字节 salt，nil 或空切片均报错。
每次 CBC 加密应生成新的随机 IV 并保存，解密复用原 IV；仅历史解密允许 nil salt 使用 Key 作为 IV。PKCS#7 与旧线格式不变。
`AESGCM` 必须显式提供 32 字节 Key、nil salt；空 salt 切片也会拒绝。每次生成 12 字节随机 Nonce，16 字节 Tag，无 Padding。
统一封装为 Base64 编码的 `b"mental1104:AES:" + 0x01 + Nonce + Tag + Ciphertext`，Magic 与版本参与认证。
未知版本、截断、认证失败直接返回错误，不降级 CBC；显式 `LegacyCBC` 也拒绝带 Magic 的数据。
预期只接收 GCM 时显式传 `AESGCM`，使损坏或缺失 Magic 的输入被拒绝；调用方负责密钥生成、保存与分发。

### `Contains`

- **类别：** 集合与字符串包含判断
- **类型：** 函数
- **定义位置：** `golang/mental1104/contains.go`
- **导入：** `github.com/mental1104/common/golang/mental1104`
- **用途：** 用统一调用形式处理字符串、rune、切片、数组、map 键和受支持指针的包含判断。

**基础用法：**

```go
package main

import (
	"fmt"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	fmt.Println(mental1104.Contains("golang", "go"))
	fmt.Println(mental1104.Contains([]int{3, 5, 8}, 5))
	fmt.Println(mental1104.Contains(map[string]int{"a": 1}, "a"))
}
```

**示例输出：**

```text
true
true
true
```

**备注：**

- `Contains` 对 map 使用键存在语义。
- 热路径或需要类型安全时，优先使用下面的泛型辅助函数。

### `InSlice`

- **类别：** 集合与字符串包含判断
- **类型：** 泛型函数
- **定义位置：** `golang/mental1104/contains.go`
- **导入：** `github.com/mental1104/common/golang/mental1104`
- **用途：** 检查可比较值是否存在于切片中。

**基础用法：**

```go
package main

import (
	"fmt"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	fmt.Println(mental1104.InSlice([]string{"a", "b"}, "b"))
}
```

**示例输出：**

```text
true
```

### `InMapKey`

- **类别：** 集合与字符串包含判断
- **类型：** 泛型函数
- **定义位置：** `golang/mental1104/contains.go`
- **导入：** `github.com/mental1104/common/golang/mental1104`
- **用途：** 检查 map 中是否存在指定键。

**基础用法：**

```go
package main

import (
	"fmt"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	values := map[string]int{"a": 1}
	fmt.Println(mental1104.InMapKey(values, "a"))
}
```

**示例输出：**

```text
true
```

### `InMapValue`

- **类别：** 集合与字符串包含判断
- **类型：** 泛型函数
- **定义位置：** `golang/mental1104/contains.go`
- **导入：** `github.com/mental1104/common/golang/mental1104`
- **用途：** 检查可比较值是否存在于 map 的值集合中。

**基础用法：**

```go
package main

import (
	"fmt"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	values := map[string]int{"a": 1}
	fmt.Println(mental1104.InMapValue(values, 1))
}
```

**示例输出：**

```text
true
```

### `InString`

- **类别：** 集合与字符串包含判断
- **类型：** 函数
- **定义位置：** `golang/mental1104/contains.go`
- **导入：** `github.com/mental1104/common/golang/mental1104`
- **用途：** 检查字符串是否包含子串。

**基础用法：**

```go
package main

import (
	"fmt"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	fmt.Println(mental1104.InString("golang", "go"))
}
```

**示例输出：**

```text
true
```

### `InRune`

- **类别：** 集合与字符串包含判断
- **类型：** 函数
- **定义位置：** `golang/mental1104/contains.go`
- **导入：** `github.com/mental1104/common/golang/mental1104`
- **用途：** 检查字符串是否包含指定 rune。

**基础用法：**

```go
package main

import (
	"fmt"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	fmt.Println(mental1104.InRune("golang", 'g'))
}
```

**示例输出：**

```text
true
```

### `TokenBucket`

- **类别：** 并发与限流
- **类型：** 结构体、构造函数、方法、错误值
- **定义位置：** `golang/mental1104/token_bucket.go`
- **导入：** `mental1104 "github.com/mental1104/common/golang/mental1104"`
- **用途：** 在单个 Go 进程内按长期速率和突发容量阻塞获取执行资格；等待过程支持 `context.Context` 取消。

**基础用法：**

```go
package main

import (
	"context"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	bucket, err := mental1104.NewTokenBucket(20, 3)
	if err != nil {
		panic(err)
	}

	if err := bucket.Acquire(context.Background()); err != nil {
		panic(err)
	}
	bucket.Release()
}
```

**备注：**

- 创建时为满桶；`Acquire` 每次消费一个令牌，令牌通过单调时间按需补充，不创建后台 goroutine。
- `Release` 是空操作，完成任务后不会归还速率额度。
- `nil` Context 返回 `ErrNilContext`；取消返回 `context.Canceled` 或 `context.DeadlineExceeded`，且不消费令牌。
- 状态仅在单进程内有效；每个等待者拥有独立 Timer，不保证严格公平，也不提供 `TryAcquire`、批量获取或指标。

### HTTP 调用结果分类

- **类别：** HTTP 调用结果分类
- **名称：** `HTTPOutcomeKind`, `HTTPOutcome`, `ClassifyHTTPOutcome`, `WrapHTTPTransport`
- **类型：** 枚举类型、结构体、函数、`http.RoundTripper` 中间件
- **定义位置：** `golang/mental1104/http_failure.go`
- **导入：** `mental1104 "github.com/mental1104/common/golang/mental1104"`
- **用途：** 在网关或其他出站 HTTP 调用中区分“已经收到失败状态码”和“尚未获得有效 HTTP 响应的网络错误”。

**基础用法：**

```go
package main

import (
	"fmt"
	"net/http"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	client := &http.Client{
		Transport: mental1104.WrapHTTPTransport(
			http.DefaultTransport,
			func(request *http.Request, outcome mental1104.HTTPOutcome) {
				fmt.Println(request.URL.Host, outcome.Kind.String(), outcome.StatusCode)
			},
		),
	}

	response, err := client.Get("https://example.com")
	if response != nil {
		defer response.Body.Close()
	}
	_ = err
}
```

**示例结果：**

```text
example.com success 200
```

**429/503 vs EOF 实验：**

```bash
cd golang
go run ./labs/http_failure
```

**实验输出：**

```text
scenario=429 do_error=false status_readable=true status_code=429 kind=http_status_failure
scenario=503 do_error=false status_readable=true status_code=503 kind=http_status_failure
scenario=eof do_error=true status_readable=false status_code=0 kind=network_failure
```

**备注：**

- `429` 和 `503` 已经形成合法 HTTP 响应，因此 `client.Do` 不返回网络 error，`resp.StatusCode` 可读。
- 直接断连发生在服务端写出 HTTP 状态行之前，因此 `client.Do` 返回 error，通常没有可读取的 response。
- 包装器不消费响应体、不关闭连接，也不把 `4xx/5xx` 转换成 Go error。
- 本能力不实现自动重试；是否重试仍需结合请求幂等性、请求体可重放性和业务语义决定。
- observer 可能被并发调用，并且其 panic 不会被包装器恢复。

### `CircuitBreaker`

- **类别：** 并发与韧性
- **类型：** 状态、配置、结构体、许可、快照、错误值和泛型函数
- **定义位置：** `golang/mental1104/circuit_breaker.go`
- **导入：** `mental1104 "github.com/mental1104/common/golang/mental1104"`
- **用途：** 在调用方进程内按下游服务与接口维护 Closed / Open / Half-Open 状态，基于精确时间滑窗统计系统失败和慢调用。

**基础用法：**

```go
config := mental1104.DefaultCircuitBreakerConfig()
breaker, err := mental1104.NewCircuitBreaker(config)
if err != nil {
    panic(err)
}
result, err := mental1104.ExecuteOrFallback(
    breaker,
    reserveStock,
    func(err error) bool { return !errors.Is(err, ErrInventoryShortage) },
    func(*mental1104.CircuitOpenError) (ReserveResult, error) {
        return cachedUnavailableResult(), nil
    },
)
```

**备注：**

- `RecordIgnored` 用于库存不足、参数错误等正常业务结果；它不进入 Closed 统计窗口，在 Half-Open 中只要不超慢阈值就视为健康探针。
- `ErrorClassifier` 返回 `true` 表示系统失败；传 `nil` 时所有非空 error 都计为失败。fallback 只在 `TryAcquire` 返回 `ErrCircuitOpen` 时执行。
- Half-Open 每轮最多发放配置数量的探针；任一失败或慢探针立即重新 Open，达到成功条件且没有在途探针后 Closed。
- 统计使用 Go `time.Time` 的单调部分；实现线程安全、无后台 goroutine，并提供 `Snapshot` 与 `WithStateChangeListener`。
- 熔断器不负责超时、限并发或重试。Open 状态应禁止重试，并与 Context 超时、Bulkhead、有限重试和 jitter 配套使用。
- 应按“下游服务 + 接口 + 调用类型”创建实例，不要做成 Redis 集中式熔断器，也不要按高基数业务 ID 建实例。

### 实验命令

- **类别：** CLI 与实验
- **类型：** 命令包
- **定义位置：** `golang/cmd/labctl`, `golang/labs/*`
- **导入 / 路径：** 在 `golang/` 下通过 `go run ./cmd/labctl` 或具体实验目录运行
- **用途：** 运行本地调度器、网络、内存、GC 和 HTTP 失败语义实验演示。

**基础用法：**

```bash
cd golang
go run ./cmd/labctl
go run ./labs/gc/minimal
go run ./labs/http_failure
```

**示例输出：**

```text
labctl demo run: docs/labs/_verify/<YYYYMMDDTHHMMSSZ>
gc minimal demo: <YYYYMMDDTHHMMSSZ>
scenario=429 do_error=false status_readable=true status_code=429 kind=http_status_failure
```

**备注：**

- 待复核：实验是可运行演示，不是稳定的可复用库 API。

### `retry.Do`

- **类别：** 重试与退避
- **类型：** 函数与配置类型
- **定义位置：** `golang/mental1104/retry`
- **导入：** `github.com/mental1104/common/golang/mental1104/retry`
- **用途：** 对短暂网络失败等可重试错误执行指数退避，并由 context 限制总体 deadline。

**基础用法：**

```go
package main

import (
	"context"
	"time"

	"github.com/mental1104/common/golang/mental1104/retry"
)

func main() {
	ctx, cancel := context.WithTimeout(context.Background(), 2*time.Second)
	defer cancel()

	_ = retry.Do(ctx, retry.Options{
		MaxAttempts: 4,
		BaseDelay:   100 * time.Millisecond,
		MaxDelay:    time.Second,
		JitterRatio: 0.2,
		Retryable: func(err error) bool {
			return err != nil
		},
	}, func() error {
		return callRemoteService()
	})
}

func callRemoteService() error { return nil }
```

**备注：**

- `MaxAttempts` 包含第一次调用，因此 4 次尝试最多只会等待 3 次。
- 下一次退避放不进剩余 deadline 时直接返回 `context.DeadlineExceeded`，不会继续 sleep。
- `Sleep`、`Now` 和 `Random` 是测试注入点，普通调用通常留空。
- `Retryable` 应由业务区分临时错误和永久错误；参数错误、认证失败等通常不应重试。

### `SingleFlightGroup`

- **类别：** 并发与缓存协调
- **类型：** 泛型结构体、方法、结果结构体、错误值
- **定义位置：** `golang/mental1104/singleflight.go`
- **导入：** `mental1104 "github.com/mental1104/common/golang/mental1104"`
- **用途：** 按 Key 合并同一进程内的并发调用；首个调用者执行 loader，等待者复用同一值或同一错误。

**基础用法：**

```go
package main

import (
	"context"
	"fmt"

	mental1104 "github.com/mental1104/common/golang/mental1104"
)

func main() {
	var group mental1104.SingleFlightGroup[string, string]
	result, err := group.Do(context.Background(), "product:123", func(context.Context) (string, error) {
		return `{"id":123}`, nil
	})
	if err != nil {
		panic(err)
	}
	fmt.Println(result.Value, result.Shared)
}
```

**备注：**

- `Shared=false` 表示当前调用执行了 loader；同一 in-flight 调用的等待者得到 `Shared=true`。
- 等待者取消 Context 只停止自己的等待，不会删除或破坏正在执行的共享调用。
- leader 的 loader 使用 leader 调用方传入的 Context；loader 返回错误或 panic 后，in-flight 状态会清理，后续调用可以重试。
- 该能力只在当前 Go 进程内生效，不能协调其他 Pod。


### `RedisLock`

- **类别：** Redis 与缓存协调
- **类型：** 结构体、构造函数、方法、错误值
- **定义位置：** `golang/mental1104/redisext/redis_lock.go`
- **导入：** `mental1104 "github.com/mental1104/common/golang/mental1104/redisext"`
- **用途：** 使用随机 owner token、`SET key token NX PX ttl` 和 Lua 校验删除实现非可重入 Redis 分布式锁。

**基础用法：**

```go
lock, err := mental1104.NewRedisLock(client, "singleflight:lock:product:123", 3*time.Second)
if err != nil {
	return err
}
locked, err := lock.TryLock(ctx)
if err != nil {
	return err
}
if locked {
	defer lock.Unlock(context.Background())
	// 重建共享缓存。
}
```

**备注：**

- `TryLock` 只尝试一次，不在库内自旋；调用方决定等待策略。
- `Unlock` 仅在 Redis 中的 token 仍属于当前锁实例时删除 key。
- 锁没有自动续期，也不是可重入锁；任务耗时超过 TTL 时，其他实例可能重新获得锁。


### `RedisSingleFlight`

- **类别：** Redis 与缓存协调
- **类型：** 泛型结构体、构造函数、配置结构体、回调类型、结果结构体、错误值
- **定义位置：** `golang/mental1104/redisext/redis_singleflight.go`
- **导入：** `mental1104 "github.com/mental1104/common/golang/mental1104/redisext"`
- **用途：** 在 Redis 缓存 miss 时，以本地 singleflight 合并当前实例请求，再用 Redis 锁选择一个集群级缓存重建者；未持锁实例轮询缓存并复用结果。

**基础用法：**

```go
package main

import (
	"context"
	"errors"
	"time"

	mental1104 "github.com/mental1104/common/golang/mental1104/redisext"
	redis "github.com/redis/go-redis/v9"
)

func build(client redis.UniversalClient) (*mental1104.RedisSingleFlight[string], error) {
	options := mental1104.DefaultRedisSingleFlightOptions()
	return mental1104.NewRedisSingleFlight[string](
		client,
		func(ctx context.Context, key string) (mental1104.CacheLookup[string], error) {
			value, err := client.Get(ctx, key).Result()
			if errors.Is(err, redis.Nil) {
				return mental1104.CacheMiss[string](), nil
			}
			if err != nil {
				return mental1104.CacheLookup[string]{}, err
			}
			return mental1104.CacheHit(value), nil
		},
		func(ctx context.Context, key, value string, ttl time.Duration) error {
			return client.Set(ctx, key, value, ttl).Err()
		},
		nil, // 可选 stale getter。
		options,
	)
}
```

调用：

```go
result, err := singleflight.GetOrLoad(ctx, "product:123", func(ctx context.Context) (string, error) {
	return queryProductJSON(ctx, 123)
})
if err != nil {
	return err
}
useProductJSON(result.Value)
```

**行为与限制：**

- 顺序为：Redis 首读 → 本地 singleflight → Redis 二次检查 → 尝试锁 → 持锁后再次检查 → loader → 写缓存；未持锁者以 `PollMin`～`PollMax` jitter 轮询。
- `CacheLookup.Found` 明确区分缓存 miss 与缓存中的零值 / 空字符串。
- Redis 读写和锁错误会原样返回，不会静默伪装成 miss。
- 等待超过 `WaitTimeout` 时，若提供 stale getter 且命中，则返回 `Stale=true`；否则返回 `ErrRebuildTimeout`。
- `LockTTL`、`CacheTTL`、等待和轮询参数必须有效；默认锁 TTL 3 秒、缓存 TTL 10 分钟、等待 500ms、轮询 20～50ms。
- 这是集群级回源抑制，不是 exactly-once。网络分区、进程暂停或 loader 超过锁 TTL 时仍可能重复回源；支付、扣款等业务必须使用业务唯一键、数据库约束和幂等记录。

## Kafka 与 Pulsar 消息队列

Go 1.22 及以上可用 [mq/factory](mental1104/mq/factory) 创建生产者和消费者。Kafka 使用 kafka-go，Pulsar 使用 pulsar-client-go，版本见 go.mod。下面的[完整示例](mental1104/mq/examples/bridge_demo/main.go)会创建独立主题和订阅，需在允许自动建主题的测试集群运行。端口按本地映射调整，在 golang 目录执行。

```sh
MQ_BACKEND=kafka KAFKA_BOOTSTRAP_SERVERS=127.0.0.1:29092 go run ./mental1104/mq/examples/bridge_demo
MQ_BACKEND=pulsar PULSAR_SERVICE_URL=pulsar://127.0.0.1:16650 go run ./mental1104/mq/examples/bridge_demo
```

示例先调用 `producer.Send`，再用 `producer.Async().SendAsync` 提交并等待回调。终端应出现同步结果、异步回调结果和两条消费记录（sync-message、async-message）。Kafka 示例会等待分区选出 leader，生产代码应使用已就绪的主题。

回调在后端安排的 goroutine 中执行，共享数据需要同步。每个消费者串行执行 handler。Stop 取消接收，已返回的确认决策仍受 Start 传入的上下文约束。手动确认只能使用当前消费者收到的消息。Kafka 否认消息时重建同组 Reader，未提交的偏移量可能重新分配。Pulsar 使用原生单条否认。Close 等待超时后，释放仍会继续，可再次调用 Close 等待最终结果。

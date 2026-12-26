package mq

// 临时门禁实验用错误的关闭签名验证 Build Go 能阻断合并。
var _ interface{ Close() error } = (*Producer)(nil)

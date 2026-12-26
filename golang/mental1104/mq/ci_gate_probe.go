package mq

import "context"

// 临时门禁实验恢复 Producer 的实际签名，验证同步提交能解除阻断。
var _ interface{ Close(context.Context) error } = (*Producer)(nil)

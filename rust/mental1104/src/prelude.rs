//! 预导入：对外建议 `use mental1104::prelude::*;`
//! 尽量保持精简，避免污染命名空间。
pub use crate::collections::{contains, SortedSlice};
#[cfg(feature = "platform-file")]
pub use crate::file::move_file;

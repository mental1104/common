//! 统一错误定义
use std::fmt;

#[derive(Debug)]
pub enum MentalError {
    InvalidInput(String),
    NotFound,
}

impl fmt::Display for MentalError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::InvalidInput(input) => write!(f, "invalid input: {input}"),
            Self::NotFound => f.write_str("not found"),
        }
    }
}

impl std::error::Error for MentalError {}

pub type Result<T> = std::result::Result<T, MentalError>;

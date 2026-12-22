#pragma once

#include <string>

namespace mental1104 {
namespace encryption {

/// 选择 AES 算法；LEGACY_CBC 仅用于历史兼容，AES_GCM 用于新业务。
enum class CipherAlgorithm { LEGACY_CBC, AES_GCM };

std::string encrypt(const std::string &plaintext,
    const std::string &key = "0ePThPnLaJcWFcRc",
    const std::string *salt = nullptr,
    CipherAlgorithm algorithm = CipherAlgorithm::LEGACY_CBC);

std::string decrypt(const std::string &ciphertext,
    const std::string &key = "0ePThPnLaJcWFcRc",
    const std::string *salt = nullptr);

std::string decrypt(const std::string &ciphertext, const std::string &key,
    const std::string *salt, CipherAlgorithm algorithm);

}  // namespace encryption
}  // namespace mental1104

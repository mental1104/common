#include "mental1104/extensions/crypto/encryption.h"

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <climits>
#include <memory>
#include <stdexcept>

namespace mental1104 {
namespace encryption {
namespace {

const std::string kMagic = "mental1104:AES:";
const std::string kHeader = kMagic + '\x01';
const std::size_t kNonceSize = 12;
const std::size_t kTagSize = 16;
using Context = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
enum class Operation { Encrypt, Decrypt };

int input_size(std::size_t size) {
    if (size > static_cast<std::size_t>(INT_MAX - EVP_MAX_BLOCK_LENGTH)) {
        throw std::invalid_argument("Cipher input is too large");
    }
    return static_cast<int>(size);
}

void require_success(int status, const char *message) {
    if (status != 1) {
        throw std::runtime_error(message);
    }
}

Context make_context(const EVP_CIPHER *cipher, const std::string &key,
    const std::string &iv, Operation operation) {
    Context context(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    if (!context) {
        throw std::runtime_error("Cannot allocate cipher context");
    }
    require_success(EVP_CipherInit_ex(context.get(), cipher, nullptr,
                        reinterpret_cast<const unsigned char *>(key.data()),
                        reinterpret_cast<const unsigned char *>(iv.data()),
                        operation == Operation::Encrypt ? 1 : 0),
        "Cannot initialize cipher");
    return context;
}

std::string finish(EVP_CIPHER_CTX *context, const std::string &data) {
    const int size = input_size(data.size());
    std::string result(data.size() + EVP_MAX_BLOCK_LENGTH, '\0');
    int written = 0;
    require_success(
        EVP_CipherUpdate(context, reinterpret_cast<unsigned char *>(&result[0]),
            &written, reinterpret_cast<const unsigned char *>(data.data()),
            size),
        "Cipher update failed");
    int final_size = 0;
    require_success(EVP_CipherFinal_ex(context,
                        reinterpret_cast<unsigned char *>(&result[0]) + written,
                        &final_size),
        "Cipher authentication or padding verification failed");
    result.resize(static_cast<std::size_t>(written + final_size));
    return result;
}

void authenticate_header(EVP_CIPHER_CTX *context, const std::string &header) {
    int written = 0;
    require_success(EVP_CipherUpdate(context, nullptr, &written,
                        reinterpret_cast<const unsigned char *>(header.data()),
                        input_size(header.size())),
        "Cannot authenticate cipher header");
}

const EVP_CIPHER *legacy_cipher(const std::string &key) {
    switch (key.size()) {
        case 16:
            return EVP_aes_128_cbc();
        case 24:
            return EVP_aes_192_cbc();
        case 32:
            return EVP_aes_256_cbc();
        default:
            throw std::invalid_argument("Invalid Legacy CBC key length");
    }
}

std::string legacy(const std::string &data, const std::string &key,
    const std::string *salt, Operation operation) {
    if (operation == Operation::Encrypt && salt == nullptr) {
        throw std::invalid_argument(
            "Legacy CBC encryption requires an explicit salt (IV)");
    }
    const std::string &iv = salt ? *salt : key;
    if (iv.size() != 16) {
        throw std::invalid_argument("Legacy CBC requires a 16-byte IV");
    }
    const Context context =
        make_context(legacy_cipher(key), key, iv, operation);
    return finish(context.get(), data);
}

void validate_gcm(const std::string &key, const std::string *salt) {
    if (salt) {
        throw std::invalid_argument("AES-GCM does not accept salt");
    }
    if (key.size() != 32) {
        throw std::invalid_argument(
            "AES-256-GCM requires an explicit 32-byte key");
    }
}

std::string encrypt_gcm(
    const std::string &data, const std::string &key, const std::string *salt) {
    validate_gcm(key, salt);
    std::string nonce(kNonceSize, '\0');
    require_success(RAND_bytes(reinterpret_cast<unsigned char *>(&nonce[0]),
                        input_size(nonce.size())),
        "Secure nonce generation failed");
    // OpenSSL GCM 默认 IV 长度为 12 字节，参数由固定协议控制。
    const Context context =
        make_context(EVP_aes_256_gcm(), key, nonce, Operation::Encrypt);
    authenticate_header(context.get(), kHeader);
    const std::string encrypted = finish(context.get(), data);
    std::string tag(kTagSize, '\0');
    require_success(EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_GET_TAG,
                        static_cast<int>(kTagSize), &tag[0]),
        "Cannot read AES-GCM tag");
    return kHeader + nonce + tag + encrypted;
}

std::string decrypt_gcm(const std::string &payload, const std::string &key,
    const std::string *salt) {
    if (payload.compare(0, kMagic.size(), kMagic) != 0 ||
        payload.size() < kHeader.size()) {
        throw std::invalid_argument("Invalid or truncated AES-GCM header");
    }
    if (payload[kMagic.size()] != '\x01') {
        throw std::invalid_argument("Unsupported AES-GCM ciphertext version");
    }
    const std::size_t nonce_end = kHeader.size() + kNonceSize;
    const std::size_t tag_end = nonce_end + kTagSize;
    if (payload.size() < tag_end) {
        throw std::invalid_argument("Truncated AES-GCM ciphertext");
    }
    validate_gcm(key, salt);
    const Context context = make_context(EVP_aes_256_gcm(), key,
        payload.substr(kHeader.size(), kNonceSize), Operation::Decrypt);
    authenticate_header(context.get(), payload.substr(0, kHeader.size()));
    // SET_TAG 接口需要可写地址，复制到局部缓冲区，避免移除输入 const。
    std::string tag = payload.substr(nonce_end, kTagSize);
    require_success(EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_TAG,
                        static_cast<int>(kTagSize), &tag[0]),
        "Cannot set AES-GCM tag");
    return finish(context.get(), payload.substr(tag_end));
}

std::string encode(const std::string &data) {
    if (data.size() > static_cast<std::size_t>(INT_MAX / 4 * 3 - 3)) {
        throw std::invalid_argument("Cipher input is too large for Base64");
    }
    const std::size_t size = 4 * ((data.size() + 2) / 3);
    std::string result(size + 1, '\0');
    const int written =
        EVP_EncodeBlock(reinterpret_cast<unsigned char *>(&result[0]),
            reinterpret_cast<const unsigned char *>(data.data()),
            input_size(data.size()));
    result.resize(static_cast<std::size_t>(written));
    return result;
}

std::string decode(const std::string &data) {
    std::string clean;
    clean.reserve(data.size());
    for (const char c : data) {
        if (c != '\r' && c != '\n') {
            clean.push_back(c);
        }
    }
    if (clean.empty()) {
        return {};
    }
    if (clean.size() % 4 != 0) {
        throw std::invalid_argument("Invalid Base64 ciphertext");
    }
    const std::size_t padding =
        clean.back() != '=' ? 0 : (clean[clean.size() - 2] == '=' ? 2 : 1);
    for (std::size_t i = 0; i < clean.size() - padding; ++i) {
        const char c = clean[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '+' || c == '/')) {
            throw std::invalid_argument("Invalid Base64 ciphertext");
        }
    }
    const int size = input_size(clean.size());
    std::string result(clean.size() / 4 * 3, '\0');
    const int written =
        EVP_DecodeBlock(reinterpret_cast<unsigned char *>(&result[0]),
            reinterpret_cast<const unsigned char *>(clean.data()), size);
    if (written < 0) {
        throw std::invalid_argument("Invalid Base64 ciphertext");
    }
    result.resize(static_cast<std::size_t>(written) - padding);
    return result;
}

std::string decrypt_payload(const std::string &payload, const std::string &key,
    const std::string *salt, CipherAlgorithm algorithm) {
    if (algorithm == CipherAlgorithm::AES_GCM) {
        return decrypt_gcm(payload, key, salt);
    }
    if (algorithm != CipherAlgorithm::LEGACY_CBC) {
        throw std::invalid_argument("Unsupported cipher algorithm");
    }
    if (payload.compare(0, kMagic.size(), kMagic) == 0) {
        throw std::invalid_argument(
            "AES-GCM ciphertext cannot be decrypted with Legacy CBC");
    }
    return legacy(payload, key, salt, Operation::Decrypt);
}

}  // namespace

std::string encrypt(const std::string &plaintext, const std::string &key,
    const std::string *salt, CipherAlgorithm algorithm) {
    switch (algorithm) {
        case CipherAlgorithm::LEGACY_CBC:
            return encode(legacy(plaintext, key, salt, Operation::Encrypt));
        case CipherAlgorithm::AES_GCM:
            return encode(encrypt_gcm(plaintext, key, salt));
        default:
            throw std::invalid_argument("Unsupported cipher algorithm");
    }
}

std::string decrypt(const std::string &ciphertext, const std::string &key,
    const std::string *salt) {
    const std::string payload = decode(ciphertext);
    const CipherAlgorithm algorithm =
        payload.compare(0, kMagic.size(), kMagic) == 0
            ? CipherAlgorithm::AES_GCM
            : CipherAlgorithm::LEGACY_CBC;
    return decrypt_payload(payload, key, salt, algorithm);
}

std::string decrypt(const std::string &ciphertext, const std::string &key,
    const std::string *salt, CipherAlgorithm algorithm) {
    return decrypt_payload(decode(ciphertext), key, salt, algorithm);
}

}  // namespace encryption
}  // namespace mental1104

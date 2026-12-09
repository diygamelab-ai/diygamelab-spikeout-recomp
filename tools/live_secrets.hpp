#pragma once

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(__APPLE__)
#include <CommonCrypto/CommonCryptor.h>
#include <CommonCrypto/CommonDigest.h>
#include <CommonCrypto/CommonHMAC.h>
#include <Security/Security.h>
#include <unistd.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dpapi.h>
#endif

namespace tools::live_secrets {
inline constexpr std::string_view magic = "DIYGLIVE1\n";

#ifdef __APPLE__
inline std::optional<std::array<unsigned char, 64>> key(const std::filesystem::path& file, bool create) {
    constexpr std::string_view service = "DIY Game Lab Spikeout Live";
    const auto account = std::filesystem::absolute(file).lexically_normal().string();
    std::array<unsigned char, 64> secret{};
    UInt32 length = 0;
    void* password = nullptr;
    const OSStatus result = SecKeychainFindGenericPassword(nullptr, static_cast<UInt32>(service.size()), service.data(),
        static_cast<UInt32>(account.size()), account.data(), &length, &password, nullptr);
    if (result == errSecSuccess) {
        if (length == secret.size()) std::copy_n(static_cast<unsigned char*>(password), length, secret.begin());
        SecKeychainItemFreeContent(nullptr, password);
        if (length == secret.size()) return secret;
    }
    if (result != errSecItemNotFound || !create ||
        SecRandomCopyBytes(kSecRandomDefault, secret.size(), secret.data()) != errSecSuccess) return {};
    const auto added = SecKeychainAddGenericPassword(nullptr, static_cast<UInt32>(service.size()), service.data(),
        static_cast<UInt32>(account.size()), account.data(), static_cast<UInt32>(secret.size()), secret.data(), nullptr);
    return added == errSecSuccess ? std::optional(secret) : std::nullopt;
}
#endif

inline std::optional<std::string> transform(const std::filesystem::path& file, std::string_view data, bool encrypt) {
#ifdef __APPLE__
    constexpr std::size_t iv_size = kCCBlockSizeAES128, tag_size = CC_SHA256_DIGEST_LENGTH;
    if (!encrypt && (data.size() <= iv_size + tag_size || (data.size() - iv_size - tag_size) % iv_size)) return {};
    const auto secret = key(file, encrypt);
    if (!secret) return {};
    std::array<unsigned char, iv_size> iv{};
    std::array<unsigned char, tag_size> tag{};
    if (encrypt) {
        if (SecRandomCopyBytes(kSecRandomDefault, iv.size(), iv.data()) != errSecSuccess) return {};
    } else {
        std::copy_n(data.begin(), iv.size(), iv.begin());
        const auto payload = data.substr(0, data.size() - tag.size());
        CCHmac(kCCHmacAlgSHA256, secret->data() + 32, 32, payload.data(), payload.size(), tag.data());
        unsigned int difference = 0;
        for (std::size_t i = 0; i < tag.size(); ++i)
            difference |= static_cast<unsigned char>(data[payload.size() + i]) ^ tag[i];
        if (difference) return {};
        data = payload.substr(iv.size());
    }
    std::string result(data.size() + iv.size(), '\0');
    std::size_t length = 0;
    if (CCCrypt(encrypt ? kCCEncrypt : kCCDecrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding,
                secret->data(), 32, iv.data(), data.data(), data.size(), result.data(), result.size(), &length) != kCCSuccess)
        return {};
    result.resize(length);
    if (encrypt) {
        result.insert(0, reinterpret_cast<const char*>(iv.data()), iv.size());
        CCHmac(kCCHmacAlgSHA256, secret->data() + 32, 32, result.data(), result.size(), tag.data());
        result.append(reinterpret_cast<const char*>(tag.data()), tag.size());
    }
    return result;
#elif defined(_WIN32)
    (void) file;
    DATA_BLOB input{static_cast<DWORD>(data.size()), reinterpret_cast<BYTE*>(const_cast<char*>(data.data()))};
    DATA_BLOB output{};
    const BOOL okay = encrypt ? CryptProtectData(&input, L"DIY Game Lab Spikeout Live", nullptr, nullptr, nullptr,
                                               CRYPTPROTECT_UI_FORBIDDEN, &output)
                              : CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
                                                   CRYPTPROTECT_UI_FORBIDDEN, &output);
    if (!okay) return {};
    std::string result(reinterpret_cast<const char*>(output.pbData), output.cbData);
    LocalFree(output.pbData);
    return result;
#else
    (void) file;
    (void) data;
    (void) encrypt;
    return {};
#endif
}

inline std::optional<std::string> load(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::array<char, 32769> bytes{};
    if (!input) return {};
    input.read(bytes.data(), bytes.size());
    const auto size = static_cast<std::size_t>(input.gcount());
    if (size == bytes.size()) return {};
    const std::string_view data(bytes.data(), size);
    if (data.starts_with(magic)) return transform(path, data.substr(magic.size()), false);
    return std::string(data); // legacy settings, saved as ciphertext when edited
}

inline bool save(const std::filesystem::path& path, std::string_view value) {
    const auto encrypted = transform(path, value, true);
    if (!encrypted || transform(path, *encrypted, false) != value) return false;
    const std::string contents = std::string(magic) + *encrypted;
#if defined(__APPLE__)
    auto pattern = path.string() + ".XXXXXX";
    const int fd = mkstemp(pattern.data());
    if (fd < 0) return false;
    const auto count = write(fd, contents.data(), contents.size());
    const bool synced = count >= 0 && static_cast<std::size_t>(count) == contents.size() && fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    if (synced && closed && rename(pattern.c_str(), path.c_str()) == 0) return true;
    unlink(pattern.c_str());
#elif defined(_WIN32)
    auto temporary = path;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    file.close();
    if (file && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temporary.c_str());
#endif
    return false;
}
} // namespace tools::live_secrets

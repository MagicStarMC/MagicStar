#include "MagicStar/Native/BdsImageVerifier.h"

#include "MagicStar/BackendProfile.h"

#include "ll/api/io/Logger.h"

#include <array>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#    include <Windows.h>
#    include <bcrypt.h>
#    pragma comment(lib, "bcrypt.lib")
#endif

namespace magicstar::native {
#if defined(_WIN32)
namespace {

bool matchesPinnedImage(std::wstring const& candidate) {
    HANDLE file = CreateFileW(
        candidate.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    PUCHAR hashObject = nullptr;
    bool matches = false;
    do {
        if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
            break;
        }
        ULONG objectLength = 0;
        ULONG resultLength = 0;
        if (BCryptGetProperty(
                algorithm,
                BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&objectLength),
                sizeof(objectLength),
                &resultLength,
                0
            ) != 0
            || objectLength == 0) {
            break;
        }
        hashObject = static_cast<PUCHAR>(HeapAlloc(GetProcessHeap(), 0, objectLength));
        if (!hashObject
            || BCryptCreateHash(algorithm, &hash, hashObject, objectLength, nullptr, 0, 0) != 0) {
            break;
        }

        std::array<BYTE, 64 * 1024> buffer{};
        DWORD bytesRead = 0;
        bool reachedEnd = false;
        for (;;) {
            if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead, nullptr)) {
                break;
            }
            if (bytesRead == 0) {
                reachedEnd = true;
                break;
            }
            if (BCryptHashData(hash, buffer.data(), bytesRead, 0) != 0) {
                break;
            }
        }
        if (!reachedEnd) {
            break;
        }

        std::array<BYTE, 32> digest{};
        if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) != 0) {
            break;
        }
        char hex[65]{};
        static constexpr char digits[] = "0123456789ABCDEF";
        for (std::size_t i = 0; i < digest.size(); ++i) {
            hex[i * 2]     = digits[digest[i] >> 4];
            hex[i * 2 + 1] = digits[digest[i] & 0x0F];
        }
        matches = std::string_view(hex, 64) == backend::kBdsImageSha256;
    } while (false);

    if (hash) {
        BCryptDestroyHash(hash);
    }
    if (hashObject) {
        HeapFree(GetProcessHeap(), 0, hashObject);
    }
    if (algorithm) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    CloseHandle(file);
    return matches;
}

} // namespace
#endif

bool verifyBdsImage(ll::io::Logger& logger) {
#if defined(_WIN32)
    std::array<wchar_t, 32768> path{};
    DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) {
        logger.error("MagicStar disabled: unable to resolve BDS executable path for SHA-256 verification");
        return false;
    }

    std::wstring currentPath(path.data(), length);
    std::vector<std::wstring> candidates{currentPath};
    auto separator = currentPath.find_last_of(L"\\/");
    if (separator != std::wstring::npos) {
        auto directory = currentPath.substr(0, separator + 1);
        // LeviLamina's Windows preloader runs from bedrock_server_mod.exe while
        // retaining the exact official image beside it as bedrock_server.exe.bak.
        candidates.push_back(directory + L"bedrock_server.exe.bak");
        candidates.push_back(directory + L"bedrock_server.exe");
    }

    for (auto const& candidate : candidates) {
        if (matchesPinnedImage(candidate)) {
            logger.info("MagicStar verified the pinned BDS SHA-256 image");
            return true;
        }
    }

    logger.error("MagicStar disabled: no loaded or sibling BDS image matches pinned SHA-256");
    return false;
#else
    logger.error("MagicStar disabled: BDS executable SHA-256 verification requires Windows BCrypt");
    return false;
#endif
}

} // namespace magicstar::native

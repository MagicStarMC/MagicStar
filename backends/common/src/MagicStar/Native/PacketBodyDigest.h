#pragma once

#include <array>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#    include <Windows.h>
#    include <bcrypt.h>
#    pragma comment(lib, "bcrypt.lib")
#endif

namespace magicstar::native {

inline std::optional<std::string> Sha256Lowercase(std::string_view body) {
#if defined(_WIN32)
  if (body.size() > std::numeric_limits<ULONG>::max()) {
    return std::nullopt;
  }
  struct HashState {
    std::vector<unsigned char> object;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ~HashState() {
      if (hash) {
        BCryptDestroyHash(hash);
      }
      if (algorithm) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
      }
    }
  } state;
  if (BCryptOpenAlgorithmProvider(&state.algorithm, BCRYPT_SHA256_ALGORITHM,
                                  nullptr, 0) != 0) {
    return std::nullopt;
  }
  ULONG object_length = 0;
  ULONG result_length = 0;
  if (BCryptGetProperty(state.algorithm, BCRYPT_OBJECT_LENGTH,
                        reinterpret_cast<PUCHAR>(&object_length),
                        sizeof(object_length), &result_length, 0) != 0 ||
      object_length == 0) {
    return std::nullopt;
  }
  state.object.resize(object_length);
  if (BCryptCreateHash(state.algorithm, &state.hash, state.object.data(),
                       object_length, nullptr, 0, 0) != 0 ||
      BCryptHashData(state.hash,
                     reinterpret_cast<PUCHAR>(const_cast<char*>(body.data())),
                     static_cast<ULONG>(body.size()), 0) != 0) {
    return std::nullopt;
  }
  std::array<unsigned char, 32> digest{};
  if (BCryptFinishHash(state.hash, digest.data(),
                       static_cast<ULONG>(digest.size()), 0) != 0) {
    return std::nullopt;
  }
  constexpr char kHexDigits[] = "0123456789abcdef";
  std::string hex(digest.size() * 2, '0');
  for (std::size_t index = 0; index < digest.size(); ++index) {
    hex[index * 2] = kHexDigits[digest[index] >> 4];
    hex[index * 2 + 1] = kHexDigits[digest[index] & 0x0f];
  }
  return hex;
#else
  return std::nullopt;
#endif
}

} // namespace magicstar::native

#pragma once

namespace ht::core {

inline constexpr const char* kAppVersion = "1.5.1";

#if defined(__aarch64__) || defined(_M_ARM64)
inline constexpr const char* kReleaseAssetName = "HyperTask-win-arm64.exe";
#elif defined(_WIN64)
inline constexpr const char* kReleaseAssetName = "HyperTask-win-x64.exe";
#else
inline constexpr const char* kReleaseAssetName = "HyperTask-win-x86.exe";
#endif

} // namespace ht::core

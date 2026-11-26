#include "MagicStar/Native/BlockRegistrySnapshot.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include <fstream>
#include <system_error>

#if defined(_WIN32)
#    include <Windows.h>
#endif

namespace magicstar::native {

[[nodiscard]] bool publishNativeBlockRegistry(
    NativeBlockRegistrySnapshot const& snapshot, std::filesystem::path const& outputPath,
    NativeBlockRegistryFailure& failure
) {
    // A failed write or replacement must preserve the previous capture.
    failure.states = static_cast<std::uint32_t>(snapshot.states.size());
    failure.phase = "file_write";
    auto const parent = outputPath.parent_path();
    if (!parent.empty()) { std::filesystem::create_directories(parent); }
    auto stagedPath = outputPath;
    stagedPath += ".pending";
    std::ofstream output(stagedPath, std::ios::binary | std::ios::trunc);
    if (!output) { return false; }
    output.write(snapshot.bytes.data(), static_cast<std::streamsize>(snapshot.bytes.size()));
    output.close();
    auto discardStagedSnapshot = [&] {
        std::error_code cleanupError;
        std::filesystem::remove(stagedPath, cleanupError);
    };
    if (!output) {
        discardStagedSnapshot();
        return false;
    }
    failure.phase = "file_publish";
#if defined(_WIN32)
    if (!MoveFileExW(
            stagedPath.c_str(), outputPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
        )) {
        discardStagedSnapshot();
        return false;
    }
#else
    std::error_code renameError;
    std::filesystem::rename(stagedPath, outputPath, renameError);
    if (renameError) {
        discardStagedSnapshot();
        return false;
    }
#endif
    return true;
}

} // namespace magicstar::native
#endif

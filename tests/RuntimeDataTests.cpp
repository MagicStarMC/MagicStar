#include "MagicStar/Native/VanillaDefinitions.h"

#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;

int main(int argc, char** argv) {
    if (argc != 3) throw std::invalid_argument("pass the generated table directory and a new scratch path");
    const fs::path inputs(argv[1]), root(argv[2]);
    if (!fs::create_directory(root)) throw std::runtime_error("scratch path exists");
    constexpr auto blocks = "start-game.definitions";
    constexpr auto items = "legacy-item-components.bin";
    for (unsigned mask = 0; mask < 4; ++mask) {
        const auto mod = root / std::to_string(mask);
        const auto config = mod / "config", bundled = mod / "data";
        fs::create_directories(bundled);
        fs::create_directory(config);
        fs::copy_file(inputs / blocks, (mask & 1 ? config : bundled) / blocks);
        fs::copy_file(inputs / items, (mask & 2 ? config : bundled) / items);
        const auto definitions = magicstar::native::loadDefinitions(config, mod);
        if (!definitions || definitions->blocks.size() != 98 || definitions->items.size() != 5 ||
            definitions->items.at(712).size() != 86)
            throw std::runtime_error("incorrect first-run or mixed legacy installation");
    }
    for (const auto* file : {blocks, items}) {
        const auto mod = root / file, config = mod / "config";
        fs::create_directories(config);
        fs::create_directory(mod / "data");
        for (const auto* name : {blocks, items}) fs::copy_file(inputs / name, mod / "data" / name);
        fs::copy_file(inputs / file, config / file);
        std::fstream corrupt(config / file, std::ios::binary | std::ios::in | std::ios::out);
        corrupt.put('\0');
        corrupt.close();
        if (magicstar::native::loadDefinitions(config, mod))
            throw std::runtime_error("corrupt override silently replaced with bundled content");
    }
    std::cout << "Fresh install, partial upgrades, full legacy config and both digest guards passed\n";
}

#include <exception>
#include <iostream>

namespace magicstar::tests {
void runProtocolRegistryTests();
void runSessionMapTests();
} // namespace magicstar::tests

int main() {
    try {
        magicstar::tests::runProtocolRegistryTests();
        magicstar::tests::runSessionMapTests();
        std::cout << "MagicStar F001 unit tests passed\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "MagicStar F001 unit test failure: " << error.what() << '\n';
        return 1;
    }
}

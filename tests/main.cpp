#include <exception>
#include <iostream>

namespace magicstar::tests {
void runAdapterContractTests();
void runProtocolRegistryTests();
void runSessionMapTests();
void runFixtureEnvelopeTests();
void runBootstrapContractsTests();
void runCaptureManifestTests();
void runSchemaFingerprintTests();
void runReferencePacketCatalogTests();
void runCatalogBoundSchemaFingerprintTests();
void runReferenceBootstrapCodecTests();
void runReferencePacketFramingTests();
} // namespace magicstar::tests

int main() {
    try {
        magicstar::tests::runAdapterContractTests();
        magicstar::tests::runProtocolRegistryTests();
        magicstar::tests::runSessionMapTests();
        magicstar::tests::runFixtureEnvelopeTests();
        magicstar::tests::runBootstrapContractsTests();
        magicstar::tests::runCaptureManifestTests();
        magicstar::tests::runSchemaFingerprintTests();
        magicstar::tests::runReferencePacketCatalogTests();
        magicstar::tests::runCatalogBoundSchemaFingerprintTests();
        magicstar::tests::runReferenceBootstrapCodecTests();
        magicstar::tests::runReferencePacketFramingTests();
        std::cout << "MagicStar unit tests passed\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "MagicStar unit test failure: " << error.what() << '\n';
        return 1;
    }
}

#include <exception>
#include <iostream>

namespace magicstar::tests {
void runAdapterContractTests();
void runProtocolRegistryTests();
void runSessionMapTests();
void runTranslationCacheTests();
void runFixtureEnvelopeTests();
void runBootstrapContractsTests();
void runCaptureManifestTests();
void runSchemaFingerprintTests();
void runReferencePacketCatalogTests();
void runCatalogBoundSchemaFingerprintTests();
void runReferenceBootstrapCodecTests();
void runReferencePacketFramingTests();
void runProtocolPrimitivesTests();
void runStartGameCodecTests();
void runPreviewStartupTests();
void runPreviewIngressTests();
void runPreviewInventoryPublicationTests();
void runPreviewWorldControlsTests();
void runPreviewCommandAudioTests();
void runPreviewPresentationStateTests();
void runPreviewBackendProjectionTests();
void runTerrainChunkDeliveryTests();
void runSharedPlayPacketsTests();
void runLegacyItemUseTests();
void runLegacyItemRequestsTests();
void runLegacyPlayerNoticesTests();
void runP2259PlayerRequestsTests();
void runP2259BlockItemsTests();
void runP2259ActorBlocksTests();
void runP2259CreativeBlocksTests();
void runP2259TransactionBlocksTests();
void runP2259StackBlocksTests();
void runP2259CraftingBlocksTests();
void runP944MountWindowTests();
void runP975WorldEditRequestsTests();
void runLegacyDisplayNoticesTests();
void runLegacyPlayControlTests();
void runP1001IngressCoverageTests();
void runP1001EgressCoverageTests();
void runP975CodecTests();
void runP944CodecTests();
void runP924CodecTests();
void runP121CodecTests();
void RunP121BootstrapWave2Tests();
void RunP121BootstrapWave3Tests();
void RunP121InventoryWave3Tests();
void runMultiBackendTests();
void RunP121MovementWave3Tests();
void runP121ActorWave3Tests();
void runChatCommands2193Tests();
void runP2193PlayerControlsTests();
void runP2193InventoryFeedbackTests();
void runP2193CreativeCatalogTests();
void runP2193PackControlsTests();
void runP2193DataDrivenUiTests();
void runP2193CameraTests();
void runP2193PlayerAppearanceTests();
void runP2193GearContentTests();
void runP2193WorldEditRequestsTests();
void runP2193EducationContentTests();
void runP2193TrackingDiagnosticsTests();
void runP2193SoundHandlesTests();
void runP2193TelemetryAttributesTests();
void runP2193DebugPresentationTests();
void runP2193CraftingDirectoryTests();
void runP2193DimensionTransitionTests();
void runConnectionProtocolRoutesTests();
void runInventoryBootstrapTests();
void runHookLifecycleTests();
} // namespace magicstar::tests

int main() {
    try {
#if !defined(MAGICSTAR_PROTOCOL_TESTS_ONLY)
        magicstar::tests::runProtocolRegistryTests();
        magicstar::tests::runSessionMapTests();
        magicstar::tests::runTranslationCacheTests();
        magicstar::tests::runConnectionProtocolRoutesTests();
        magicstar::tests::runHookLifecycleTests();
        magicstar::tests::runInventoryBootstrapTests();
        magicstar::tests::runP2193DimensionTransitionTests();
#endif
#if !defined(MAGICSTAR_RUNTIME_TESTS_ONLY)
        magicstar::tests::runProtocolPrimitivesTests();
        magicstar::tests::runStartGameCodecTests();
        magicstar::tests::runPreviewStartupTests();
        magicstar::tests::runPreviewIngressTests();
        magicstar::tests::runPreviewInventoryPublicationTests();
        magicstar::tests::runPreviewWorldControlsTests();
        magicstar::tests::runPreviewCommandAudioTests();
        magicstar::tests::runPreviewPresentationStateTests();
        magicstar::tests::runPreviewBackendProjectionTests();
        magicstar::tests::runTerrainChunkDeliveryTests();
        magicstar::tests::runSharedPlayPacketsTests();
        magicstar::tests::runLegacyItemUseTests();
        magicstar::tests::runLegacyItemRequestsTests();
        magicstar::tests::runLegacyPlayerNoticesTests();
        magicstar::tests::runP2259PlayerRequestsTests();
        magicstar::tests::runP2259BlockItemsTests();
        magicstar::tests::runP2259ActorBlocksTests();
        magicstar::tests::runP2259CreativeBlocksTests();
        magicstar::tests::runP2259TransactionBlocksTests();
        magicstar::tests::runP2259StackBlocksTests();
        magicstar::tests::runP2259CraftingBlocksTests();
        magicstar::tests::runP944MountWindowTests();
        magicstar::tests::runP975WorldEditRequestsTests();
        magicstar::tests::runLegacyDisplayNoticesTests();
        magicstar::tests::runLegacyPlayControlTests();
        magicstar::tests::runP1001IngressCoverageTests();
        magicstar::tests::runP1001EgressCoverageTests();
        magicstar::tests::runP975CodecTests();
        magicstar::tests::runP944CodecTests();
        magicstar::tests::runP924CodecTests();
        magicstar::tests::runP121CodecTests();
        magicstar::tests::RunP121BootstrapWave2Tests();
        magicstar::tests::RunP121BootstrapWave3Tests();
        magicstar::tests::RunP121InventoryWave3Tests();
        magicstar::tests::runMultiBackendTests();
        magicstar::tests::RunP121MovementWave3Tests();
        magicstar::tests::runP121ActorWave3Tests();
        magicstar::tests::runChatCommands2193Tests();
        magicstar::tests::runP2193PlayerControlsTests();
        magicstar::tests::runP2193InventoryFeedbackTests();
        magicstar::tests::runP2193CreativeCatalogTests();
        magicstar::tests::runP2193PackControlsTests();
        magicstar::tests::runP2193DataDrivenUiTests();
        magicstar::tests::runP2193CameraTests();
        magicstar::tests::runP2193PlayerAppearanceTests();
        magicstar::tests::runP2193GearContentTests();
        magicstar::tests::runP2193WorldEditRequestsTests();
        magicstar::tests::runP2193EducationContentTests();
        magicstar::tests::runP2193TrackingDiagnosticsTests();
        magicstar::tests::runP2193SoundHandlesTests();
        magicstar::tests::runP2193TelemetryAttributesTests();
        magicstar::tests::runP2193DebugPresentationTests();
        magicstar::tests::runP2193CraftingDirectoryTests();
        magicstar::tests::runAdapterContractTests();
        magicstar::tests::runFixtureEnvelopeTests();
        magicstar::tests::runBootstrapContractsTests();
        magicstar::tests::runCaptureManifestTests();
        magicstar::tests::runSchemaFingerprintTests();
        magicstar::tests::runReferencePacketCatalogTests();
        magicstar::tests::runCatalogBoundSchemaFingerprintTests();
        magicstar::tests::runReferenceBootstrapCodecTests();
        magicstar::tests::runReferencePacketFramingTests();
#endif
        std::cout << "MagicStar unit tests passed\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "MagicStar unit test failure: " << error.what() << '\n';
        return 1;
    }
}

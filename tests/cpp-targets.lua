local suites = os.scriptdir()
local src = path.join(suites, "../src")

add_requires("nlohmann_json 3.12.0")

local runtime_sources = {
    path.join(src, "MagicStar/ProtocolRegistry.cpp"),
    path.join(suites, "ProtocolRegistryTests.cpp"),
    path.join(suites, "SessionMapTests.cpp"),
    path.join(suites, "OfflineAccountTests.cpp"),
    path.join(suites, "LegacyLoginEnvelopeTests.cpp"),
    path.join(suites, "TranslationCacheTests.cpp"),
    path.join(suites, "ConnectionProtocolRoutesTests.cpp"),
    path.join(suites, "HookLifecycleTests.cpp"),
    path.join(suites, "InventoryBootstrapTests.cpp"),
    path.join(suites, "P2193DimensionTransitionTests.cpp")
}

local protocol_sources = {
    path.join(suites, "AdapterContractTests.cpp"),
    path.join(suites, "BootstrapContractsTests.cpp"),
    path.join(suites, "CaptureManifestTests.cpp"),
    path.join(suites, "CatalogBoundSchemaFingerprintTests.cpp"),
    path.join(suites, "FixtureEnvelopeTests.cpp"),
    path.join(suites, "ProtocolPrimitivesTests.cpp"),
    path.join(suites, "ReferenceBootstrapCodecTests.cpp"),
    path.join(suites, "ReferencePacketCatalogTests.cpp"),
    path.join(suites, "ReferencePacketFramingTests.cpp"),
    path.join(suites, "SchemaFingerprintTests.cpp"),
    path.join(suites, "StartGameCodecTests.cpp"),
    path.join(suites, "PreviewStartupTests.cpp"),
    path.join(suites, "PreviewIngressTests.cpp"),
    path.join(suites, "PreviewInventoryPublicationTests.cpp"),
    path.join(suites, "PreviewWorldControlsTests.cpp"),
    path.join(suites, "PreviewCommandAudioTests.cpp"),
    path.join(suites, "PreviewPresentationStateTests.cpp"),
    path.join(suites, "PreviewBackendProjectionTests.cpp"),
    path.join(src, "MagicStar/PacketAdapters/Preview/PreviewBackendProjection.cpp"),
    path.join(suites, "TerrainChunkDeliveryTests.cpp"),
    path.join(suites, "SharedPlayPacketsTests.cpp"),
    path.join(suites, "LegacyItemUseTests.cpp"),
    path.join(suites, "LegacyItemRequestsTests.cpp"),
    path.join(suites, "LegacyPlayerNoticesTests.cpp"),
    path.join(suites, "P2259PlayerRequestsTests.cpp"),
    path.join(suites, "P2259BlockItemsTests.cpp"),
    path.join(suites, "P2259ActorBlocksTests.cpp"),
    path.join(suites, "P2259CreativeBlocksTests.cpp"),
    path.join(suites, "P2259TransactionBlocksTests.cpp"),
    path.join(suites, "P2259StackBlocksTests.cpp"),
    path.join(suites, "P2259CraftingBlocksTests.cpp"),
    path.join(suites, "P944MountWindowTests.cpp"),
    path.join(suites, "P975WorldEditRequestsTests.cpp"),
    path.join(suites, "LegacyDisplayNoticesTests.cpp"),
    path.join(suites, "LegacyPlayControlTests.cpp"),
    path.join(suites, "P1001IngressCoverageTests.cpp"),
    path.join(suites, "P1001EgressCoverageTests.cpp"),
    path.join(suites, "P975CodecTests.cpp"),
    path.join(suites, "P944CodecTests.cpp"),
    path.join(suites, "P924CodecTests.cpp"),
    path.join(suites, "P121CodecTests.cpp"),
    path.join(suites, "P121BootstrapWave2Tests.cpp"),
    path.join(suites, "P121BootstrapWave3Tests.cpp"),
    path.join(suites, "P121InventoryWave3Tests.cpp"),
    path.join(suites, "MultiBackendTests.cpp"),
    path.join(suites, "P121MovementWave3Tests.cpp"),
    path.join(suites, "P121ActorWave3Tests.cpp"),
    path.join(suites, "P2193ChatCommandsTests.cpp"),
    path.join(suites, "P2193PlayerControlsTests.cpp"),
    path.join(suites, "P2193InventoryFeedbackTests.cpp"),
    path.join(suites, "P2193CreativeCatalogTests.cpp"),
    path.join(suites, "P2193PackControlsTests.cpp"),
    path.join(suites, "P2193DataDrivenUiTests.cpp"),
    path.join(suites, "P2193CameraTests.cpp"),
    path.join(suites, "P2193PlayerAppearanceTests.cpp"),
    path.join(suites, "P2193GearContentTests.cpp"),
    path.join(suites, "P2193WorldEditRequestsTests.cpp"),
    path.join(suites, "P2193EducationContentTests.cpp"),
    path.join(suites, "P2193TrackingDiagnosticsTests.cpp"),
    path.join(suites, "P2193SoundHandlesTests.cpp"),
    path.join(suites, "P2193TelemetryAttributesTests.cpp"),
    path.join(suites, "P2193DebugPresentationTests.cpp"),
    path.join(suites, "P2193CraftingDirectoryTests.cpp")
}

local function add_test_target(name)
    target(name)
    add_rules("magicstar.backend_profile")
    set_kind("binary")
    set_default(false)
    set_languages("c++20")
    set_exceptions("cxx")
    add_includedirs(src)
    add_files(path.join(suites, "main.cpp"))
    if is_plat("windows") then
        add_cxflags("/W4", "/utf-8", {tools = {"clang_cl"}})
    end
end

local function add_translation_sources()
    add_files(path.join(src, "MagicStar/Registries/*.cpp"), path.join(src, "MagicStar/Translation/*.cpp"))
end

if is_plat("windows") then
    for _, executable in ipairs({
        {"magicstar_backend_replay", "../tools/backend_replay.cpp"},
        {"magicstar_runtime_data_test", "RuntimeDataTests.cpp"}
    }) do
        target(executable[1])
            set_kind("binary")
            set_default(false)
            set_languages("c++20")
            set_exceptions("cxx")
            add_defines("NOMINMAX")
            add_cxflags("/W4", "/utf-8", {tools = {"clang_cl"}})
            add_includedirs(src)
            add_translation_sources()
            add_files(path.join(suites, executable[2]))
        target_end()
    end

    -- Keep the old inline codecs out of the new executable to avoid ODR violations.
    for _, variant in ipairs({"shared", "reference"}) do
        target("magicstar_bench_" .. variant)
            set_kind("binary")
            set_default(false)
            set_languages("c++20")
            set_exceptions("cxx")
            add_defines("NOMINMAX")
            add_cxflags("/W4", "/utf-8", {tools = {"clang_cl"}})
            add_files(path.join(suites, "../tools/host_lab/measure.cpp"))
            if variant == "shared" then
                add_includedirs(src)
                add_translation_sources()
            else
                add_defines("MAGICSTAR_BENCH_REFERENCE")
                add_includedirs(path.join(suites, "../build/bench-e50b2af/src"))
            end
        target_end()
    end
end

add_test_target("magicstar_tests")
    add_packages("nlohmann_json")
    add_translation_sources()
    add_files(runtime_sources)
    add_files(protocol_sources)
target_end()

add_test_target("magicstar_protocol_tests")
    add_translation_sources()
    add_files(path.join(src, "MagicStar/ProtocolRegistry.cpp"))
    add_files(protocol_sources)
    add_defines("MAGICSTAR_PROTOCOL_TESTS_ONLY")
target_end()

add_test_target("magicstar_runtime_tests")
    add_packages("nlohmann_json")
    add_files(runtime_sources)
    add_defines("MAGICSTAR_RUNTIME_TESTS_ONLY")
target_end()

-- Standalone SDK-free upstream owner contract; no native adapter is linked.
target("magicstar_native_transport_pair_tests")
    set_kind("binary")
    set_default(false)
    set_languages("c++20")
    add_includedirs(src)
    add_files(path.join(suites, "NativeTransportPairTests.cpp"))
    if is_plat("windows") then
        add_cxflags("/W4", "/utf-8", {tools = {"clang_cl"}})
    end
target_end()

-- Offline 2193 ownership fixtures. No original network hooks are linked.
for _, fixture in ipairs({
    {"magicstar_p2193_milestone_tests", "P2193WorldSendBarrierTests.cpp"},
    {"magicstar_p2193_deferred_world_tests", "P2193DeferredWorldBodiesTests.cpp"}
}) do
    target(fixture[1])
        set_kind("binary")
        set_default(false)
        set_languages("c++20")
        set_exceptions("cxx")
        add_includedirs(src)
        add_files(path.join(suites, fixture[2]))
    target_end()
end

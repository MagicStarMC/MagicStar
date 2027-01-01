add_rules("mode.debug", "mode.release", "mode.releasedbg")

set_xmakever("3.0.0")
set_license("MIT")

includes("config/backend-profile.lua")
local backend = magicstar_backend_profile

option("levimc_repo")
    set_default(os.getenv("MAGICSTAR_LEVIMC_REPO") or "https://github.com/LiteLDev/xmake-repo.git")
    set_showmenu(true)
    set_description("Local checkout or URL for the LeviLamina xmake repository")
option_end()

add_repositories("levimc-repo " .. (get_config("levimc_repo") or "https://github.com/LiteLDev/xmake-repo.git"))

option("target_type")
    set_default("server")
    set_showmenu(true)
    set_values("server")
option_end()

option("tests")
    set_default(false)
    set_showmenu(true)
    set_description("Register the SDK-free C++ regression targets")
option_end()

option("p1001_login_canary")
    set_default(false)
    set_showmenu(true)
    set_description("Build the isolated p1001 login canary runtime path")
option_end()

option("mixed_native_lanes")
    set_default(false)
    set_showmenu(true)
    set_description("Develop witnessed RakNet/NetherNet version routes; does not create listeners.")
option_end()

option("managed_raknet_lab")
    set_default("")
    set_showmenu(true)
    set_description("Dual transport: directory with loopback-tested msrak.h and msrak.dll")
option_end()

local lab = get_config("managed_raknet_lab") or ""

option("latest_p1001_login_canary")
    set_default(false)
    set_showmenu(true)
    set_description("Legacy option for build scripts; the pinned 2225 backend always includes legacy adapters")
option_end()

add_requires("levilamina " .. backend.levilamina_version, {configs = {target_type = "server"}})
add_requires("levibuildscript 0.6.1")

if is_plat("windows") then
    set_toolchains("clang-cl")
    set_runtimes("MD")
end

target("MagicStar")
    add_rules("magicstar.backend_profile")
    on_load(function ()
        import("core.project.config")
        if config.get("p1001_login_canary") then
            raise("The p975 login canary requires its original SDK. Current LeviLamina: " .. backend.levilamina_version)
        end
    end)
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {
        modVersion = magicstar_host_version or (lab ~= "" and has_config("mixed_native_lanes") and "1.1.0" or "1.1.0-dev.single"),
        modPlatform = "server"
    })
    add_packages("levilamina")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_headerfiles("src/**.h")
    add_files(
        "src/MagicStar/MagicStar.cpp",
        "src/MagicStar/MemoryOperators.cpp",
        "src/MagicStar/Native/BackendAbiValidator.cpp",
        "src/MagicStar/Native/BdsImageVerifier.cpp",
        "src/MagicStar/Native/BlockRegistryFile.cpp",
        "src/MagicStar/Native/BlockRegistrySnapshot.cpp",
        "src/MagicStar/Native/ConnectionBootstrap.cpp",
        "src/MagicStar/Native/ConnectionClose.cpp",
        "src/MagicStar/Native/HookManager.cpp",
        "src/MagicStar/Native/InitialWorldPublication.cpp",
        "src/MagicStar/Native/ItemRegistryAccess.cpp",
        "src/MagicStar/Native/LegacyTranslation.cpp",
        "src/MagicStar/Native/LoadedBlockAccess.cpp",
        "src/MagicStar/Native/LoginAdmission.cpp",
        "src/MagicStar/Native/NetworkIdentity.cpp",
        "src/MagicStar/Native/P1001PacketEgress.cpp",
        "src/MagicStar/Native/P1001PacketIngress.cpp",
        "src/MagicStar/Native/P975PacketEgress.cpp",
        "src/MagicStar/Native/P975PacketIngress.cpp",
        "src/MagicStar/Native/P944PacketEgress.cpp",
        "src/MagicStar/Native/P944PacketIngress.cpp",
        "src/MagicStar/Native/P2168InventoryPublication.cpp",
        "src/MagicStar/Native/P2168PacketEgress.cpp",
        "src/MagicStar/Native/P2168PacketIngress.cpp",
        "src/MagicStar/Native/P2193PacketEgress.cpp",
        "src/MagicStar/Native/P2193PacketIngress.cpp",
        "src/MagicStar/Native/P2225BlockRegistryValidation.cpp",
        "src/MagicStar/Native/P2225CompatibilityChecks.cpp",
        "src/MagicStar/Native/P2259PacketEgress.cpp",
        "src/MagicStar/PacketAdapters/Preview/PreviewBackendProjection.cpp",
        "src/MagicStar/Native/PacketBroadcast.cpp",
        "src/MagicStar/Native/PacketEgress.cpp",
        "src/MagicStar/Native/PacketIngress.cpp",
        "src/MagicStar/Native/PlayerSession.cpp",
        "src/MagicStar/Native/RecipePublication.cpp",
        "src/MagicStar/ProtocolRegistry.cpp"
    )
    add_includedirs("src")
    -- The isolated release target reuses the existing native login and transport owners.
    -- The root project remains the 26.60 reference build for regression comparisons.
    if magicstar_host_version then
        add_defines("MAGICSTAR_SHARED_WORLD=1")
        add_files("src/MagicStar/Native/SharedWorld.cpp", "src/MagicStar/Native/SharedWorldIngress.cpp",
                  "src/MagicStar/Native/SharedWorldEgress.cpp",
                  "src/MagicStar/Translation/*.cpp", "src/MagicStar/Registries/*.cpp")
    end
    if lab ~= "" then
        add_includedirs(lab)
        add_files("tools/managed_raknet/native/ManagedRakPeer.cpp")
        add_files("src/MagicStar/Native/P2259OffhandSwap.cpp")
        add_defines("MAGICSTAR_MANAGED_RAKNET_LAB=1", "MAGICSTAR_LOOPBACK_ICE")
    end
    add_defines("LL_PLAT_S", "NOMINMAX", "UNICODE", "MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD=1")
    if has_config("mixed_native_lanes") then
        add_defines("MAGICSTAR_MIXED_NATIVE_LANES=1")
    end

    if is_plat("windows") then
        add_shflags("/PDBALTPATH:MagicStar.pdb", {force = true})
        set_exceptions("none")
        add_cxflags(
            "/EHa",
            "/utf-8",
            "/W4",
            "/w44265",
            "/w44289",
            "/w44296",
            "/w45263",
            "/w44738",
            "/EHs",
            "-Wno-microsoft-cast",
            "-Wno-invalid-offsetof",
            "-Wno-c++2b-extensions",
            "-Wno-microsoft-include",
            "-Wno-overloaded-virtual",
            "-Wno-ignored-qualifiers",
            "-Wno-missing-field-initializers",
            "-Wno-pragma-system-header-outside-header",
            {tools = {"clang_cl"}}
        )
    end

if has_config("tests") then
    includes("tests/cpp-targets.lua")
end

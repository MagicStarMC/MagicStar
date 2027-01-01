-- Included from a target-specific build directory by tools/build_backend.py.
set_xmakever("3.0.0")
set_license("MIT")
add_rules("mode.debug", "mode.release")

option("levimc_repo")
    set_default(os.getenv("MAGICSTAR_LEVIMC_REPO") or "https://github.com/LiteLDev/xmake-repo.git")
    set_showmenu(true)
option_end()
option("managed_raknet_lab")
    set_default("")
    set_showmenu(true)
    set_description("Directory with the tested msrak.h and msrak.dll pair")
option_end()
add_repositories("levimc-repo " .. (get_config("levimc_repo") or "https://github.com/LiteLDev/xmake-repo.git"))
add_requires("levilamina " .. magicstar_host_loader, {configs = {target_type = "server"}})
add_requires(magicstar_host_loader == "1.4.4" and "levibuildscript 0.4.1" or "levibuildscript 0.6.1")
set_toolchains("clang-cl")
set_runtimes("MD")

target("MagicStar")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {modVersion = magicstar_host_version, modPlatform = "server"})
    add_packages("levilamina")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_includedirs(path.join(os.projectdir(), "generated"), "../../src")
    if magicstar_managed_nethernet then
        if magicstar_host_loader == "1.4.4" or magicstar_host_loader == "1.9.9" or magicstar_host_loader == "26.10.14" then
            add_defines("MAGICSTAR_LEGACY_NETHER_ID")
        elseif magicstar_host_loader ~= "26.20.7" then
            raise("Unsupported managed NetherNet loader: " .. magicstar_host_loader)
        end
        add_defines("MAGICSTAR_MANAGED_NETHERNET", "MAGICSTAR_EXTERNAL_NETHERNET")
        add_files("NetherNet.cpp")
    end
    if magicstar_host_loader == "26.32.0" or magicstar_host_loader == "26.40.6" or magicstar_host_loader == "26.51.9" then
        add_defines("MAGICSTAR_LEGACY_DISCOVERY")
        add_files("Discovery.cpp")
        local transport = get_config("managed_raknet_lab") or ""
        if transport ~= "" then
            add_includedirs(transport)
            add_files("../../tools/managed_raknet/native/ManagedRakPeer.cpp")
            add_defines("MAGICSTAR_MANAGED_RAKNET_LAB=1")
            if magicstar_host_loader == "26.51.9" then
                add_defines("MAGICSTAR_LOOPBACK_ICE")
            end
        end
    end
    if magicstar_host_loader == "1.4.4" then
        add_defines("MAGICSTAR_HOST_819")
    else
        add_files("Login.cpp")
    end
    add_files("Host.cpp", "../../src/MagicStar/Translation/*.cpp", "../../src/MagicStar/Registries/*.cpp",
              "../../src/MagicStar/MemoryOperators.cpp",
              "../../src/MagicStar/Native/BackendAbiValidator.cpp",
              "../../src/MagicStar/Native/BdsImageVerifier.cpp")
    add_defines("LL_PLAT_S", "NOMINMAX", "UNICODE")
    add_shflags("/PDBALTPATH:MagicStar.pdb", {force = true})
    set_exceptions("none")
    add_cxflags("/EHa", "/utf-8", "/W4", "/EHs", "-Wno-microsoft-cast",
        "-Wno-microsoft-include", "-Wno-invalid-offsetof", "-Wno-c++2b-extensions",
        "-Wno-overloaded-virtual", "-Wno-ignored-qualifiers", "-Wno-missing-field-initializers",
        "-Wno-pragma-system-header-outside-header", {tools = {"clang_cl"}})
target_end()

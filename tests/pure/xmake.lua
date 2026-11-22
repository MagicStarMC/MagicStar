set_xmakever("3.0.0")
add_rules("mode.debug", "mode.release")
if is_plat("windows") then
    set_toolchains("clang-cl")
    set_runtimes("MD")
end

includes("../../config/backend-profile.lua")
includes("../cpp-targets.lua")

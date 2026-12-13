-- The build and the candidate preflight share the image identity in backend-image.json.
local profile = {
    game_version = "1.26.51",
    levilamina_version = "26.51.9",
    bds_package_version = "1.26.51",
    runtime_data_version = "26.51.1-server.12"
}

magicstar_backend_profile = profile
local repository = path.directory(os.scriptdir())
local modules = path.join(repository, "..", "..", "tools", "xmake")

rule("magicstar.backend_profile")
    on_load(function ()
        import("backend_profile", {rootdir = modules})
        backend_profile.verify(repository, profile)
    end)
rule_end()

task("sync-backend-profile")
    on_run(function ()
        import("backend_profile", {rootdir = modules})
        backend_profile.sync(repository, profile)
    end)
    set_menu({
        usage = "xmake sync-backend-profile",
        description = "Synchronize the C++ backend constants and Windows server installer pins."
    })
task_end()

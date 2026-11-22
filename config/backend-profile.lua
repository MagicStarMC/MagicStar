local profile = {
    protocol = 2225,
    game_version = "1.26.60",
    bds_image_version = "1.26.60.6",
    bds_image_sha256 = "D7B26D6C5E8F3E910F66E8CBF7E1DFDE06E570032349BF7ABDD070DEB6E9D884",
    levilamina_version = "26.60.6",
    bds_package_version = "1.26.60",
    runtime_data_version = "26.60.6-server.13"
}

magicstar_backend_profile = profile
local repository = path.directory(os.scriptdir())
local modules = path.join(repository, "tools", "xmake")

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

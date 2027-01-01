local version = "1.0.2-beta.1"
set_version(version)
add_rules("mode.debug", "mode.release")
set_runtimes("MD")
local side = path.filename(os.projectdir())
local sdk = os.getenv("FPP_LOCAL_SDK")
if sdk then
    includes(path.join(sdk, "linkrule.lua"))
    includes(path.join(sdk, "modpacker.lua"))
else
    add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")
    add_requires("levilamina 26.60.14", {configs = {target_type = side}})
    add_requires("levibuildscript 0.6.1")
end

target("fABsPhysicsPro")
    local prefix = sdk and "" or "@levibuildscript/"
    add_rules(prefix .. "linkrule")
    add_rules(prefix .. "modpacker", {modName = "fABsPhysicsPro", modVersion = version, modPlatform = side})
    if sdk then
        includes(path.join(sdk, side .. ".lua"))
    else
        add_packages("levilamina")
    end
    if is_plat("windows") then
        add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1")
        set_exceptions("none") -- To avoid conflicts with /EHa.
        add_cxflags( "/EHa", "/utf-8", "/W4", "/w44265", "/w44289", "/w44296", "/w45263", "/w44738", "/w45204")
        add_cxflags(
            "/EHs",
            "-Wno-microsoft-cast",
            "-Wno-invalid-offsetof",
            "-Wno-c++2b-extensions",
            "-Wno-microsoft-include",
            "-Wno-overloaded-virtual",
            "-Wno-ignored-qualifiers",
            "-Wno-missing-field-initializers",
            "-Wno-potentially-evaluated-expression",
            "-Wno-pragma-system-header-outside-header",
            {tools = {"clang_cl"}}
        )
        set_toolchains("clang-cl")
        -- Keep the PDB, but store only its name in the DLL.
        add_shflags("/PDBALTPATH:fABsPhysicsPro.pdb", {force = true})
    end

    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_files("src/*.cpp")
    add_includedirs("include", "src")
    if side == "client" then
        add_files("src/client/*.cpp")
    end

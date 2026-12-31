-- StarUI Injector SF
set_xmakever("3.0.0")

set_project("StarUIInjectorSF")
set_version("0.24.0")
set_license("GPL-3.0")

set_arch("x64")
set_languages("c++23")
set_warnings("allextra")
set_encodings("utf-8")

add_rules("mode.debug", "mode.releasedbg")
set_defaultmode("releasedbg")  -- optimized, with a .pdb for crash loggers such as Trainwreck

-- CommonLibSF (OSF's fork) is expected next to this project, in ../commonlibsf, see README: "Build".
includes("../commonlibsf")

-- zlib, to unpack and repack StarUI's movies (src/SwfPatch.cpp) and read IconSortingTags' fonts (src/IstIcons.cpp).
add_requires("zlib")

target("StarUIInjectorSF", function()
    add_rules("commonlibsf.plugin", {
        name = "StarUIInjectorSF",
        author = "drvictorvs",
        description = "Rule-based icons for StarUI Inventory, HUD activation prompts and the favorites menu"
    })

    add_packages("zlib")
    -- The color picker reads the keyboard (GetAsyncKeyState) and the window in front.
    add_syslinks("user32")
    add_files("src/**.cpp")
    add_headerfiles("src/**.h")
    add_includedirs("src")
    set_pcxxheader("src/PCH.h")
    -- Record only the PDB's file name in the DLL, not the build machine's path.
    add_ldflags("/PDBALTPATH:%_PDB%", { force = true })

    add_installfiles("dist/Data/SFSE/Plugins/StarUIInjectorSF.ini", { prefixdir = "SFSE/Plugins" })
    add_installfiles("dist/Data/SFSE/Plugins/StarUIInjector/*.ini", { prefixdir = "SFSE/Plugins/StarUIInjector" })
    add_installfiles("dist/Data/SFSE/Plugins/OSF/Settings/schemas/staruiinjector-sf.json", { prefixdir = "SFSE/Plugins/OSF/Settings/schemas" })
    add_installfiles("dist/Data/Interface/StarUIInjector/*.swf", { prefixdir = "Interface/StarUIInjector" })

    add_installfiles("dist/Data/Interface/StarUIInjector/HUD/*.swf", { prefixdir = "Interface/StarUIInjector/HUD" })

    -- After each build, copy the plugin next to its INI in dist/, so dist/Data is the complete mod.
    after_build(function(target)
        local dir = path.join(os.projectdir(), "dist", "Data", "SFSE", "Plugins")
        os.mkdir(dir)
        os.cp(target:targetfile(), dir)
        local pdb = target:symbolfile()
        if pdb and os.isfile(pdb) then
            os.cp(pdb, dir)
        end
        cprint("${dim}copied %s to %s", path.filename(target:targetfile()), path.relative(dir, os.projectdir()))
    end)
end)

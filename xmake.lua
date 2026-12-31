-- source paths in the dll (log and error messages) start at this folder, not at the drive
add_cxflags("/d1trimfile:" .. os.projectdir() .. "\\", { tools = "cl", force = true })

-- include subprojects
includes("lib/commonlibsse-ng")

-- set project constants
set_project("CrimsonBooks")
set_version("1.3.0")
set_license("GPL-3.0")
set_languages("c++23")
set_warnings("allextra")

-- add common rules
add_rules("mode.debug", "mode.releasedbg")

add_requires("nlohmann_json")
add_requires("microsoft-detours")

-- define targets
target("CrimsonBooks")
    set_version("1.3.0")
    add_rules("commonlibsse-ng.plugin", {
        name = "CrimsonBooks",
        author = "W1ter",
        description = "Books and notes are taken out and read in your hands, the world keeps going"
    })

    add_packages("nlohmann_json", "microsoft-detours")

    add_files("src/**.cpp")
    add_headerfiles("src/**.h")
    add_includedirs("src")
    set_pcxxheader("src/pch.h")
    add_syslinks("gdi32")  -- SystemFont.cpp

    -- third party: SKSE Menu Framework API (header only)
    add_headerfiles("lib/SKSEMenuFramework/*.h")
    add_includedirs("lib/SKSEMenuFramework")

    -- third party: SmoothCam modder API (header only, from SmoothCam's author)
    add_headerfiles("lib/SmoothCamAPI/*.h")
    add_includedirs("lib/SmoothCamAPI")

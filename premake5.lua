workspace "CleanChromeKeepSpec"
    configurations { "Release", "Debug" }
    architecture "x86"
    location "build"

project "CleanChromeKeepSpec"
    kind "SharedLib"
    language "C++"
    cppdialect "C++20"
    targetname "CleanChromeKeepSpec"
    targetextension ".asi"
    targetdir "bin/%{cfg.buildcfg}"
    objdir "build/obj/%{cfg.buildcfg}"
    characterset "MBCS"
    staticruntime "On"

    files {
        "src/**.h",
        "src/**.hpp",
        "src/**.cpp"
    }

    includedirs {
        "src",
        "$(PLUGIN_SDK_DIR)/shared",
        "$(PLUGIN_SDK_DIR)/shared/game",
        "$(PLUGIN_SDK_DIR)/plugin_sa",
        "$(PLUGIN_SDK_DIR)/plugin_sa/game_sa",
        "$(PLUGIN_SDK_DIR)/plugin_sa/game_sa/rw"
    }

    libdirs {
        "$(PLUGIN_SDK_DIR)/output/lib",
        "$(PLUGIN_SDK_DIR)/build/plugin_sa/Release",
        "$(PLUGIN_SDK_DIR)/build/plugin_sa/Debug"
    }

    defines {
        "_CRT_SECURE_NO_WARNINGS",
        "_CRT_NON_CONFORMING_SWPRINTFS",
        "GTASA",
        "PLUGIN_SGV_10US",
        "RW"
    }

    filter "configurations:Debug"
        defines { "DEBUG" }
        symbols "On"
        links { "plugin_d" }

    filter "configurations:Release"
        defines { "NDEBUG" }
        optimize "Speed"
        flags { "LinkTimeOptimization" }
        links { "plugin" }

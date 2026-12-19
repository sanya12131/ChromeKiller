workspace "ChromeKillerFix"
    configurations { "Release", "Debug" }
    architecture "x86"
    location "build"

project "ChromeKillerFix"
    kind "SharedLib"
    language "C++"
    cppdialect "C++20"
    targetname "ChromeKillerFix"
    targetextension ".asi"
    targetdir "%{wks.location}/../bin/%{cfg.buildcfg}"
    objdir "%{wks.location}/obj/%{cfg.buildcfg}"
    characterset "MBCS"
    staticruntime "On"

    files {
        "*.h",
        "*.hpp",
        "*.cpp",
        "src/**.h",
        "src/**.hpp",
        "src/**.cpp"
    }

    defines {
        "_CRT_SECURE_NO_WARNINGS",
        "WIN32_LEAN_AND_MEAN"
    }

    filter "configurations:Debug"
        defines { "DEBUG" }
        symbols "On"

    filter "configurations:Release"
        defines { "NDEBUG" }
        optimize "Speed"
        linktimeoptimization "On"

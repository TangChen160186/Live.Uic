-- Live.UI - Premake 5 build script
--
-- 目标平台：Windows + MSVC (x64)。
-- 生成 VS 2026 解决方案：
--     premake5 vs2026
-- 然后构建：
--     msbuild build\LiveUI.slnx /p:Configuration=Debug /p:Platform=x64
-- 或者直接运行仓库根目录的 build.bat。

workspace "LiveUI"
    architecture "x64"
    system "windows"
    toolset "v145"
    configurations { "Debug", "Release" }
    location "build"
    startproject "liveui_tests"

    filter "configurations:Debug"
        defines { "LUI_DEBUG" }
        symbols "On"
        runtime "Debug"
    filter "configurations:Release"
        defines { "NDEBUG" }
        optimize "Speed"
        runtime "Release"
    filter {}

project "liveui"
    kind "StaticLib"
    language "C"
    cdialect "C11"
    location "build"
    targetdir "build/bin/%{cfg.buildcfg}"
    objdir "build/obj/%{cfg.buildcfg}/%{prj.name}"

    files {
        "include/lui/**.h",
        "src/**.c",
    }
    includedirs { "include" }

    warnings "Extra"
    buildoptions { "/utf-8" }

project "liveui_tests"
    kind "ConsoleApp"
    language "C"
    cdialect "C11"
    location "build"
    targetdir "build/bin/%{cfg.buildcfg}"
    objdir "build/obj/%{cfg.buildcfg}/%{prj.name}"

    files {
        "tests/**.c",
        "tests/**.h",
    }
    includedirs { "include" }
    links { "liveui" }

    warnings "Extra"
    buildoptions { "/utf-8" }

project "null_backend"
    kind "ConsoleApp"
    language "C"
    cdialect "C11"
    location "build"
    targetdir "build/bin/%{cfg.buildcfg}"
    objdir "build/obj/%{cfg.buildcfg}/%{prj.name}"

    files {
        "examples/null_backend/**.c",
        "examples/null_backend/**.h",
    }
    includedirs { "include" }
    links { "liveui" }

    warnings "Extra"
    buildoptions { "/utf-8" }

-- Win32 + WGL 的 OpenGL 示例。只用系统自带的 opengl32/gdi32/user32，
-- 不引入 GLFW/SDL 等第三方依赖。示例源码不属于 liveui 静态库。
project "gl_example"
    kind "ConsoleApp"
    language "C"
    cdialect "C11"
    location "build"
    targetdir "build/bin/%{cfg.buildcfg}"
    objdir "build/obj/%{cfg.buildcfg}/%{prj.name}"

    files {
        "examples/gl_win32/**.c",
        "examples/gl_win32/**.h",
    }
    includedirs { "include" }
    links { "liveui", "opengl32", "gdi32", "user32" }

    warnings "Extra"
    buildoptions { "/utf-8" }

cmake_minimum_required(VERSION 3.25)
project(AemeathPet LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# 统一输出目录，方便直接打包。
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_library(aemeath_build_flags INTERFACE)
target_compile_features(aemeath_build_flags INTERFACE cxx_std_20)

if(MSVC)
    # 源码全部是 UTF-8（含中文注释与字面量）；/utf-8 让 cl 按 UTF-8 读源文件，
    # 否则在 cp936 系统上会报 C4819 / C3872。
    target_compile_options(aemeath_build_flags INTERFACE
        /utf-8
        /permissive-
        /W4
        /wd4127
        $<$<CONFIG:Release>:/O2>
    )
    target_compile_definitions(aemeath_build_flags INTERFACE
        UNICODE _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
endif()

# ---------------------------------------------------------------------------
# 平台无关核心
# ---------------------------------------------------------------------------
add_library(AemeathPet.Core STATIC
    src/AemeathPet.Core/src/Pet/PetBehaviorStateMachine.cpp
    src/AemeathPet.Core/src/Pet/AnimationPlayer.cpp
    src/AemeathPet.Core/src/Pet/PetDirector.cpp
    src/AemeathPet.Core/src/Pet/ActionCatalog.cpp
    src/AemeathPet.Core/src/Pet/ActionStateMachine.cpp
    src/AemeathPet.Core/src/Pet/MovementAndWander.cpp
    src/AemeathPet.Core/src/Physics/PhysicsWorld.cpp
    src/AemeathPet.Core/src/Game/LahaiTetris.cpp
    src/AemeathPet.Core/src/Chat/RuleReply.cpp
    src/AemeathPet.Core/src/Chat/MemoryStore.cpp
    src/AemeathPet.Core/src/Chat/ToolProtocol.cpp
    src/AemeathPet.Core/src/Logging/Logger.cpp
    src/AemeathPet.Core/src/Platform/UserPaths.cpp
)
target_include_directories(AemeathPet.Core PUBLIC src/AemeathPet.Core/include)
target_link_libraries(AemeathPet.Core PUBLIC aemeath_build_flags)

# ---------------------------------------------------------------------------
# 服务接口（纯虚，无实现依赖）
# ---------------------------------------------------------------------------
add_library(AemeathPet.Services INTERFACE)
target_include_directories(AemeathPet.Services INTERFACE src/AemeathPet.Services/include)
target_link_libraries(AemeathPet.Services INTERFACE AemeathPet.Core aemeath_build_flags)

# ---------------------------------------------------------------------------
# 基础设施：HTTP、JSON、设置、聊天、论坛、宠物资源
# ---------------------------------------------------------------------------
add_library(AemeathPet.Infrastructure STATIC
    src/AemeathPet.Infrastructure/src/Json.cpp
    src/AemeathPet.Infrastructure/src/Config/JsonSettingsStore.cpp
    src/AemeathPet.Infrastructure/src/Http/WinHttpClient.cpp
    src/AemeathPet.Infrastructure/src/Http/MockHttpClient.cpp
    src/AemeathPet.Infrastructure/src/Chat/OpenAICompatibleChatService.cpp
    src/AemeathPet.Infrastructure/src/Chat/StreamingChatSession.cpp
    src/AemeathPet.Infrastructure/src/Chat/ChatProviderRegistry.cpp
    src/AemeathPet.Infrastructure/src/Chat/WelfareLane.cpp
    src/AemeathPet.Infrastructure/src/Forum/ForumApiClient.cpp
    src/AemeathPet.Infrastructure/src/Pet/PetAssetLoader.cpp
    src/AemeathPet.Infrastructure/src/Media/NullMediaServices.cpp
    src/AemeathPet.Infrastructure/src/Media/MusicService.cpp
    src/AemeathPet.Infrastructure/src/Media/SpeechAndSound.cpp
)
target_include_directories(AemeathPet.Infrastructure PUBLIC src/AemeathPet.Infrastructure/include)
target_link_libraries(AemeathPet.Infrastructure
    PUBLIC AemeathPet.Core AemeathPet.Services aemeath_build_flags
)
if(WIN32)
    target_link_libraries(AemeathPet.Infrastructure PRIVATE
        winhttp winmm ole32 oleaut32 uuid shlwapi version sapi
    )
endif()


# ---------------------------------------------------------------------------
# DirectX 11 / Direct2D 原生后端（移植自原版 native/dx_backend，ABI v10 多窗口扩展）
# ---------------------------------------------------------------------------
add_library(flying_snow_dx SHARED
    native/dx_backend/src/flying_snow_dx.cpp
)
target_include_directories(flying_snow_dx PUBLIC native/dx_backend/include)
target_compile_definitions(flying_snow_dx PRIVATE FSDX_BUILD_DLL WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(flying_snow_dx PRIVATE /utf-8 /permissive- /W3 /wd4244 /wd4267 /wd4458)
target_link_libraries(flying_snow_dx PRIVATE d3d11 d2d1 dwrite dxgi dcomp imm32 shell32)

add_library(AemeathPet.Dx STATIC
    src/AemeathPet.Dx/src/DrawCanvas.cpp
    src/AemeathPet.Dx/src/ImageCodec.cpp
    src/AemeathPet.Dx/src/DxEngine.cpp
    src/AemeathPet.Dx/src/ScreenCapture.cpp
)
target_include_directories(AemeathPet.Dx PUBLIC src/AemeathPet.Dx/include native/dx_backend/include)
target_link_libraries(AemeathPet.Dx PUBLIC AemeathPet.Core AemeathPet.Infrastructure aemeath_build_flags
    PRIVATE flying_snow_dx d3d11 d2d1 dwrite dxgi dcomp windowscodecs ole32)

# ---------------------------------------------------------------------------
# 应用编排层
# ---------------------------------------------------------------------------
add_library(AemeathPet.Application STATIC
    src/AemeathPet.Application/src/AppController.cpp
    src/AemeathPet.Application/src/PetChatAgent.cpp
    src/AemeathPet.Application/src/DesktopApp.cpp
    src/AemeathPet.Application/src/SystemIntegration.cpp
    src/AemeathPet.Application/src/ParticleSystem.cpp
    src/AemeathPet.Application/src/WorldObjectManager.cpp
    src/AemeathPet.Application/src/DxUi.cpp
    src/AemeathPet.Application/src/TetrisWindow.cpp
    src/AemeathPet.Application/src/BubbleWindow.cpp
    src/AemeathPet.Application/src/ControlPanelWindow.cpp
    src/AemeathPet.Application/src/PetStage.cpp
    src/AemeathPet.Application/src/NativeTray.cpp
)
target_include_directories(AemeathPet.Application PUBLIC src/AemeathPet.Application/include)
target_link_libraries(AemeathPet.Application
    PUBLIC AemeathPet.Core AemeathPet.Services AemeathPet.Infrastructure AemeathPet.Dx flying_snow_dx aemeath_build_flags
    PRIVATE dbghelp bcrypt advapi32 shell32
)

# ---------------------------------------------------------------------------
# 可运行的 Win32 桌宠宿主（Direct2D 自绘，无 WindowsAppSDK 依赖）
# ---------------------------------------------------------------------------
if(WIN32)
    add_executable(AemeathPet.Host WIN32
        src/AemeathPet.Host/main.cpp
        src/AemeathPet.Host/HostResources.rc
    )
    target_include_directories(AemeathPet.Host PRIVATE src/AemeathPet.Host)
    target_link_libraries(AemeathPet.Host PRIVATE
        AemeathPet.Core AemeathPet.Services AemeathPet.Infrastructure AemeathPet.Application
        AemeathPet.Dx flying_snow_dx
        aemeath_build_flags
        d2d1 d3d11 dwrite dxgi dcomp windowscodecs comctl32 shell32 user32 gdi32 ole32 uuid shlwapi winmm
    )
    set_target_properties(AemeathPet.Host PROPERTIES OUTPUT_NAME "AemeathPet")
    # Ensure flying_snow_dx.dll sits beside AemeathPet.exe
    add_custom_command(TARGET AemeathPet.Host POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:flying_snow_dx> $<TARGET_FILE_DIR:AemeathPet.Host>
    )
endif()

# ---------------------------------------------------------------------------
# 测试
# ---------------------------------------------------------------------------
add_executable(AemeathPet.Tests
    src/AemeathPet.Tests/TestMain.cpp
    src/AemeathPet.Tests/EventBusTests.cpp
    src/AemeathPet.Tests/JsonTests.cpp
    src/AemeathPet.Tests/SettingsTests.cpp
    src/AemeathPet.Tests/HttpTests.cpp
    src/AemeathPet.Tests/AnimationTests.cpp
    src/AemeathPet.Tests/ChatTests.cpp
    src/AemeathPet.Tests/ForumTests.cpp
    src/AemeathPet.Tests/DxSmokeTests.cpp
    src/AemeathPet.Tests/PetActionPhysicsTests.cpp
    src/AemeathPet.Tests/ExtendedModuleTests.cpp
)

target_link_libraries(AemeathPet.Tests PRIVATE
    AemeathPet.Core AemeathPet.Services AemeathPet.Infrastructure AemeathPet.Application
    AemeathPet.Dx flying_snow_dx
    aemeath_build_flags windowscodecs ole32
)
target_compile_definitions(AemeathPet.Tests PRIVATE
    AEM_TEST_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
)

if(WIN32)
    add_custom_command(TARGET AemeathPet.Host POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:AemeathPet.Host>/assets"
    )
endif()

enable_testing()
add_test(NAME AemeathPet.Tests COMMAND AemeathPet.Tests)



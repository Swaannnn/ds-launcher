cmake_minimum_required(VERSION 3.25)
project(ds-launcher LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(RmlUi CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
# Phase 7 (overlay de debug) : décommenter
# find_package(imgui CONFIG REQUIRED)

add_executable(ds-launcher
    src/main.cpp
    src/app/App.cpp
    src/app/Autostart.cpp
    src/app/Config.cpp
    src/app/DiscordPresence.cpp
    src/core/LibretroCore.cpp
    src/core/SaveManager.cpp
    src/library/NdsRom.cpp
    src/library/Library.cpp
    src/net/NetSession.cpp
    src/net/PublicAddress.cpp
    src/ui/GameScene.cpp
    src/ui/LibraryScene.cpp
    src/ui/NetplayPanel.cpp
    src/ui/SettingsPanel.cpp
    # Backends SDL officiels de RmlUi (copiés depuis le dépôt RmlUi 6.3)
    third_party/rmlui_backends/RmlUi_Platform_SDL.cpp
    third_party/rmlui_backends/RmlUi_Renderer_SDL.cpp
)

if(WIN32)
    # Icône de l'exe et de la fenêtre (res/ds-launcher.ico, fabriquée par tools/make-icon.ps1)
    target_sources(ds-launcher PRIVATE res/ds-launcher.rc)
    # Release : application Windows sans console (les messages vont dans logs/ds-launcher.log).
    # Debug : on garde la console pour suivre les messages en direct.
    set_target_properties(ds-launcher PROPERTIES WIN32_EXECUTABLE $<CONFIG:Release>)
    # Réseau Windows (Winsock) : parties à deux (src/net/NetSession.cpp)
    target_link_libraries(ds-launcher PRIVATE ws2_32 iphlpapi winhttp)
endif()

target_include_directories(ds-launcher PRIVATE src third_party/libretro third_party/rmlui_backends)
target_compile_definitions(ds-launcher PRIVATE RMLUI_SDL_VERSION_MAJOR=3)
target_link_libraries(ds-launcher PRIVATE
    SDL3::SDL3
    SDL3_image::SDL3_image
    RmlUi::RmlUi
    nlohmann_json::nlohmann_json
    # imgui::imgui
)

if(MSVC)
    # /utf-8 : indispensable pour les accents dans le code source
    target_compile_options(ds-launcher PRIVATE /utf-8 /W4 /permissive-)
else()
    target_compile_options(ds-launcher PRIVATE -Wall -Wextra)
endif()

# Copie cores/ (DLL du cœur) et assets/ (interface) à côté de l'exécutable
add_custom_command(TARGET ds-launcher POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/cores  $<TARGET_FILE_DIR:ds-launcher>/cores
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:ds-launcher>/assets)

cmake_minimum_required(VERSION 3.25)

# Версия сборки — из ближайшего тега: на самом теге `v0.5.2`, после коммитов
# `v0.5.2-3-gabc123`, с правками в рабочей копии `...-dirty`. Без git, вне
# репозитория или без тегов — `0.0.0-dirty`: такая сборка считается
# developer build, и автообновление ей выключается.
find_program(DND_GIT_EXECUTABLE NAMES git)
set(DND_VERSION "0.0.0-dirty")
set(DND_VERSION_NUMERIC "0.0.0")
if(DND_GIT_EXECUTABLE)
  execute_process(
    COMMAND ${DND_GIT_EXECUTABLE} describe --tags --always --dirty
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE DND_GIT_DESCRIBE
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE DND_GIT_RESULT
  )
  if(DND_GIT_RESULT EQUAL 0 AND
     DND_GIT_DESCRIBE MATCHES
     "^[vV]?([0-9]+)\\.([0-9]+)\\.([0-9]+)(-.*)?$")
    set(DND_VERSION "${DND_GIT_DESCRIBE}")
    set(DND_VERSION_NUMERIC
      "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")
  endif()
endif()

project(virtual_dnd_tabletop VERSION ${DND_VERSION_NUMERIC} LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Предупреждения только для собственного кода: зависимости собираются со
# своими настройками и шумят. Недостающие поля в агрегатной инициализации —
# осознанный стиль: у структур есть значения по умолчанию, и перечисляются
# только значимые поля.
set(DND_WARNINGS -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)

include(FetchContent)

# std::thread в фоновой записи кампании: на MinGW нужен winpthreads.
find_package(Threads REQUIRED)

# Собираем все зависимости статически, чтобы исполняемый файл был автономным.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

set(SDL3_VERSION       release-3.4.20)
set(SDL3_TTF_VERSION   release-3.2.2)
set(SDL3_IMAGE_VERSION release-3.4.8)

# Ядро SDL3: только статически, без тестов, примеров и установки
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)

# SDL3_ttf: встроенные FreeType/HarfBuzz/plutosvg, без примеров
set(SDLTTF_VENDORED ON CACHE BOOL "" FORCE)
set(SDLTTF_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDLTTF_INSTALL OFF CACHE BOOL "" FORCE)
set(SDLTTF_INSTALL_CPACK OFF CACHE BOOL "" FORCE)

# SDL3_image: встроенные декодеры, только часто нужные форматы
set(SDLIMAGE_VENDORED ON CACHE BOOL "" FORCE)
set(SDLIMAGE_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_TESTS OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_INSTALL OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_INSTALL_CPACK OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_AVIF OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_JXL OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_TIF OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_WEBP OFF CACHE BOOL "" FORCE)

# Дочерние библиотеки хранят встроенные декодеры (FreeType, HarfBuzz,
# libpng, ...) в git-подмодулях, поэтому они скачиваются git-клонами.
# Обычный архив исходников был бы без каталогов external/.
FetchContent_Declare(
  SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG ${SDL3_VERSION}
  GIT_SHALLOW TRUE
  GIT_PROGRESS TRUE
  SYSTEM
)
FetchContent_Declare(
  SDL3_ttf
  GIT_REPOSITORY https://github.com/libsdl-org/SDL_ttf.git
  GIT_TAG ${SDL3_TTF_VERSION}
  GIT_SHALLOW TRUE
  GIT_SUBMODULES_RECURSE TRUE
  GIT_PROGRESS TRUE
  SYSTEM
)
FetchContent_Declare(
  SDL3_image
  GIT_REPOSITORY https://github.com/libsdl-org/SDL_image.git
  GIT_TAG ${SDL3_IMAGE_VERSION}
  GIT_SHALLOW TRUE
  GIT_SUBMODULES_RECURSE TRUE
  GIT_PROGRESS TRUE
  SYSTEM
)

# SDL3 должен быть доступен первым: дочерние библиотеки переиспользуют
# SDL3::Headers и SDL3::SDL3, если эти цели уже определены, вместо поиска
# установленного пакета SDL3.
FetchContent_MakeAvailable(SDL3 SDL3_image SDL3_ttf)

add_library(dnd_core STATIC
  src/core/aoe.cpp
  src/core/abilities.cpp
  src/core/attack.cpp
  src/core/autosave.cpp
  src/core/bestiary.cpp
  src/core/button.cpp
  src/core/byte_io.cpp
  src/core/camera.cpp
  src/core/campaign.cpp
  src/core/campaign_io.cpp
  src/core/campaign_save.cpp
  src/core/chacha20.cpp
  src/core/chat_command.cpp
  src/core/chat_history.cpp
  src/core/chat_input.cpp
  src/core/chat_route.cpp
src/core/chat_suggest.cpp
  src/core/client_view.cpp
  src/core/conditions.cpp
  src/core/conditions_draft.cpp
  src/core/content_library.cpp
  src/core/content_parser.cpp
  src/core/spell_catalog.cpp
  src/core/damage.cpp
  src/core/delete_confirm.cpp
  src/core/dice.cpp
  src/core/editor_inspector.cpp
  src/core/editor_paint.cpp
  src/core/editor_token.cpp
  src/core/equipment.cpp
  src/core/class_catalog.cpp
  src/core/class_rules.cpp
  src/core/equipment_catalog.cpp
  src/core/exit_dialog.cpp
  src/core/party_dialog.cpp
  src/core/focus_order.cpp
  src/core/game_server_chat.cpp
  src/core/game_server_combat.cpp
  src/core/game_server_core.cpp
  src/core/game_server_encounter.cpp
  src/core/game_server_movement.cpp
  src/core/game_server_rest_time.cpp
  src/core/game_server_spell.cpp
  src/core/game_server_tokens.cpp
  src/core/game_server_vision.cpp
  src/core/state_lifecycle.cpp
  src/core/state_fields.cpp
  src/core/state_economy.cpp
  src/core/state_turn_time.cpp
  src/core/grid_map.cpp
  src/core/hit_points.cpp
  src/core/image_name.cpp
  src/core/levels.cpp
  src/core/light.cpp
  src/core/local_transport.cpp
  src/core/log_history.cpp
  src/core/log_scroll.cpp
  src/core/map_background.cpp
  src/core/marquee.cpp
  src/core/menu_model.cpp
  src/core/monster_catalog.cpp
  src/core/movement.cpp
  src/core/navigation.cpp
  src/core/number_input.cpp
  src/core/overlay.cpp
  src/core/overlay_io.cpp
  src/core/overlay_save.cpp
  src/core/ownership.cpp
  src/core/password.cpp
  src/core/player_name.cpp
  src/core/random.cpp
  src/core/scene_io.cpp
  src/core/scrollbar.cpp
  src/core/serialization_command.cpp
  src/core/serialization_event.cpp
  src/core/serialization_snapshot.cpp
  src/core/serialization_token.cpp
  src/core/session_crypto.cpp
  src/core/session_log.cpp
  src/core/sha256.cpp
  src/core/sheet.cpp
  src/core/sheet_layout.cpp
  src/core/sheet_update.cpp
  src/core/skills.cpp
  src/core/status_message.cpp
  src/core/text_edit.cpp
  src/core/text_field.cpp
  src/core/token_bar.cpp
  src/core/ui_hint.cpp
  src/core/ui_scale.cpp
  src/core/update.cpp
  src/core/utf8.cpp
  src/core/version.cpp
  src/core/visibility.cpp
  src/core/x25519.cpp
  src/core/game_server_chat.cpp
  src/core/game_server_combat.cpp
  src/core/game_server_core.cpp
  src/core/game_server_encounter.cpp
  src/core/game_server_movement.cpp
  src/core/game_server_rest_time.cpp
  src/core/game_server_spell.cpp
  src/core/game_server_tokens.cpp
  src/core/game_server_vision.cpp
)
target_include_directories(dnd_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(dnd_core PUBLIC Threads::Threads)
target_compile_options(dnd_core PRIVATE ${DND_WARNINGS})
if(WIN32)
  # rand_s из UCRT объявлен только при этом флаге: им заполняются ключи и
  # запросы рукопожатия системным генератором.
  target_compile_definitions(dnd_core PRIVATE _CRT_RAND_S)
endif()

add_library(dnd_net STATIC
  src/net/net_client.cpp
  src/net/net_server.cpp
  src/net/protocol.cpp
  src/net/tcp_socket.cpp
)
target_link_libraries(dnd_net PUBLIC dnd_core)
# Boost.Asio — header-only сетевая библиотека. В отличие от SDL, Boost ставится
# системным пакетом: MSYS2 mingw-w64-ucrt-x86_64-boost, Debian/Ubuntu
# libboost-dev, macOS `brew install boost`. Компилируемые части не нужны.
find_package(Boost 1.74 REQUIRED CONFIG)
# Asio только заголовочный, компилируемые части Boost не линкуются. SYSTEM:
# заголовки Boost не должны попадать в clang-tidy нашего кода.
get_target_property(DND_BOOST_INCLUDE_DIR Boost::headers
  INTERFACE_INCLUDE_DIRECTORIES)
target_include_directories(dnd_net SYSTEM PRIVATE ${DND_BOOST_INCLUDE_DIR})
target_compile_options(dnd_net PRIVATE ${DND_WARNINGS})
if(WIN32)
  # Asio требует Windows 7 API и тянет winsock; AcceptEx живёт в mswsock.
  target_compile_definitions(dnd_net PRIVATE _WIN32_WINNT=0x0601)
  target_link_libraries(dnd_net PUBLIC ws2_32 mswsock)
endif()

add_executable(${PROJECT_NAME}
  src/main.cpp
  src/app/app_lifecycle.cpp
  src/app/app_events.cpp
  src/app/app_editor.cpp
  src/app/app_editor_map.cpp
  src/app/app_menu.cpp
  src/app/app_sheet.cpp
  src/app/app_panels.cpp
  src/app/app_chat.cpp
  src/app/app_net.cpp
  src/app/app_session_log.cpp
  src/app/app_campaign_save.cpp
  src/app/app_party.cpp
  src/app/app_ui.cpp
  src/app/file_log.cpp
  src/app/instance_lock.cpp
  src/app/update_service.cpp
  src/render/editor_renderer.cpp
  src/render/grid_board.cpp
  src/render/grid_tokens.cpp
  src/render/menu_renderer.cpp
  src/render/button.cpp
  src/render/shape_renderer.cpp
  src/render/shape_shader.cpp
  src/render/text_field.cpp
  src/render/text_renderer.cpp
  src/render/ui_bestiary.cpp
  src/render/ui_chat.cpp
src/render/ui_conditions.cpp
  src/render/ui_initiative.cpp
  src/render/ui_log.cpp
  src/render/ui_overlay.cpp
  src/render/ui_scenes.cpp
  src/render/ui_scrollbar.cpp
  src/render/ui_sheet.cpp
  src/render/ui_tokens.cpp
)

# SDF-шейдер скруглений (виджеты интерфейса). Фрагментный шейдер работает
# только на GPU-бэкенде SDL_Renderer (Vulkan/D3D12), поэтому он компилируется
# в SPIR-V и встраивается в exe массивом байт. Без glslangValidator на машине
# сборки exe соберётся без шейдера: останутся запечённые SDF-тайлы.
set(DND_SHADER_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(DND_SHAPE_SHADER_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/render/shaders/rounded_rect.frag")
set(DND_SHAPE_SHADER_HEADER "${DND_SHADER_GEN_DIR}/shape_shader_spirv.h")
file(MAKE_DIRECTORY "${DND_SHADER_GEN_DIR}")
find_program(DND_GLSLANG_VALIDATOR NAMES glslangValidator glslangValidator.exe
  HINTS "$ENV{MSYS2_ROOT}/ucrt64/bin" "C:/msys64/ucrt64/bin" "/ucrt64/bin")
if(DND_GLSLANG_VALIDATOR)
  set(DND_SHAPE_SHADER_SPV "${DND_SHADER_GEN_DIR}/rounded_rect.frag.spv")
  # --target-env vulkan1.0: SDL_GPU грузит SPIR-V без пересборки, а Vulkan 1.0
  # принимает любой драйвер.
  add_custom_command(
    OUTPUT "${DND_SHAPE_SHADER_SPV}"
    COMMAND "${DND_GLSLANG_VALIDATOR}" -V --target-env vulkan1.0
            -o "${DND_SHAPE_SHADER_SPV}" "${DND_SHAPE_SHADER_SRC}"
    DEPENDS "${DND_SHAPE_SHADER_SRC}"
    COMMENT "Собираю SDF-шейдер скруглений (SPIR-V)"
    VERBATIM)
  add_custom_command(
    OUTPUT "${DND_SHAPE_SHADER_HEADER}"
    COMMAND "${CMAKE_COMMAND}"
            "-DINPUT=${DND_SHAPE_SHADER_SPV}"
            "-DOUTPUT=${DND_SHAPE_SHADER_HEADER}"
            "-DSYMBOL=kRoundedRectSpirv"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_binary.cmake"
    DEPENDS "${DND_SHAPE_SHADER_SPV}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_binary.cmake"
    COMMENT "Встраиваю SDF-шейдер в заголовок"
    VERBATIM)
  message(STATUS "SDF shader: ${DND_GLSLANG_VALIDATOR}")
else()
  message(WARNING
    "glslangValidator не найден: SDF-шейдер не собирается, "
    "виджеты останутся на запечённых тайлах")
  file(WRITE "${DND_SHAPE_SHADER_HEADER}"
    "// glslangValidator не найден при конфигурации.\n#pragma once\n\n#define DND_HAVE_SHAPE_SHADER 0\n")
endif()
target_sources(${PROJECT_NAME} PRIVATE "${DND_SHAPE_SHADER_HEADER}")
target_include_directories(${PROJECT_NAME} PRIVATE "${DND_SHADER_GEN_DIR}")

# GUI-сборка без окна консоли: диагностика идёт в virtual_dnd_tabletop.log
# рядом с .exe. Иконка exe (проводник, панель задач) — ресурс из
# assets/icon.ico; окно ставит её же из встроенного PNG.
if(WIN32)
  set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)
  enable_language(RC)
  set(DND_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.ico")
  configure_file(src/app/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
  target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
  # .rc подключает .ico по абсолютному пути, и ninja его не видит: без этой
  # зависимости перерисованная иконка не попадала бы в exe до переконфигурации.
  set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/app.rc"
    PROPERTIES OBJECT_DEPENDS "${DND_ICON_PATH}")
endif()

# Версия из git describe: строка `DND_VERSION` уходит в `--version`, в
# метаданные SDL и в решение об автообновлении (суффикс = developer build).
target_compile_definitions(${PROJECT_NAME} PRIVATE
  SDL_MAIN_USE_CALLBACKS
  DND_VERSION="${DND_VERSION}"
)
target_compile_options(${PROJECT_NAME} PRIVATE ${DND_WARNINGS})

target_link_libraries(${PROJECT_NAME} PRIVATE
  dnd_core
  dnd_net
  SDL3::SDL3
  SDL3_image::SDL3_image
  SDL3_ttf::SDL3_ttf
)

# WinHTTP только в exe-цели: dnd_core остаётся без сокетов и системных
# библиотек, а тесты не тянут сеть.
if(WIN32)
  target_link_libraries(${PROJECT_NAME} PRIVATE winhttp)
endif()

# MinGW по умолчанию тянет libstdc++-6.dll, libgcc_s_seh-1.dll и
# libwinpthread-1.dll из MSYS2: на машине игрока их нет, и exe не стартует.
# Runtime линкуется статически, иначе архив релиза — не один файл.
if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_link_options(${PROJECT_NAME} PRIVATE
    -static-libgcc
    -static-libstdc++
    -static
  )
endif()

enable_testing()

add_executable(dnd_core_tests
  tests/core_tests.cpp
  tests/core_tests_spell.cpp
  tests/core_tests_grid.cpp
  tests/core_tests_vision.cpp
  tests/core_tests_ownership.cpp
  tests/core_tests_damage_rest.cpp
  tests/core_tests_conditions.cpp
  tests/core_tests_attacks.cpp
  tests/core_tests_content.cpp
  tests/core_tests_levels.cpp
  tests/core_tests_misc.cpp
  tests/core_tests_encounter.cpp
  tests/core_tests_sheet.cpp
  tests/core_tests_aoe.cpp
  tests/core_tests_serialization.cpp
  tests/core_tests_server_golden.cpp
  tests/core_tests_equipment.cpp
  tests/core_tests_campaign.cpp
  tests/core_tests_chat.cpp
  tests/core_tests_button.cpp
  tests/core_tests_token_bar.cpp
  tests/core_tests_protocol.cpp
  tests/core_tests_crypto.cpp
  tests/core_tests_ui_model.cpp
  tests/core_tests_app_logic.cpp
  tests/core_tests_text_edit.cpp
)
target_link_libraries(dnd_core_tests PRIVATE dnd_core)
target_compile_options(dnd_core_tests PRIVATE ${DND_WARNINGS})

add_test(NAME core_tests COMMAND dnd_core_tests)

add_executable(dnd_net_tests
  tests/net_tests.cpp
)
target_link_libraries(dnd_net_tests PRIVATE dnd_net)
target_compile_options(dnd_net_tests PRIVATE ${DND_WARNINGS})

add_test(NAME net_tests COMMAND dnd_net_tests)

# Контент — ассет рядом с .exe: игра и core_tests читают
# assets/content/monsters.dndcontent. Без post-build копии в dev-сборке файла
# рядом с бинарником нет.
set(DND_CONTENT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets/content")
# Встроенный резерв и поставка классов используют один источник.
set(DND_CLASSES "${DND_CONTENT_DIR}/classes.dndcontent")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DND_CLASSES}")
file(READ "${DND_CLASSES}" DND_CLASS_TEXT)
configure_file(src/core/default_classes.h.in generated/default_classes.h @ONLY)
target_include_directories(dnd_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
foreach(dnd_target ${PROJECT_NAME} dnd_core_tests)
  add_custom_command(TARGET ${dnd_target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${DND_CONTENT_DIR}" "$<TARGET_FILE_DIR:${dnd_target}>/assets/content"
    COMMENT "Копирую assets/content рядом с ${dnd_target}")
endforeach()

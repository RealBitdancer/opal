# Copyright (c) 2026 Bitdancer (github.com/RealBitdancer).
# SPDX-License-Identifier: MIT

add_executable(opal_player
    src/player.c
    src/player_format.h
    src/format_dro.c
    src/format_dro.h
    src/format_hsc.c
    src/format_hsc.h
    src/format_imf.c
    src/format_imf.h
)
target_link_libraries(opal_player PRIVATE opal opal_miniaudio)
set_target_properties(opal_player PROPERTIES
    OUTPUT_NAME player
    FOLDER "examples"
)
opal_strict_warnings(opal_player)
if(MSVC)
    target_compile_definitions(opal_player PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

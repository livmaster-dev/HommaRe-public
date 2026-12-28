# pop_ios_bundle(<target>): an iPad app under build/ios, signed automatically by
# Xcode with RECOMP_IOS_TEAM, carrying the game files under game/.
# With RECOMP_BUNDLE_GAME off (tools/build.py --no-game-files) the app carries
# no game: the player adds it on the device, from a copied game folder or from
# the GOG offline installers (the native launcher, LauncherInstaller.swift).
option(RECOMP_BUNDLE_GAME "iOS: carry the developer's game files in the app (game/)" ON)
function(pop_ios_bundle target)
  configure_file(${POP_ROOT}/host/Info-ios.plist.in ${CMAKE_BINARY_DIR}/generated/Info-ios.plist @ONLY)
  set_target_properties(${target} PROPERTIES
    MACOSX_BUNDLE ON
    OUTPUT_NAME ${RECOMP_APP_NAME}
    RUNTIME_OUTPUT_DIRECTORY ${POP_BUILD_DIR}
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_BINARY_DIR}/generated/Info-ios.plist
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${RECOMP_BUNDLE_ID}
    XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${RECOMP_IOS_TEAM}"
    XCODE_ATTRIBUTE_CODE_SIGN_STYLE Automatic
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "Apple Development"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET 17.0
    XCODE_ATTRIBUTE_ENABLE_BITCODE NO
    "XCODE_ATTRIBUTE_INFOPLIST_KEY_UISupportedInterfaceOrientations~ipad"
      "UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight")
  # A game whose arena or working set outgrows iOS's defaults ships its own
  # entitlements (e.g. increased-memory-limit) beside game.toml.
  if(EXISTS ${RECOMP_GAME_DIR}/ios.entitlements)
    set_target_properties(${target} PROPERTIES
      XCODE_ATTRIBUTE_CODE_SIGN_ENTITLEMENTS ${RECOMP_GAME_DIR}/ios.entitlements)
  endif()
  # The shared SDL of a multi-game app (Dependencies.cmake), embedded like FFmpeg.
  set(pop_embeds ${RECOMP_FFMPEG_LIBRARIES})
  if(RECOMP_GAME_MODULES)
    list(APPEND pop_embeds SDL3-shared)
  endif()
  if(RECOMP_VIDEO)
    # Let Xcode copy and sign the imported dylibs with the app's selected
    # identity/team. Plain post-build copies are not signed automatically.
    # These properties are supported since CMake 3.20 (the kit needs 3.24).
    set_target_properties(${target} PROPERTIES
      BUILD_WITH_INSTALL_RPATH ON
      INSTALL_RPATH "@executable_path/Frameworks"
      XCODE_ATTRIBUTE_LD_RUNPATH_SEARCH_PATHS "@executable_path/Frameworks"
      # Paths, not the imported target names: the Xcode generator resolves
      # embedded items by file, and the dylibs exist once the ffmpeg project
      # has built (the app depends on it through pop_link_video).
      XCODE_EMBED_FRAMEWORKS "${pop_embeds}"
      XCODE_EMBED_FRAMEWORKS_CODE_SIGN_ON_COPY YES)
    add_dependencies(${target} ffmpeg)
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS
      ${POP_ROOT}/third_party/ffmpeg/NOTICE.md)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${POP_ROOT}/third_party/ffmpeg/NOTICE.md
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/ffmpeg-NOTICE.md
      COMMENT "Copying the FFmpeg notice into ${RECOMP_APP_NAME}.app"
      VERBATIM)
  endif()
  # The game itself, filtered by games/<id>/game.toml [bundle].exclude. A stub
  # build has no game to bundle, nor has a build without RECOMP_BUNDLE_GAME;
  # the staging adds files and removes none, so that one also clears what an
  # earlier build of the same tree staged.
  if(NOT POP_TRANSLATE STREQUAL "STUB" AND NOT RECOMP_BUNDLE_GAME)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E rm -rf $<TARGET_BUNDLE_CONTENT_DIR:${target}>/game
      COMMENT "Leaving the game files out of ${RECOMP_APP_NAME}.app"
      VERBATIM)
  endif()
  if(NOT POP_TRANSLATE STREQUAL "STUB")
    if(RECOMP_BUNDLE_GAME)
      add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${Python3_EXECUTABLE} ${POP_ROOT}/tools/stage_game_files.py
                --game-dir ${RECOMP_GAME_DIR}
                --source ${RECOMP_DEVELOPER_STAGE_DIR}
                --dest $<TARGET_BUNDLE_CONTENT_DIR:${target}>/game
        WORKING_DIRECTORY ${POP_ROOT}
        COMMENT "Staging game files into ${RECOMP_APP_NAME}.app/game"
        VERBATIM)
    endif()
    # The app icon is the game's own: the repository's icon.png artwork when
    # it ships one, else the executable's icon group, scaled.
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${Python3_EXECUTABLE} ${POP_ROOT}/tools/extract_icon.py
              --exe ${RECOMP_DEVELOPER_EXE} --image ${RECOMP_GAME_DIR}/icon.png
              --dest $<TARGET_BUNDLE_CONTENT_DIR:${target}>
      WORKING_DIRECTORY ${POP_ROOT}
      COMMENT "Extracting the app icon from the game executable"
      VERBATIM)
  endif()
  # classic-modes.json is one resource the host reads at startup; the
  # translation's symbol table is the other (the mod foundation's settings
  # store initialises only after it loads).
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${POP_ROOT}/tools/recomp/baseline/classic-modes.json
            $<TARGET_BUNDLE_CONTENT_DIR:${target}>/classic-modes.json
    VERBATIM)
  # The native launcher's list of games, when the game repository has one
  # ([launcher] config_dir: an expansion's is its base game's).
  if(EXISTS ${RECOMP_LAUNCHER_CONFIG_DIR}/launcher-games.json)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${RECOMP_LAUNCHER_CONFIG_DIR}/launcher-games.json
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/launcher-games.json
      VERBATIM)
  endif()
  # Installing from GOG installers (LauncherInstaller.swift): the install
  # manifests (names, sizes and SHA-256 only) beside launcher-games.json, and
  # the licences of innoextract and the libraries built into the app with it.
  if(EXISTS ${RECOMP_LAUNCHER_CONFIG_DIR}/launcher-manifests)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${RECOMP_LAUNCHER_CONFIG_DIR}/launcher-manifests
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/launcher-manifests
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${POP_ROOT}/third_party/innoextract/NOTICE.md
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/innoextract-NOTICE.md
      VERBATIM)
  endif()
  # [ios] ui_mods: the game's interface mods as recipes (ui-mods/<name>.recipe,
  # tools/ui_recipe.py); host/ui_mods.cpp makes the mods from the player's
  # install at start. What an earlier build of this tree put there goes first,
  # as does its profile-seed/.
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E rm -rf $<TARGET_BUNDLE_CONTENT_DIR:${target}>/ui-mods
            $<TARGET_BUNDLE_CONTENT_DIR:${target}>/profile-seed
    VERBATIM)
  foreach(recipe IN LISTS RECOMP_IOS_UI_MODS)
    if(EXISTS "${recipe}")
      get_filename_component(recipe_name "${recipe}" NAME)
      add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${recipe}"
                $<TARGET_BUNDLE_CONTENT_DIR:${target}>/ui-mods/${recipe_name}
        VERBATIM)
    else()
      message(WARNING "[ios] ui_mods: ${recipe} is not there")
    endif()
  endforeach()
  # [ios] profile_files: copied under profile-seed/ in the bundle; the host puts
  # them in the player's profile at start (host/sdl/platform_ui_ios.mm).
  foreach(rec IN LISTS RECOMP_IOS_PROFILE_FILES)
    string(REPLACE "|" ";" pair "${rec}")
    list(GET pair 0 dest)
    list(GET pair 1 src)
    if(EXISTS "${src}")
      add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${src}"
                $<TARGET_BUNDLE_CONTENT_DIR:${target}>/profile-seed/${dest}
        VERBATIM)
    else()
      message(STATUS "[ios] profile_files: ${src} is not there; ${dest} stays out")
    endif()
  endforeach()
  # The picture the launcher shows while it looks for the games.
  if(EXISTS ${RECOMP_LAUNCHER_CONFIG_DIR}/launcher-splash.jpg)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${RECOMP_LAUNCHER_CONFIG_DIR}/launcher-splash.jpg
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/launcher-splash.jpg
      VERBATIM)
  endif()
  # The game's touch art (touch-ui/: e.g. camera-panel/, the camera buttons
  # over a 3D map), when it ships any; the host draws plain controls without it.
  if(EXISTS ${RECOMP_GAME_DIR}/touch-ui)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${RECOMP_GAME_DIR}/touch-ui
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/touch-ui
      VERBATIM)
  endif()
  # The fonts of the game's native screens (native-screens/fonts/, with their
  # licences), registered by the screens at run time.
  if(EXISTS ${RECOMP_GAME_DIR}/native-screens/fonts)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${RECOMP_GAME_DIR}/native-screens/fonts
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/native-screens-fonts
      VERBATIM)
  endif()
  # Their own pictures (native-screens/art/: the panels' slate grain), read
  # by the screens at run time; the .png files alone, not the scripts making them.
  file(GLOB pop_screen_art ${RECOMP_GAME_DIR}/native-screens/art/*.png)
  if(pop_screen_art)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_BUNDLE_CONTENT_DIR:${target}>/native-screens-art
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${pop_screen_art}
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/native-screens-art
      VERBATIM)
  endif()
  # The game's shipped on-screen control layouts, when it has any (spec
  # section 5): host_resource("controls") is the flat bundle's own root here.
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${Python3_EXECUTABLE} ${POP_ROOT}/tools/copy_layouts.py
            --game-dir ${RECOMP_GAME_DIR}
            --dest $<TARGET_BUNDLE_CONTENT_DIR:${target}>/controls
    WORKING_DIRECTORY ${POP_ROOT}
    COMMENT "Bundling ${RECOMP_APP_NAME}.app's control layouts"
    VERBATIM)
  # The General MIDI bank for a game that ships none, with its licence.
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${POP_ROOT}/third_party/soundfonts/generaluser-gs/GeneralUser-GS.sf2
            $<TARGET_BUNDLE_CONTENT_DIR:${target}>/general-midi.sf2
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${POP_ROOT}/third_party/soundfonts/generaluser-gs/LICENSE
            $<TARGET_BUNDLE_CONTENT_DIR:${target}>/general-midi-LICENSE.txt
    VERBATIM)
  if(EXISTS ${POP_BUILD_ROOT}/recomp/symbols.json)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different ${POP_BUILD_ROOT}/recomp/symbols.json
              $<TARGET_BUNDLE_CONTENT_DIR:${target}>/symbols.json
      VERBATIM)
  endif()
endfunction()

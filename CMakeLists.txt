cmake_minimum_required(VERSION 3.16)

project(ApkStudio VERSION 7.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find Qt6
find_package(Qt6 REQUIRED COMPONENTS Core CorePrivate Concurrent Gui Network Widgets Svg Xml)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Git version info
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --abbrev-ref HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_BRANCH
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_COMMIT_FULL
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-list HEAD --count
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_COMMIT_NUMBER
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_COMMIT_SHORT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    execute_process(
        COMMAND ${GIT_EXECUTABLE} tag -l --points-at HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE GIT_TAG
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
else()
    set(GIT_BRANCH "unknown")
    set(GIT_COMMIT_FULL "unknown")
    set(GIT_COMMIT_NUMBER "0")
    set(GIT_COMMIT_SHORT "unknown")
    set(GIT_TAG "")
endif()

# Add QHexView subdirectory
add_subdirectory(QHexView)

# Application sources
set(SOURCES
    sources/adbinstallworker.cpp
    sources/applicationproject.cpp
    sources/applicationtransaction.cpp
    sources/applicationrename.cpp
    sources/applicationicons.cpp
    sources/applicationdialog.cpp
    sources/apkdecompiledialog.cpp
    sources/apkdecompileworker.cpp
    sources/apkrecompileworker.cpp
    sources/apksignworker.cpp
    sources/appearancesettingswidget.cpp
    sources/binarysettingswidget.cpp
    sources/builddialog.cpp
    sources/fileassociations.cpp
    sources/devicelistworker.cpp
    sources/devicemanager.cpp
    sources/devicefiles.cpp
    sources/packages.cpp
    sources/apkresources.cpp
    sources/apkdex.cpp
    sources/analysisviews.cpp
    sources/sourceinsight.cpp
    sources/insightactions.cpp
    sources/resourcepreview.cpp
    sources/resourcemanager.cpp
    sources/deviceconsole.cpp
    sources/customize.cpp
    sources/packagemerge.cpp
    sources/packagecli.cpp
    sources/packageviews.cpp
    sources/deviceexplorer.cpp
    sources/deviceselectiondialog.cpp
    sources/findinfilesdialog.cpp
    sources/findreplacedialog.cpp
    sources/flickcharm.cpp
    sources/frameworkdialog.cpp
    sources/hexedit.cpp
    sources/imageviewerwidget.cpp
    sources/keystoregeneratedialog.cpp
    sources/keystoregenerateworker.cpp
    sources/manifest.cpp
    sources/manifest.h
    sources/mainwindow.cpp
    sources/mcpserver.cpp
    sources/studiomcp.cpp
    sources/mcpworkspace.cpp
    sources/mcppackages.cpp
    sources/mcpdevices.cpp
    sources/workspace.cpp
    sources/tabs.cpp
    sources/tasks.cpp
    sources/polish.cpp
    sources/workspacepanels.cpp
    sources/projectfiles.cpp
    sources/terminal.cpp
    sources/processutils.cpp
    sources/settingsdialog.cpp
    sources/signingconfigdialog.cpp
    sources/signingconfigwidget.cpp
    sources/smalinavigation.cpp
    sources/smalinavigationdialog.cpp
    sources/sourcecodeedit.cpp
    sources/editorfeatures.cpp
    sources/editorassist.cpp
    sources/studio.cpp
    sources/splashwindow.cpp
    sources/themedsyntaxhighlighter.cpp
    sources/tooldownloaddialog.cpp
    sources/tooldownloadworker.cpp
    sources/tooltask.cpp
    sources/tooltask.h
    sources/toolupdates.cpp
    sources/versionresolveworker.cpp
)

set(HEADERS
    sources/adbinstallworker.h
    sources/apkdecompiledialog.h
    sources/apkdecompileworker.h
    sources/apkrecompileworker.h
    sources/apksignworker.h
    sources/appearancesettingswidget.h
    sources/binarysettingswidget.h
    sources/builddialog.h
    sources/fileassociations.h
    sources/devicelistworker.h
    sources/devicemanager.h
    sources/packages.h
    sources/apkanalysis.h
    sources/apkbinary.h
    sources/deviceexplorer.h
    sources/deviceselectiondialog.h
    sources/findinfilesdialog.h
    sources/findreplacedialog.h
    sources/flickcharm.h
    sources/frameworkdialog.h
    sources/hexedit.h
    sources/imageviewerwidget.h
    sources/keystoregeneratedialog.h
    sources/keystoregenerateworker.h
    sources/mainwindow.h
    sources/mcpserver.h
    sources/mcpschema.h
    sources/studiomcp.h
    sources/processutils.h
    sources/searchmatch.h
    sources/searchpattern.h
    sources/settingsdialog.h
    sources/signingconfigdialog.h
    sources/signingconfigwidget.h
    sources/smalinavigation.h
    sources/smalinavigationdialog.h
    sources/sourcecodeedit.h
    sources/terminal.h
    sources/studio.h
    sources/splashwindow.h
    sources/themedsyntaxhighlighter.h
    sources/tooldownloaddialog.h
    sources/tooldownloadworker.h
    sources/toolupdates.h
    sources/versionresolveworker.h
)

set(RESOURCES
    resources/all.qrc
)

# Share the application code between the desktop executable and UI tests.
add_library(ApkStudioCore STATIC ${SOURCES} ${HEADERS})

# Create executable
if(WIN32)
    target_link_libraries(ApkStudioCore PRIVATE shell32)
    add_executable(${PROJECT_NAME} WIN32 sources/main.cpp ${RESOURCES})
    add_executable(ApkStudio-cli sources/main.cpp)
    target_compile_definitions(ApkStudio-cli PRIVATE APKSTUDIO_CLI)
    target_link_libraries(ApkStudio-cli PRIVATE ApkStudioCore)
    set_target_properties(ApkStudio-cli PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>)
elseif(APPLE)
    enable_language(OBJCXX)
    target_sources(ApkStudioCore PRIVATE sources/fileassociations_mac.mm)
    set_target_properties(ApkStudioCore PROPERTIES OBJCXX_STANDARD 17)
    target_link_libraries(ApkStudioCore PRIVATE "-framework AppKit" "-framework UniformTypeIdentifiers")
    add_executable(${PROJECT_NAME} MACOSX_BUNDLE sources/main.cpp ${RESOURCES})
else()
    add_executable(${PROJECT_NAME} sources/main.cpp ${RESOURCES})
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE ApkStudioCore)

# Include directories
target_include_directories(ApkStudioCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/sources
)

# Link libraries
target_link_libraries(ApkStudioCore PRIVATE Qt6::CorePrivate Qt6::Concurrent Qt6::Xml)
target_link_libraries(ApkStudioCore PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Widgets
    Qt6::Svg
    QHexView
)


# Compile definitions
target_compile_definitions(ApkStudioCore PRIVATE
    STUDIO_VERSION="${PROJECT_VERSION}"
    QT_VERSION_QT6
    GIT_BRANCH="${GIT_BRANCH}"
    GIT_COMMIT_FULL="${GIT_COMMIT_FULL}"
    GIT_COMMIT_NUMBER="${GIT_COMMIT_NUMBER}"
    GIT_COMMIT_SHORT="${GIT_COMMIT_SHORT}"
    GIT_TAG="${GIT_TAG}"
)

# Windows specific
if(WIN32)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        WIN32_EXECUTABLE TRUE
    )
    if(EXISTS ${CMAKE_SOURCE_DIR}/resources/icon.ico)
        # Create resource file for icon
        file(WRITE ${CMAKE_BINARY_DIR}/app.rc
            "IDI_ICON1 ICON DISCARDABLE \"${CMAKE_SOURCE_DIR}/resources/icon.ico\"\n"
        )
        target_sources(${PROJECT_NAME} PRIVATE ${CMAKE_BINARY_DIR}/app.rc)
    endif()
endif()

# macOS specific
if(APPLE)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        MACOSX_BUNDLE TRUE
    )
    include(cmake/FileTypes.cmake)
    configure_file(resources/Info.plist.in Info.plist @ONLY)
    set_target_properties(${PROJECT_NAME} PROPERTIES MACOSX_BUNDLE_INFO_PLIST ${CMAKE_BINARY_DIR}/Info.plist)
    if(EXISTS ${CMAKE_SOURCE_DIR}/resources/icon.icns)
        set(MACOSX_BUNDLE_ICON_FILE "icon.icns")
        set_target_properties(${PROJECT_NAME} PROPERTIES
            MACOSX_BUNDLE_ICON_FILE ${MACOSX_BUNDLE_ICON_FILE}
        )
        # Copy icon to bundle Resources
        set(APP_ICON_RESOURCE_MACOSX "${CMAKE_SOURCE_DIR}/resources/icon.icns")
        set_source_files_properties(${APP_ICON_RESOURCE_MACOSX} PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources"
        )
        # Add icon to target so it's included in the bundle
        target_sources(${PROJECT_NAME} PRIVATE ${APP_ICON_RESOURCE_MACOSX})
    endif()
endif()

# Install rules (Unix)
if(UNIX AND NOT APPLE)
    install(TARGETS ${PROJECT_NAME}
        RUNTIME DESTINATION bin
    )
    install(FILES resources/icon.png
        DESTINATION share/pixmaps RENAME apkstudio.png
    )
    install(FILES resources/apkstudio.desktop
        DESTINATION share/applications
    )
endif()

# Install rules (macOS)
if(APPLE)
    install(TARGETS ${PROJECT_NAME}
        BUNDLE DESTINATION .
        RUNTIME DESTINATION bin
    )
endif()

# Set output directories
if(WIN32)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    )
else()
    set_target_properties(${PROJECT_NAME} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    )
endif()

option(BUILD_TESTING "Build APK Studio regression tests" OFF)
option(APKSTUDIO_COVERAGE "Instrument APK Studio sources for gcov" OFF)
if(APKSTUDIO_COVERAGE)
    if(NOT BUILD_TESTING OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        message(FATAL_ERROR "Coverage requires BUILD_TESTING=ON and GCC.")
    endif()
    target_compile_options(ApkStudioCore PRIVATE --coverage -O0 -fprofile-update=atomic)
    target_link_options(ApkStudioCore INTERFACE --coverage)
endif()

if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    if(WIN32)
        add_test(NAME CommandLineHelp COMMAND ApkStudio-cli --help)
    else()
        add_test(NAME CommandLineHelp COMMAND ApkStudio --cli --help)
    endif()
    set_tests_properties(CommandLineHelp PROPERTIES PASS_REGULAR_EXPRESSION "APK Studio --cli COMMAND" TIMEOUT 15)

    # The offscreen plugin on Windows needs a font directory to render real glyphs.
    set(test_environment "QT_QPA_PLATFORM=offscreen")
    if(WIN32 AND IS_DIRECTORY "$ENV{SystemRoot}/Fonts")
        list(APPEND test_environment "QT_QPA_FONTDIR=$ENV{SystemRoot}/Fonts")
    endif()

    function(add_studio_test name timeout)
        string(TOLOWER "${name}" source)
        add_executable(${name} tests/${source}.cpp ${RESOURCES})
        target_link_libraries(${name} PRIVATE ApkStudioCore Qt6::Test ${ARGN})
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "${test_environment}" TIMEOUT ${timeout})
    endfunction()

    add_studio_test(ApplicationTests 120)
    add_studio_test(AssociationTests 60 Qt6::CorePrivate)
    add_studio_test(DeviceTests 120)
    add_studio_test(EditorTests 180)
    add_studio_test(McpTests 240)
    add_studio_test(ProcessTests 120)
    add_studio_test(WorkflowTests 300 Qt6::CorePrivate)
    # The snapshot tests create a fresh HOME and supply their own Git identity.
    set_property(TEST ProcessTests APPEND PROPERTY ENVIRONMENT "GIT_CONFIG_COUNT=0" "GIT_CONFIG_NOSYSTEM=1")

    add_executable(AdbFixture tests/adbfixture.cpp)
    target_link_libraries(AdbFixture PRIVATE Qt6::Core)
    foreach(suite IN ITEMS DeviceTests WorkflowTests)
        target_compile_definitions(${suite} PRIVATE TEST_ADB="$<TARGET_FILE:AdbFixture>")
        add_dependencies(${suite} AdbFixture)
    endforeach()

    foreach(scale IN ITEMS 1.25 1.5 1.75 2)
        add_test(NAME InterfaceScale-${scale} COMMAND EditorTests iconLabelAlignment resourcePreviews customization)
        set_tests_properties(InterfaceScale-${scale} PROPERTIES
            ENVIRONMENT "${test_environment};QT_SCALE_FACTOR=${scale}" TIMEOUT 30)
    endforeach()
endif()


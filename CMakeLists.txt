cmake_minimum_required(VERSION 3.16)

# CMake project VERSION is numeric; preserve the full RC/Git release identity.
include(cmake/KMillerVersion.cmake)
project(KMiller VERSION ${KMILLER_NUMERIC_VERSION} LANGUAGES CXX)
message(STATUS "KMiller version: ${KMILLER_RELEASE_VERSION}")

# ===== Build settings =====
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# ===== Dependencies =====
find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

find_package(Qt6 REQUIRED COMPONENTS Widgets Multimedia MultimediaWidgets DBus Concurrent)
find_package(KF6KIO REQUIRED)               # provides KF6::KIOCore/KIOWidgets/KIOFileWidgets
# ECM's Poppler::Qt6 target also links Poppler's private core SONAME directly.
# Use the public Qt wrapper package instead so rolling core-ABI updates remain
# an implementation detail of the matching poppler-qt6 system package.
find_package(PkgConfig REQUIRED)
pkg_check_modules(PopplerQt6 REQUIRED IMPORTED_TARGET poppler-qt6)
find_package(KF6Archive REQUIRED)
find_package(KF6WidgetsAddons REQUIRED)

# ===== Sources / target =====
option(KMILLER_ENABLE_QA "Compile internal QA command modes into kmiller" OFF)

add_executable(kmiller
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
    src/Pane.cpp
    src/Pane.h
    src/MillerView.cpp
    src/MillerView.h
    src/QuickLookDialog.cpp
    src/QuickLookDialog.h
    src/ThumbCache.cpp
    src/ThumbCache.h
    src/FileOpsService.cpp
    src/FileOpsService.h
    src/SettingsDialog.cpp
    src/SettingsDialog.h
    src/PropertiesDialog.cpp
    src/PropertiesDialog.h
    src/FileChooserPortal.cpp
    src/FileChooserPortal.h
    src/FileChooserDialog.cpp
    src/FileChooserDialog.h
    src/PaneNavigationState.cpp
    src/PaneNavigationState.h
    src/DialogUtils.cpp
    src/DialogUtils.h
    src/OpenWithService.cpp
    src/OpenWithService.h
    src/LocalFilePolicy.cpp
    src/LocalFilePolicy.h
    src/PaneFileOperationCoordinator.cpp
    src/PaneFileOperationCoordinator.h
    src/PaneContextMenuPolicy.cpp
    src/PaneContextMenuPolicy.h
    src/PaneSearchPolicy.cpp
    src/PaneSearchPolicy.h
    src/PaneSettingsApplier.cpp
    src/PaneSettingsApplier.h
    src/PaneArchivePolicy.cpp
    src/PaneArchivePolicy.h
    src/SymlinkItemDelegate.cpp
    src/SymlinkItemDelegate.h
    src/ArchiveService.cpp
    src/ArchiveService.h
    src/SafeFileCreator.cpp
    src/SafeFileCreator.h
    src/BoundedImageLoader.cpp
    src/BoundedImageLoader.h
    src/BoundedPdfRenderer.cpp
    src/BoundedPdfRenderer.h
    src/QuickLookHighlighter.cpp
    src/QuickLookHighlighter.h
    src/BatchRenamePlanner.cpp
    src/BatchRenamePlanner.h
    src/BatchRenameDialog.cpp
    src/BatchRenameDialog.h
    data/kmiller.qrc
)

if(KMILLER_ENABLE_QA)
  target_sources(kmiller PRIVATE
    src/QuickLookQa.cpp
    src/QuickLookQa.h
    src/UiRegressionQa.cpp
    src/UiRegressionQa.h)
  target_compile_definitions(kmiller PRIVATE KMILLER_ENABLE_QA=1)
endif()

target_include_directories(kmiller PRIVATE src)

target_link_libraries(kmiller
    Qt6::Widgets
    Qt6::Multimedia
    Qt6::MultimediaWidgets
    Qt6::DBus
    Qt6::Concurrent
    KF6::KIOCore
    KF6::WidgetsAddons
    KF6::KIOWidgets
    KF6::KIOFileWidgets
    PkgConfig::PopplerQt6
    KF6::Archive
)
# ===== Install rules =====
include(GNUInstallDirs)

option(KMILLER_INSTALL_PORTAL "Install experimental xdg-desktop-portal integration files" OFF)
option(KMILLER_INSTALL_SOURCE_SNAPSHOT "Install source snapshot alongside docs for provenance" OFF)
set(KMILLER_DOC_DIR "${CMAKE_INSTALL_DOCDIR}" CACHE PATH "KMiller documentation install directory")

# Default to normal prefix-aware install behavior. For Cody's local trial launcher,
# prefer the documented user-local copy flow in INSTALL.md instead of hard-coded
# /opt, /usr/local, or /usr/share writes during a public build.
install(TARGETS kmiller RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Desktop entry
set(KMILLER_DESKTOP_FILE "${CMAKE_CURRENT_BINARY_DIR}/kmiller.desktop")
file(WRITE "${KMILLER_DESKTOP_FILE}" "[Desktop Entry]\nType=Application\nName=KMiller\nGenericName=File Manager\nComment=Miller-columns file manager with Quick Look\nExec=kmiller %U\nIcon=kmiller\nTerminal=false\nCategories=Qt;KDE;Utility;FileManager;\nMimeType=inode/directory;\n")
install(FILES "${KMILLER_DESKTOP_FILE}"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(EXISTS ${CMAKE_SOURCE_DIR}/data/kmiller.svg)
  install(FILES ${CMAKE_SOURCE_DIR}/data/kmiller.svg
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/data/kmiller.png)
  install(FILES ${CMAKE_SOURCE_DIR}/data/kmiller.png
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/data/io.github.diamondeyesfox.kmiller.metainfo.xml)
  install(FILES ${CMAKE_SOURCE_DIR}/data/io.github.diamondeyesfox.kmiller.metainfo.xml
          DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
endif()

# Install release/support docs when present.
foreach(_doc PATCHNOTES.md README.md INSTALL.md TROUBLESHOOTING.md)
  if(EXISTS ${CMAKE_SOURCE_DIR}/${_doc})
    install(FILES ${CMAKE_SOURCE_DIR}/${_doc}
            DESTINATION ${KMILLER_DOC_DIR})
  endif()
endforeach()
set(KMILLER_CURRENT_RELEASE_NOTES "${CMAKE_SOURCE_DIR}/docs/RELEASE_NOTES_${PROJECT_VERSION}.md")
if(EXISTS ${KMILLER_CURRENT_RELEASE_NOTES})
  install(FILES ${KMILLER_CURRENT_RELEASE_NOTES}
          DESTINATION ${KMILLER_DOC_DIR})
else()
  message(WARNING "Current release notes not found: ${KMILLER_CURRENT_RELEASE_NOTES}")
endif()

if(EXISTS ${CMAKE_SOURCE_DIR}/docs/RELEASE_CANDIDATE_CHECKLIST.md)
  install(FILES ${CMAKE_SOURCE_DIR}/docs/RELEASE_CANDIDATE_CHECKLIST.md
          DESTINATION ${KMILLER_DOC_DIR})
endif()

if(KMILLER_INSTALL_SOURCE_SNAPSHOT)
  install(DIRECTORY ${CMAKE_SOURCE_DIR}/src
          DESTINATION ${KMILLER_DOC_DIR}/source-snapshot
          FILES_MATCHING PATTERN "*.h" PATTERN "*.cpp")
  install(FILES ${CMAKE_SOURCE_DIR}/CMakeLists.txt
          DESTINATION ${KMILLER_DOC_DIR}/source-snapshot)
  install(DIRECTORY ${CMAKE_SOURCE_DIR}/cmake
          DESTINATION ${KMILLER_DOC_DIR}/source-snapshot)
endif()

# ===== FileChooser Portal files =====
# Portal mode is experimental; install only when explicitly requested so normal
# package/user-local installs do not mutate desktop portal routing unexpectedly.
if(KMILLER_INSTALL_PORTAL)
  if(EXISTS ${CMAKE_SOURCE_DIR}/data/kmiller.portal)
    install(FILES ${CMAKE_SOURCE_DIR}/data/kmiller.portal
            DESTINATION ${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal/portals)
  else()
    message(WARNING "data/kmiller.portal not found; skipping portal file installation")
  endif()

  if(EXISTS ${CMAKE_SOURCE_DIR}/data/org.freedesktop.impl.portal.desktop.kmiller.service)
    install(FILES ${CMAKE_SOURCE_DIR}/data/org.freedesktop.impl.portal.desktop.kmiller.service
            DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
  else()
    message(WARNING "portal D-Bus service file not found; skipping service installation")
  endif()
endif()

# Full identity includes prerelease and dirty/Git provenance suffixes.
target_compile_definitions(kmiller PRIVATE KMILLER_VERSION_STR="${KMILLER_RELEASE_VERSION}")

option(KMILLER_ENABLE_TESTS "Enable lightweight smoke tests" ON)
if(KMILLER_ENABLE_TESTS)
  enable_testing()
  add_subdirectory(tests/duplicate_operations)
  add_executable(kmiller_archive_safety tests/archive_safety/regression.cpp src/ArchiveService.h)
  target_link_libraries(kmiller_archive_safety PRIVATE Qt6::Core Qt6::Concurrent KF6::Archive)
  add_test(NAME kmiller_archive_safety COMMAND kmiller_archive_safety)
  set_tests_properties(kmiller_archive_safety PROPERTIES TIMEOUT 60)
  add_executable(kmiller_safe_file_creation
    tests/safe_file_creation/regression.cpp
    src/SafeFileCreator.cpp
    src/SafeFileCreator.h)
  target_include_directories(kmiller_safe_file_creation PRIVATE src)
  target_link_libraries(kmiller_safe_file_creation PRIVATE Qt6::Core)
  add_test(NAME kmiller_safe_file_creation COMMAND kmiller_safe_file_creation)
  set_tests_properties(kmiller_safe_file_creation PROPERTIES TIMEOUT 15)
  add_executable(kmiller_bounded_image_loader
    tests/bounded_image_loader/regression.cpp
    src/BoundedImageLoader.cpp
    src/BoundedImageLoader.h)
  target_include_directories(kmiller_bounded_image_loader PRIVATE src)
  target_link_libraries(kmiller_bounded_image_loader PRIVATE Qt6::Core Qt6::Gui)
  add_test(NAME kmiller_bounded_image_loader COMMAND kmiller_bounded_image_loader)
  set_tests_properties(kmiller_bounded_image_loader PROPERTIES TIMEOUT 15)
  add_executable(kmiller_miller_columns
    tests/miller_columns/regression.cpp
    src/MillerView.cpp
    src/MillerView.h
    src/FileOpsService.cpp
    src/FileOpsService.h
    src/LocalFilePolicy.cpp
    src/LocalFilePolicy.h
    src/SymlinkItemDelegate.cpp
    src/SymlinkItemDelegate.h)
  target_include_directories(kmiller_miller_columns PRIVATE src)
  target_link_libraries(kmiller_miller_columns PRIVATE Qt6::Widgets KF6::KIOCore KF6::KIOWidgets KF6::WidgetsAddons)
  add_test(NAME kmiller_miller_columns COMMAND ${CMAKE_COMMAND} -E env
    QT_QPA_PLATFORM=offscreen $<TARGET_FILE:kmiller_miller_columns>)
  set_tests_properties(kmiller_miller_columns PROPERTIES TIMEOUT 30)
  add_executable(kmiller_quicklook_preview
    tests/quicklook_preview/regression.cpp
    src/BoundedPdfRenderer.cpp
    src/BoundedPdfRenderer.h
    src/QuickLookHighlighter.cpp
    src/QuickLookHighlighter.h
    src/ArchiveService.cpp
    src/ArchiveService.h)
  target_include_directories(kmiller_quicklook_preview PRIVATE src)
  target_link_libraries(kmiller_quicklook_preview PRIVATE Qt6::Widgets Qt6::Concurrent KF6::Archive PkgConfig::PopplerQt6)
  add_test(NAME kmiller_quicklook_preview COMMAND ${CMAKE_COMMAND} -E env
    QT_QPA_PLATFORM=offscreen $<TARGET_FILE:kmiller_quicklook_preview>)
  set_tests_properties(kmiller_quicklook_preview PROPERTIES TIMEOUT 30)
  add_executable(kmiller_ui_polish
    tests/ui_polish/regression.cpp
    src/PropertiesDialog.cpp
    src/PropertiesDialog.h
    src/FileOpsService.cpp
    src/FileOpsService.h
    data/kmiller.qrc)
  target_include_directories(kmiller_ui_polish PRIVATE src)
  target_link_libraries(kmiller_ui_polish PRIVATE Qt6::Widgets Qt6::Concurrent KF6::KIOCore KF6::KIOWidgets KF6::WidgetsAddons)
  add_test(NAME kmiller_ui_polish COMMAND ${CMAKE_COMMAND} -E env
    QT_QPA_PLATFORM=offscreen $<TARGET_FILE:kmiller_ui_polish>)
  set_tests_properties(kmiller_ui_polish PROPERTIES TIMEOUT 30)
  add_executable(kmiller_daily_driver_extras
    tests/daily_driver_extras/regression.cpp
    src/BatchRenamePlanner.cpp
    src/BatchRenamePlanner.h
    src/BatchRenameDialog.cpp
    src/BatchRenameDialog.h
    src/SafeFileCreator.cpp
    src/SafeFileCreator.h)
  target_include_directories(kmiller_daily_driver_extras PRIVATE src)
  target_link_libraries(kmiller_daily_driver_extras PRIVATE Qt6::Widgets)
  add_test(NAME kmiller_daily_driver_extras COMMAND ${CMAKE_COMMAND} -E env
    QT_QPA_PLATFORM=offscreen $<TARGET_FILE:kmiller_daily_driver_extras>)
  set_tests_properties(kmiller_daily_driver_extras PROPERTIES TIMEOUT 30)
  add_executable(kmiller_remote_and_links
    tests/remote_and_links/regression.cpp
    src/LocalFilePolicy.cpp
    src/LocalFilePolicy.h
    src/PaneContextMenuPolicy.cpp
    src/PaneContextMenuPolicy.h
    src/SymlinkItemDelegate.cpp
    src/SymlinkItemDelegate.h)
  target_include_directories(kmiller_remote_and_links PRIVATE src)
  target_link_libraries(kmiller_remote_and_links PRIVATE Qt6::Widgets)
  add_test(NAME kmiller_remote_and_links COMMAND ${CMAKE_COMMAND} -E env
    QT_QPA_PLATFORM=offscreen $<TARGET_FILE:kmiller_remote_and_links>)
  set_tests_properties(kmiller_remote_and_links PROPERTIES TIMEOUT 30)
  foreach(_release 5.25.5 5.25.5-rc2 v5.25.5-rc2 5.25.5-8-ge4f2520-dirty)
    string(REGEX REPLACE "^v" "" _expected "${_release}")
    add_test(NAME "kmiller_version_${_release}" COMMAND ${CMAKE_COMMAND}
      "-DVERSION_MODULE=${CMAKE_SOURCE_DIR}/cmake/KMillerVersion.cmake"
      "-DKMILLER_VERSION=${_release}" -DEXPECT_NUMERIC=5.25.5
      "-DEXPECT_RELEASE=${_expected}"
      -P "${CMAKE_SOURCE_DIR}/tests/smoke/version_identity.cmake")
  endforeach()
  add_test(NAME kmiller_version_invalid COMMAND ${CMAKE_COMMAND}
    "-DVERSION_MODULE=${CMAKE_SOURCE_DIR}/cmake/KMillerVersion.cmake"
    -DKMILLER_VERSION=5.25.5/invalid
    -P "${CMAKE_SOURCE_DIR}/tests/smoke/version_identity.cmake")
  set_tests_properties(kmiller_version_invalid PROPERTIES WILL_FAIL TRUE)
  if(KMILLER_ENABLE_QA)
    add_test(NAME kmiller_worker_policy_default COMMAND ${CMAKE_COMMAND} -E env
      --unset=KIO_ENABLE_WORKER_THREADS QT_QPA_PLATFORM=offscreen
      $<TARGET_FILE:kmiller> --qa-worker-policy)
    set_tests_properties(kmiller_worker_policy_default PROPERTIES
      PASS_REGULAR_EXPRESSION "KIO_ENABLE_WORKER_THREADS=0" TIMEOUT 15)
    foreach(worker_value IN ITEMS 0 1)
      add_test(NAME kmiller_worker_policy_override_${worker_value} COMMAND ${CMAKE_COMMAND} -E env
        KIO_ENABLE_WORKER_THREADS=${worker_value} QT_QPA_PLATFORM=offscreen
        $<TARGET_FILE:kmiller> --qa-worker-policy)
      set_tests_properties(kmiller_worker_policy_override_${worker_value} PROPERTIES
        PASS_REGULAR_EXPRESSION "KIO_ENABLE_WORKER_THREADS=${worker_value}" TIMEOUT 15)
    endforeach()
  endif()
  add_test(
    NAME kmiller_linkage_smoke
    COMMAND ${CMAKE_SOURCE_DIR}/tests/smoke/ldd_no_missing.sh $<TARGET_FILE:kmiller>
  )
endif()

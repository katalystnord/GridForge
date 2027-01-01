cmake_minimum_required(VERSION 3.21)
# Named GridForge by David, 2026-11-15 (working name FluidStress). It is
# said once here and once in src/core/ApplicationInfo.cpp.
project(GridForge VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # for editors (clangd); not used by the build

set(CMAKE_AUTOMOC ON)

# Address and undefined-behaviour sanitizers, in their own build directory
# (tools/sanitize.sh): the instrumentation changes the object code.
option(GF_SANITIZE "Build with address and undefined-behaviour sanitizers" OFF)
if(GF_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all
                        -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()

# Qt: only LGPL modules. Qt Charts, Qt Graphs, Qt Quick 3D and Qt Data
# Visualization are GPL-3.0 only and would force the project's licence.
find_package(Qt6 REQUIRED COMPONENTS Core Widgets OpenGLWidgets Concurrent Svg Test)

# Ubuntu's VTK re-exports system libraries through its imported targets but
# leaves the consumer to locate them (learned in SurView and TenSense). MPI's
# C target needs LANGUAGES C above.
find_package(MPI QUIET)
find_package(jsoncpp QUIET)
# Ubuntu's VTK reads and writes through the OpenMPI build of HDF5; without
# this, VTK::hdf5 found the serial one, and the process carried both: our
# own HDF5 calls (core/Hdf5) then never saw the files VTK's reader had
# open (2026-12-13). One HDF5 in the process, VTK's.
if(MPI_FOUND)
    set(HDF5_PREFER_PARALLEL ON)
    # A build folder configured before keeps the serial one in its cache:
    # forgotten, so it is found again (the sanitized build, 2026-12-13).
    if(HDF5_C_LIBRARY_hdf5 MATCHES "/serial/")
        get_cmake_property(cached CACHE_VARIABLES)
        foreach(variable IN LISTS cached)
            if(variable MATCHES "^HDF5_")
                unset(${variable} CACHE)
            endif()
        endforeach()
    endif()
endif()

find_package(VTK REQUIRED COMPONENTS
    CommonCore
    CommonDataModel
    CommonExecutionModel      # the time series as a pipeline source, for the VTKHDF writer
    IOXML                     # .vtu/.pvd out, for ParaView and PyVista
    IOHDF                     # .vtkhdf out: one file, every time point, sets as blocks
    IOGeometry                # tests only: VTK's own OpenFOAM reader, to read back what we write
    FiltersGeometry           # the mesh's surface for the view
    FiltersSources            # arrows and cones for supports and loads
    FiltersGeneral            # their placing (transform filter)
    FiltersCore               # all of them in one (append)
    CommonTransforms
    RenderingAnnotation       # the legend (scalar bar)
    RenderingCore
    RenderingOpenGL2
    InteractionStyle
    GUISupportQt              # QVTKOpenGLNativeWidget
)

# Netgen (LGPL-2.1), GridForge's meshing engine: built from our fork in
# third_party/netgen at the commit the submodule pins, by
# tools/build-netgen.sh, into build-netgen/install. OpenCASCADE (LGPL-2.1
# with its header exception) comes with it: Netgen reads STEP through it.
set(GF_NETGEN_PREFIX "${CMAKE_SOURCE_DIR}/build-netgen/install" CACHE PATH
    "Where tools/build-netgen.sh (or the .deb's build) installed Netgen")
find_package(Netgen CONFIG REQUIRED
    PATHS ${GF_NETGEN_PREFIX} NO_DEFAULT_PATH)
if(NOT NETGEN_USE_OCC)
    message(FATAL_ERROR "Netgen was built without OpenCASCADE; run tools/build-netgen.sh -f")
endif()
# The commit built, for the provenance; configure runs again when it changes.
set(GF_NETGEN_STAMP ${GF_NETGEN_PREFIX}/.gridforge-netgen-commit)
file(STRINGS ${GF_NETGEN_STAMP} GF_NETGEN_COMMIT LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${GF_NETGEN_STAMP})

# yaml-cpp (MIT, Ubuntu's libyaml-cpp-dev): FreeCAD's material cards are
# YAML. What a card means is read by GridForge (core/MaterialCard).
find_package(yaml-cpp REQUIRED)

# Installed as the AppImage lays it out (tools/appimage): the programs in
# bin, each shipped toolkit in lib/gridforge/toolkits/<id> with its
# adapter (found there first: core::shippedToolkitFolders), and ccx beside
# the CalculiX adapter when GF_BUNDLE_CCX names the folder tools/build-ccx.sh
# installed it into (David, 2026-11-18: the AppImage bundles ccx).
set(GF_BUNDLE_CCX "" CACHE PATH "A ccx to ship with the CalculiX toolkit (tools/build-ccx.sh's build-ccx/install)")
set(GF_BUNDLE_OPENCFS "" CACHE PATH "An openCFS to ship with its toolkit (tools/build-opencfs.sh's build-opencfs/install)")
set(GF_BUNDLE_FEBIO "" CACHE PATH "An FEBio to ship with its toolkit (tools/build-febio.sh's build-febio/install)")
install(FILES LICENSE NOTICE README.md DESTINATION share/doc/gridforge)
# The third-party parts' license texts, each kept once (NOTICE lists the
# parts, their copyright lines and which text is theirs), on every platform.
install(DIRECTORY licenses/ DESTINATION share/doc/gridforge/licenses)
install(FILES packaging/gridforge.desktop DESTINATION share/applications)
install(FILES packaging/gridforge.svg DESTINATION share/icons/hicolor/scalable/apps)
install(FILES packaging/man/GridForge.1 packaging/man/gf-study.1 DESTINATION share/man/man1)
install(FILES toolkits/calculix/toolkit.json DESTINATION lib/gridforge/toolkits/calculix)
install(FILES toolkits/gmsh/toolkit.json DESTINATION lib/gridforge/toolkits/gmsh)
install(FILES toolkits/openfoam/toolkit.json DESTINATION lib/gridforge/toolkits/openfoam)
install(FILES toolkits/opencfs/toolkit.json DESTINATION lib/gridforge/toolkits/opencfs)
install(FILES toolkits/febio/toolkit.json DESTINATION lib/gridforge/toolkits/febio)
# What a toolkit written in Python imports (core::pythonLibraryFolder).
install(DIRECTORY python/gridforge DESTINATION lib/gridforge/python FILES_MATCHING PATTERN "*.py" PATTERN "__pycache__" EXCLUDE)
# The built-in material library (resources/materials/freecad/README.md),
# found there first (core::shippedMaterialFolders), else in the sources.
install(DIRECTORY resources/materials/freecad DESTINATION share/gridforge/materials)
# The worked examples (core::shippedExamplesFolder), without what was solved in
# them here. crm661-tension fetches its measurements: for the sources only.
install(DIRECTORY examples/ DESTINATION share/gridforge/examples
        PATTERN "crm661-tension" EXCLUDE PATTERN "steps" EXCLUDE PATTERN "job" EXCLUDE PATTERN "job-*" EXCLUDE
        PATTERN "__pycache__" EXCLUDE PATTERN ".gitignore" EXCLUDE)
if(GF_BUNDLE_FEBIO)
    install(PROGRAMS ${GF_BUNDLE_FEBIO}/bin/febio4 DESTINATION lib/gridforge/toolkits/febio)
    install(DIRECTORY ${GF_BUNDLE_FEBIO}/lib DESTINATION lib/gridforge/toolkits/febio)
    install(DIRECTORY ${GF_BUNDLE_FEBIO}/share/doc/febio DESTINATION share/doc)
endif()
if(GF_BUNDLE_OPENCFS)
    install(PROGRAMS ${GF_BUNDLE_OPENCFS}/bin/cfs DESTINATION lib/gridforge/toolkits/opencfs)
    install(DIRECTORY ${GF_BUNDLE_OPENCFS}/share/xml DESTINATION lib/gridforge/toolkits/opencfs PATTERN "CMakeLists.txt" EXCLUDE)
    install(DIRECTORY ${GF_BUNDLE_OPENCFS}/share/doc/opencfs DESTINATION share/doc)
endif()
if(GF_BUNDLE_CCX)
    install(PROGRAMS ${GF_BUNDLE_CCX}/bin/ccx${CMAKE_EXECUTABLE_SUFFIX} DESTINATION lib/gridforge/toolkits/calculix)
    install(DIRECTORY ${GF_BUNDLE_CCX}/share/doc/ccx DESTINATION share/doc)
    # Windows: the MinGW DLLs tools/build-ccx.sh put beside ccx.exe, where
    # Windows looks for them first (docs/windows-installer.md, step 1).
    if(WIN32)
        file(GLOB gf_ccx_dlls ${GF_BUNDLE_CCX}/bin/*.dll)
        if(NOT gf_ccx_dlls)
            message(FATAL_ERROR "GF_BUNDLE_CCX: no DLLs beside ${GF_BUNDLE_CCX}/bin/ccx.exe")
        endif()
        install(FILES ${gf_ccx_dlls} DESTINATION lib/gridforge/toolkits/calculix)
    endif()
endif()

# Windows: the install tree runs on its own (docs/windows-installer.md,
# step 2). Every DLL the programs use, found by following their imports
# in GF_RUNTIME_DIRS (conda's Library/bin and Netgen's bin on the ports
# runner), goes into bin, beside GridForge.exe. The toolkits' adapters
# find them there too: GridForge and gf-study put their own folder first
# on PATH before starting one. Qt's plugins go into bin's plugin folders,
# where Qt looks beside the program: the Windows platform, and the SVG
# icon engine and image format (the icons are SVG). The MSVC runtime from
# Visual Studio itself (InstallRequiredSystemLibraries).
option(GF_INSTALL_RUNTIME "Windows and macOS: install every library and Qt plugin the programs need" OFF)
set(GF_RUNTIME_DIRS "" CACHE STRING "Windows: folders the programs' DLLs are found in, for GF_INSTALL_RUNTIME")
if(WIN32 AND GF_INSTALL_RUNTIME)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_package(Qt6 REQUIRED COMPONENTS Gui Svg)
    foreach(plugin QWindowsIntegrationPlugin QSvgIconPlugin QSvgPlugin)
        if(NOT TARGET Qt6::${plugin})
            message(FATAL_ERROR "GF_INSTALL_RUNTIME: Qt's ${plugin} is not found")
        endif()
    endforeach()
    install(IMPORTED_RUNTIME_ARTIFACTS Qt6::QWindowsIntegrationPlugin
            RUNTIME_DEPENDENCY_SET gf_runtime LIBRARY DESTINATION bin/platforms)
    install(IMPORTED_RUNTIME_ARTIFACTS Qt6::QSvgIconPlugin
            RUNTIME_DEPENDENCY_SET gf_runtime LIBRARY DESTINATION bin/iconengines)
    install(IMPORTED_RUNTIME_ARTIFACTS Qt6::QSvgPlugin
            RUNTIME_DEPENDENCY_SET gf_runtime LIBRARY DESTINATION bin/imageformats)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION bin)
    include(InstallRequiredSystemLibraries)
endif()

# macOS: GridForge.app (docs/macos-installer.md, step 2), installed with
# the prefix GridForge.app/Contents. The programs in MacOS, every dylib
# they load in Frameworks (src/CMakeLists.txt), Qt's cocoa platform and
# SVG plugins in PlugIns, where qt.conf in Resources tells Qt to look,
# and the rest in lib and share as on Linux. tools/macos/fix-bundle.py,
# run after every other rule (below), then makes each file load only the
# app's own libraries and signs it ad hoc.
if(APPLE AND GF_INSTALL_RUNTIME)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_package(Qt6 REQUIRED COMPONENTS Gui Svg)
    foreach(plugin QCocoaIntegrationPlugin QSvgIconPlugin QSvgPlugin)
        if(NOT TARGET Qt6::${plugin})
            message(FATAL_ERROR "GF_INSTALL_RUNTIME: Qt's ${plugin} is not found")
        endif()
    endforeach()
    install(IMPORTED_RUNTIME_ARTIFACTS Qt6::QCocoaIntegrationPlugin
            RUNTIME_DEPENDENCY_SET gf_runtime LIBRARY DESTINATION PlugIns/platforms)
    install(IMPORTED_RUNTIME_ARTIFACTS Qt6::QSvgIconPlugin
            RUNTIME_DEPENDENCY_SET gf_runtime LIBRARY DESTINATION PlugIns/iconengines)
    install(IMPORTED_RUNTIME_ARTIFACTS Qt6::QSvgPlugin
            RUNTIME_DEPENDENCY_SET gf_runtime LIBRARY DESTINATION PlugIns/imageformats)
    install(FILES resources/macos/qt.conf DESTINATION Resources)
    # The app's icon, made from packaging/gridforge.svg (tools/make-icons.py)
    install(FILES resources/macos/GridForge.icns DESTINATION Resources)
    # Unless the build names one: 11.0, the first macOS on Apple silicon
    set(GF_MACOS_MINIMUM "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if(NOT GF_MACOS_MINIMUM)
        set(GF_MACOS_MINIMUM "11.0")
    endif()
    configure_file(resources/macos/Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/Info.plist DESTINATION .)
endif()

# Installed programs keep the paths they were linked with (Netgen's
# build-netgen/install/lib among them), so they run where installed and the
# AppImage's packager finds every library; it rewrites them for the AppImage.
# A default only: the .deb turns it off (packaging/debian/rules), and a
# plain set() would override that.
if(NOT DEFINED CMAKE_INSTALL_RPATH_USE_LINK_PATH)
    set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
endif()

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)

# Windows and macOS: once every library is installed (src's rules come
# first, CMP0082), each must be named by a part in NOTICE
# (tools/check-notice.py). On macOS the app is made to load only its own
# libraries and signed ad hoc first (tools/macos/fix-bundle.py).
if(APPLE AND GF_INSTALL_RUNTIME)
    install(CODE "
        execute_process(COMMAND \"${Python3_EXECUTABLE}\" \"${PROJECT_SOURCE_DIR}/tools/macos/fix-bundle.py\"
                                \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/..\"
                        RESULT_VARIABLE gf_bundle)
        if(gf_bundle)
            message(FATAL_ERROR \"GridForge.app loads a library it does not carry, or did not sign\")
        endif()")
endif()
if((WIN32 OR APPLE) AND GF_INSTALL_RUNTIME)
    install(CODE "
        execute_process(COMMAND \"${Python3_EXECUTABLE}\" \"${PROJECT_SOURCE_DIR}/tools/check-notice.py\"
                                \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}\" \"${PROJECT_SOURCE_DIR}/NOTICE\"
                        RESULT_VARIABLE gf_notice)
        if(gf_notice)
            message(FATAL_ERROR \"A library in the install is named by no part in NOTICE\")
        endif()")
endif()

# Windows: the installer (NSIS, as FreeCAD's) and a .zip of the same
# files, by CPack (`cpack -G "NSIS;ZIP"` in the build folder), set as
# ParaView's superbuild sets its NSIS (projects/win32/paraview.bundle.cmake).
# Unsigned (David, 2026-12-14). makensis comes from conda-forge, as
# FreeCAD's release takes it; CPACK_NSIS_EXECUTABLE names it if not on PATH.
# CPack's own script with one change, from cmake/nsis/NSIS.template.in:
# it installs for all users or for the user alone, as FreeCAD's asks
# (NSIS's MultiUser.nsh; /AllUsers or /CurrentUser when silent), in
# Program Files or the user's own Programs folder.
if(WIN32 AND GF_INSTALL_RUNTIME)
    list(PREPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake/nsis")
    set(CPACK_PACKAGE_NAME "GridForge")
    set(CPACK_PACKAGE_VENDOR "Katalyst Nord")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Meshing and simulation workbench, between CAD and visualization")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "GridForge ${PROJECT_VERSION}")
    set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "GridForge ${PROJECT_VERSION}")
    set(CPACK_PACKAGE_FILE_NAME "GridForge-${PROJECT_VERSION}-Windows-x86_64")
    set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
    set(CPACK_GENERATOR "NSIS;ZIP")
    set(CPACK_NSIS_DISPLAY_NAME "GridForge ${PROJECT_VERSION}")
    set(CPACK_NSIS_PACKAGE_NAME "GridForge ${PROJECT_VERSION}")
    set(CPACK_NSIS_COMPRESSOR "/SOLID lzma")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_MANIFEST_DPI_AWARE ON)
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY "bin")
    set(CPACK_NSIS_MENU_LINKS "bin/GridForge.exe" "GridForge ${PROJECT_VERSION}")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "GridForge.exe")
    # GridForge's icon on the installer and the uninstaller, and in
    # installed programs (the program's own, src/CMakeLists.txt)
    set(CPACK_NSIS_MUI_ICON "${PROJECT_SOURCE_DIR}/resources/windows/gridforge.ico")
    set(CPACK_NSIS_MUI_UNIICON "${PROJECT_SOURCE_DIR}/resources/windows/gridforge.ico")
    # Four backslashes: CPack writes the value into its own config, read again.
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\GridForge.exe")
    set(CPACK_NSIS_URL_INFO_ABOUT "https://github.com/katalystnord/GridForge")
    include(CPack)
endif()

# macOS: the disk image (docs/macos-installer.md, step 3), by CPack's
# DragNDrop generator, as ParaView's superbuild makes its own
# (`cpack -G DragNDrop` in the build folder): GridForge.app at the top of
# the image, beside a link to Applications. No license agreement on
# mounting (CPACK_DMG_SLA_USE_RESOURCE_FILE_LICENSE stays off): LICENSE
# and NOTICE are in the app. Unsigned (David, 2026-12-14). Its window as
# ParaView's: a background (tools/make-icons.py) and the two icons placed
# by Finder, run by resources/macos/dmg-setup.scpt.
if(APPLE AND GF_INSTALL_RUNTIME)
    set(CPACK_PACKAGE_NAME "GridForge")
    set(CPACK_PACKAGE_VENDOR "Katalyst Nord")
    set(CPACK_PACKAGE_FILE_NAME "GridForge-${PROJECT_VERSION}-macOS-${CMAKE_SYSTEM_PROCESSOR}")
    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/GridForge.app/Contents")
    set(CPACK_DMG_VOLUME_NAME "GridForge ${PROJECT_VERSION}")
    set(CPACK_DMG_BACKGROUND_IMAGE "${PROJECT_SOURCE_DIR}/resources/macos/dmg-background.tiff")
    set(CPACK_DMG_DS_STORE_SETUP_SCRIPT "${PROJECT_SOURCE_DIR}/resources/macos/dmg-setup.scpt")
    include(CPack)
endif()

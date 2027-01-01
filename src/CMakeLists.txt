# --- gf_core: the solver-neutral model, headless ----------------------------
# Geometry references, mesh, named sets, materials, steps, jobs. Qt Core and
# VTK's data model only: no widgets, so the command line and every test use
# it without a display. Solver back ends (CalculiX first) arrive as their own
# targets when their first function is written, not before (engineering
# principle 7: no empty targets).
add_library(gf_core STATIC
    core/ApplicationInfo.cpp
    core/Toolkit.cpp
    core/ToolkitTrust.cpp
    core/Signals.cpp
    core/ProcessTree.cpp
    core/FileWrite.cpp
    core/Stress.cpp
    core/ResultsSeries.cpp
    core/Setup.cpp
    core/MaterialCard.cpp
    core/PlasticCurve.cpp
    core/FoamFit.cpp
    core/Examples.cpp
    core/MaterialLibrary.cpp
    core/MaterialImport.cpp
    core/MaterialSave.cpp
    core/MaterialSearch.cpp
    core/MaterialChoice.cpp
    core/Job.cpp
    core/Study.cpp
    core/StudyHistory.cpp
    core/StudyRun.cpp
    core/StudyOutline.cpp
    core/StudyEdit.cpp
    core/Direction.cpp
    core/Ceramic.cpp
    core/Orientation.cpp
    core/Mapped.cpp
    core/FaceSignature.cpp
    core/LoadChoice.cpp
    core/JobRunner.cpp
    core/MeshRun.cpp
    core/Convergence.cpp
    core/Sweep.cpp
    core/DrawnPart.cpp
    core/ReducedModel.cpp
    core/Refine.cpp
    core/QuickLook.cpp
    core/FlowStart.cpp
    core/TestCurve.cpp
    core/FieldCompare.cpp
    core/TimeTable.cpp
    core/StudyLengths.cpp
    core/Hdf5.cpp
    core/SideFaces.cpp
    core/ToolkitInstall.cpp
)
target_include_directories(gf_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gf_core PUBLIC Qt6::Core VTK::CommonCore VTK::CommonDataModel
    VTK::CommonExecutionModel VTK::IOXML VTK::IOHDF PRIVATE yaml-cpp::yaml-cpp
    VTK::hdf5 $<$<PLATFORM_ID:Windows>:shell32>)  # the HDF5 VTK's writer uses, to clear its objects' times (core/Hdf5)

# The build stamp (git describe) is taken at every build, not at configure
# time: the files GridForge writes carry it as provenance.
set(GF_BUILD_STAMP ${CMAKE_CURRENT_BINARY_DIR}/BuildStamp.cpp)
add_custom_target(gf_build_stamp
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${GF_BUILD_STAMP}
            -P ${CMAKE_SOURCE_DIR}/tools/build-stamp.cmake
    BYPRODUCTS ${GF_BUILD_STAMP}
    COMMENT "Build stamp")
target_sources(gf_core PRIVATE ${GF_BUILD_STAMP})
add_dependencies(gf_core gf_build_stamp)
target_compile_definitions(gf_core PRIVATE GF_VERSION="${PROJECT_VERSION}" GF_BUILT_PYTHON="${CMAKE_SOURCE_DIR}/python")

# Guard: the core never reaches for widgets or rendering.
get_target_property(gf_core_links gf_core LINK_LIBRARIES)
foreach(lib IN LISTS gf_core_links)
    if(lib MATCHES "^(Qt6::(Widgets|Gui|OpenGLWidgets)|VTK::(Rendering|GUISupport|Interaction))")
        message(FATAL_ERROR "gf_core must stay headless (found ${lib}). See CLAUDE.md.")
    endif()
endforeach()

# --- gf_calculix: the CalculiX back end, headless ------------------------------
# Reads what ccx writes (.frd first) and hands it to the core as grids. ccx
# itself is GPL-2.0-only and is run, never linked: nothing here comes from
# its source.
add_library(gf_calculix STATIC
    calculix/FrdReader.cpp
    calculix/FrdToVtk.cpp
    calculix/Limits.cpp calculix/Limits.h
    calculix/MaterialAxes.cpp
    calculix/LayerStress.cpp
    calculix/BoltCut.cpp
    calculix/FrequencyResponse.cpp
    calculix/Impact.cpp
    calculix/HeatFlow.cpp
    calculix/InpSets.cpp
    calculix/InpWriter.cpp
    calculix/DeckWriter.cpp
    calculix/JobProgress.cpp
    calculix/ViewFactors.cpp
)
target_include_directories(gf_calculix PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gf_calculix PUBLIC gf_core)

# --- gf_gmsh: Gmsh's meshes, headless ------------------------------------------
# Reads what Gmsh writes (.msh 4.1) and hands it to the core as a grid with
# its physical groups as sets. Gmsh is GPL-2.0-or-later and is run, never
# linked: nothing here comes from its source.
add_library(gf_gmsh STATIC
    gmsh/GmshJob.cpp
    gmsh/MshReader.cpp
    gmsh/MshToVtk.cpp
)
target_include_directories(gf_gmsh PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gf_gmsh PUBLIC gf_core)

# --- gf_openfoam: the OpenFOAM(R) back end's files, headless -------------------
# Written from OpenFOAM's user guide (the polyMesh format); OpenFOAM itself is
# GPL-3.0-or-later and is run, never linked: nothing here comes from it.
add_library(gf_openfoam STATIC
    openfoam/DualResults.cpp
    openfoam/FieldFile.cpp
    openfoam/PolyMeshWriter.cpp
    openfoam/SolidCase.cpp
    openfoam/FlowCase.cpp
    openfoam/InletProfile.cpp
    openfoam/Install.cpp
)
target_include_directories(gf_openfoam PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gf_openfoam PUBLIC gf_core)

# --- gf_mesh: GridForge's mesher, headless -------------------------------------
# Geometry in, a mesh out, the same every time. Netgen fills the volume
# (linked: LGPL-2.1, from our fork); what GridForge adds around it is here.
add_library(gf_mesh STATIC
    mesh/Boundary.cpp
    mesh/Dual.cpp
    mesh/FluidInside.cpp
    mesh/Layers.cpp
    mesh/Mesher.cpp
    mesh/Quality.cpp
    mesh/ResultsSizes.cpp
    mesh/Groups.cpp
    mesh/GroupsFile.cpp
    mesh/Surface.cpp
    mesh/ThinFilm.cpp
)
target_include_directories(gf_mesh PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(gf_mesh SYSTEM PRIVATE ${NETGEN_OCC_INCLUDE_DIR})
target_link_libraries(gf_mesh PUBLIC gf_core PRIVATE nglib ngcore ${NETGEN_OCC_LIBRARIES})
# Netgen names OpenCASCADE's libraries bare (TKBO, ...) beside the folder
# they are in; MSVC's linker looks only where it is told (2026-12-13).
target_link_directories(gf_mesh PUBLIC ${NETGEN_OCC_LIBRARY_DIR})
target_compile_definitions(gf_mesh PRIVATE OCCGEOMETRY  # Netgen's OCC interface
    GF_NETGEN_VERSION="${NETGEN_VERSION}"
    GF_NETGEN_COMMIT="${GF_NETGEN_COMMIT}")

# --- gf_opencfs: the openCFS back end's files, headless -------------------------
# openCFS is MIT and is run, never linked: its input and its HDF5 results are
# files, written and read here. gf_mesh says which face each outside side is on.
add_library(gf_opencfs STATIC opencfs/Tetrahedra.cpp opencfs/ElectricCase.cpp opencfs/AcousticCase.cpp opencfs/MagneticCase.cpp opencfs/PiezoCase.cpp)
target_include_directories(gf_opencfs PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gf_opencfs PUBLIC gf_core PRIVATE gf_mesh VTK::hdf5)

# --- gf_febio: the FEBio back end's files, headless -----------------------------
# FEBio is MIT and is run, never linked: its input and its plot file are written
# and read here. gf_calculix has the sums that share a load among the nodes.
add_library(gf_febio STATIC febio/Model.cpp febio/PlotFile.cpp febio/Results.cpp)
target_include_directories(gf_febio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gf_febio PUBLIC gf_core PRIVATE gf_calculix)

# --- gf_gui: the window -------------------------------------------------------
add_library(gf_gui STATIC
    gui/MainWindow.cpp
    gui/LoadForm.cpp
    gui/GravityForm.cpp
    gui/SpinForm.cpp
    gui/FlowForm.cpp
    gui/PotentialForm.cpp
    gui/OrientationForm.cpp
    gui/LimitsForm.cpp
    gui/SwellingForm.cpp
    gui/FilmForm.cpp
    gui/MappedForm.cpp
    gui/MappedLook.cpp
    gui/Picture.cpp
    gui/KeptPicture.cpp
    gui/Film.cpp
    gui/PictureForm.cpp
    gui/Graph.cpp
    gui/CurvePlot.cpp
    gui/TimePlot.cpp
    gui/SweepPanel.cpp
    gui/PredictPanel.cpp
    gui/CameraFit.cpp
    gui/PlasticCurveView.cpp
    gui/ShareView.cpp
    gui/ValueTableForm.cpp
    gui/MetricPlot.cpp
    gui/ColorMap.cpp
    gui/Legend.cpp
    gui/ResultsView.cpp
    gui/GroupForm.cpp
    gui/ContactForm.cpp
    gui/MaterialWindow.cpp
    gui/CompareForm.cpp
    gui/StepForms.cpp
    gui/StudyProcess.cpp
    gui/Markers.cpp
    gui/ResultsFile.cpp
    gui/NextStep.cpp
    gui/Style.cpp
    gui/Tone.cpp
    ${CMAKE_SOURCE_DIR}/resources/icons/icons.qrc
)
set_target_properties(gf_gui PROPERTIES AUTORCC ON)
target_link_libraries(gf_gui PUBLIC gf_core gf_mesh Qt6::Widgets Qt6::OpenGLWidgets Qt6::Concurrent Qt6::Svg
    VTK::FiltersGeometry VTK::FiltersSources VTK::FiltersGeneral VTK::FiltersCore VTK::CommonTransforms
    VTK::RenderingAnnotation VTK::RenderingCore VTK::RenderingOpenGL2 VTK::InteractionStyle VTK::GUISupportQt
    PRIVATE VTK::hdf5)
vtk_module_autoinit(TARGETS gf_gui MODULES ${VTK_LIBRARIES})
target_compile_definitions(gf_gui PRIVATE GF_SHIPPED_TOOLKITS="${CMAKE_SOURCE_DIR}/toolkits"
    GF_SHIPPED_MATERIALS="${CMAKE_SOURCE_DIR}/resources/materials"
    GF_SHIPPED_EXAMPLES="${CMAKE_SOURCE_DIR}/examples"
    GF_BUILT_STUDY="$<TARGET_FILE:gf-study>")
# The window meshes by running gf-study (core/MeshRun).
add_dependencies(gf_gui gf-study)
add_dependencies(gf_gui gf-calculix gf-gmsh gf-openfoam gf-opencfs gf-febio)

add_executable(GridForge gui/main.cpp)
target_link_libraries(GridForge PRIVATE gf_gui)
# Windows: GridForge's icon on the program, its shortcuts and its taskbar
# button, made from packaging/gridforge.svg (tools/make-icons.py)
if(WIN32)
    target_sources(GridForge PRIVATE ${PROJECT_SOURCE_DIR}/resources/windows/gridforge.rc)
endif()

# --- gf-calculix: the CalculiX toolkit's adapter -------------------------------
# A separate program behind the toolkit door (toolkits spec): a job folder
# in, ccx run as its own process, progress as JSON lines, results out.
add_executable(gf-calculix calculix/adapter/main.cpp)
target_link_libraries(gf-calculix PRIVATE gf_calculix)

# --- gf-gmsh: the Gmsh toolkit's adapter ---------------------------------------
# A mesh stage behind the same door: GridForge's geometry in, Gmsh run as
# its own process (GPL, never linked), the mesh named as gf_mesh names it.
add_executable(gf-gmsh gmsh/adapter/main.cpp)
target_link_libraries(gf-gmsh PRIVATE gf_gmsh)

# --- gf-openfoam: the OpenFOAM(R) toolkit's adapter -----------------------------
# A solve stage behind the same door: the mesh's polyhedral dual as a case,
# the set-up as OpenFOAM's solid solver takes it, foamRun run as its own
# process (GPL, never linked), the solution given back to the mesh's nodes.
add_executable(gf-openfoam openfoam/adapter/main.cpp)
target_link_libraries(gf-openfoam PRIVATE gf_openfoam gf_mesh)

# --- gf-opencfs: the openCFS toolkit's adapter ----------------------------------
# A solve stage behind the same door: an electric field step as openCFS's input,
# cfs run as its own process, the field and charges from its potential.
add_executable(gf-opencfs opencfs/adapter/main.cpp)
target_link_libraries(gf-opencfs PRIVATE gf_opencfs)

# --- gf-febio: the FEBio toolkit's adapter --------------------------------------
add_executable(gf-febio febio/adapter/main.cpp)
target_link_libraries(gf-febio PRIVATE gf_febio)

# --- gf-study: the same work without a window ----------------------------------
add_executable(gf-study cli/main.cpp cli/StudyRunner.cpp)
target_link_libraries(gf-study PRIVATE gf_core gf_calculix gf_gmsh gf_mesh gf_openfoam)
# The shipped toolkits' manifests, from the source tree until there is an
# install layout; their adapters (gf-calculix) sit beside gf-study.
target_compile_definitions(gf-study PRIVATE GF_SHIPPED_TOOLKITS="${CMAKE_SOURCE_DIR}/toolkits")
add_dependencies(gf-study gf-calculix gf-gmsh gf-openfoam gf-opencfs gf-febio)

# Windows: UTF-8 as each program's code page, by its manifest. Without
# it a message went out in the system's own code page (the Windows ports
# run, 2026-12-13: "OpenFOAM" and its mark as a byte no reader took), and
# so would a path with a Swedish letter in it.
if(WIN32)
    foreach(program GridForge gf-calculix gf-gmsh gf-openfoam gf-opencfs gf-febio gf-study)
        target_sources(${program} PRIVATE ${PROJECT_SOURCE_DIR}/resources/windows/utf8.manifest)
    endforeach()
endif()

# On Windows and macOS with GF_INSTALL_RUNTIME, each program's libraries
# join one set: Windows's DLLs into bin (the top CMakeLists.txt says why
# there), macOS's dylibs into the app's Frameworks. On macOS the install
# prefix is GridForge.app/Contents and the programs go in its MacOS
# folder, so the ../lib and ../share they look in stay inside the app.
set(gf_runtime_set)
set(gf_program_dir bin)
if((WIN32 OR APPLE) AND GF_INSTALL_RUNTIME)
    set(gf_runtime_set RUNTIME_DEPENDENCY_SET gf_runtime)
endif()
if(APPLE AND GF_INSTALL_RUNTIME)
    set(gf_program_dir MacOS)
endif()
install(TARGETS GridForge gf-study ${gf_runtime_set} RUNTIME DESTINATION ${gf_program_dir})
install(TARGETS gf-calculix ${gf_runtime_set} RUNTIME DESTINATION lib/gridforge/toolkits/calculix)
install(TARGETS gf-gmsh ${gf_runtime_set} RUNTIME DESTINATION lib/gridforge/toolkits/gmsh)
install(TARGETS gf-openfoam ${gf_runtime_set} RUNTIME DESTINATION lib/gridforge/toolkits/openfoam)
install(TARGETS gf-opencfs ${gf_runtime_set} RUNTIME DESTINATION lib/gridforge/toolkits/opencfs)
install(TARGETS gf-febio ${gf_runtime_set} RUNTIME DESTINATION lib/gridforge/toolkits/febio)
if(WIN32 AND GF_INSTALL_RUNTIME)
    # Windows's own DLLs stay Windows's: the API sets, and System32's.
    install(RUNTIME_DEPENDENCY_SET gf_runtime
            DESTINATION bin
            DIRECTORIES ${GF_RUNTIME_DIRS}
            PRE_EXCLUDE_REGEXES "^[Aa][Pp][Ii]-[Mm][Ss]-.*" "^[Ee][Xx][Tt]-[Mm][Ss]-.*"
            POST_EXCLUDE_REGEXES ".*[/\\\\][Ss][Yy][Ss][Tt][Ee][Mm]32[/\\\\].*")
endif()
if(APPLE AND GF_INSTALL_RUNTIME)
    # macOS's own libraries stay macOS's. The rest are found through the
    # programs' build rpaths here; tools/macos/fix-bundle.py then points
    # every file at Frameworks instead (the top CMakeLists.txt runs it).
    install(RUNTIME_DEPENDENCY_SET gf_runtime
            DESTINATION Frameworks
            PRE_EXCLUDE_REGEXES "^/usr/lib/" "^/System/"
            POST_EXCLUDE_REGEXES "^/usr/lib/" "^/System/")
endif()

# One executable per subject; walkthrough tests (later) carry their own
# private X server, so ctest is headless however it is started.
#
# NEGATIVE CHECKS, 2026-11-14, skeleton (each broken on purpose, seen red,
# restored):
#   - the application's name changed in ApplicationInfo.cpp: both version
#     tests red.
#   - a core header including <QWidget>: the build fails at gf_core itself
#     (no Widgets include path), before core_is_headless can run.
#   - Qt6::Widgets added to gf_core's link line: configure refuses ("gf_core
#     must stay headless").
#   Not yet covered: VTK rendering headers in the core are refused by the
#   configure guard only if linked; an include alone is not tested.

# The stand-in for ccx (fake_ccx.cpp), a program on every platform (it was
# a shell script, which Windows cannot start; 2026-12-14). Built as ccx
# into its own folder, named to the tests and to GridForge by GF_CCX.
add_executable(gf_fake_ccx fake_ccx.cpp)
set_target_properties(gf_fake_ccx PROPERTIES OUTPUT_NAME ccx
    RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/fake-ccx>")
set(GF_FAKE_CCX "${CMAKE_CURRENT_BINARY_DIR}/fake-ccx/ccx${CMAKE_EXECUTABLE_SUFFIX}")
add_compile_definitions(GF_FAKE_CCX="${GF_FAKE_CCX}")
# The stand-in for the Python that trains a model (fake_python.cpp).
add_executable(gf_fake_python fake_python.cpp)
# The stand-in for freecadcmd (fake_freecadcmd.cpp).
add_executable(gf_fake_freecadcmd fake_freecadcmd.cpp)
target_link_libraries(gf_fake_freecadcmd PRIVATE Qt6::Core)
# The stand-in mesher (stand_in_mesher.cpp): a test copies it in under the
# name saying what it does (crashing, slow, else done at once).
add_executable(gf_stand_in_mesher stand_in_mesher.cpp)
set_target_properties(gf_stand_in_mesher PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/stand-in>")
add_compile_definitions(
    GF_STAND_IN_MESHER="${CMAKE_CURRENT_BINARY_DIR}/stand-in/gf_stand_in_mesher${CMAKE_EXECUTABLE_SUFFIX}")

# A test whose command is a script is started by sh, not as a program:
# Windows starts no script by itself (Git's sh is on the PATH of GitHub's
# Windows runners, where a test's "sh -c" already ran).

# The version every program reports is the project's, from one place.
add_test(NAME cli_reports_its_version COMMAND gf-study --version)
set_tests_properties(cli_reports_its_version PROPERTIES
    PASS_REGULAR_EXPRESSION "^GridForge ${PROJECT_VERSION} \\(build ")
add_test(NAME gui_reports_its_version_without_a_display COMMAND GridForge --version)
set_tests_properties(gui_reports_its_version_without_a_display PROPERTIES
    PASS_REGULAR_EXPRESSION "^GridForge ${PROJECT_VERSION} \\(build "
    ENVIRONMENT "DISPLAY=;WAYLAND_DISPLAY=;QT_QPA_PLATFORM=")

# gf_core builds and links with no widget or rendering library: a source
# file that includes a Qt Widgets header fails to compile here.
add_executable(test_core_is_headless test_core_is_headless.cpp)
target_link_libraries(test_core_is_headless PRIVATE gf_core)
add_test(NAME core_is_headless COMMAND test_core_is_headless)

# Toolkits: the manifests, what each offers, broken ones refused.
add_executable(test_toolkits test_toolkits.cpp)
target_link_libraries(test_toolkits PRIVATE gf_core)
target_compile_definitions(test_toolkits PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_SHIPPED_TOOLKITS="${CMAKE_SOURCE_DIR}/toolkits")
add_test(NAME toolkits_are_read_offered_and_refused COMMAND test_toolkits)
# Toolkits written in Python (python/gridforge, examples/python-toolkits):
# run by the python3 on PATH, as GridForge takes it; skipped where that has
# no VTK 9.5.
# NEGATIVE CHECKS, 2026-12-24: red before "{python}" was known (the box and
# the refusals), and with it until job.run passed each line on at once: "the
# program it ran is stopped with it" took the program's whole minute. In
# test_toolkits "{toolkit}/../run.py" red with the rule on ".." taken out.
# gridforge.study and gridforge.surrogate, 2026-12-24, each undone in turn: a
# value set not written, 5 checks red; the model's scales left out, 2 red
# (204 MPa for 210); a part's dimension let through, 1; a model written over
# another, 1.
# A model of a part's dimensions (gridforge.morph), 2026-12-24, each undone in
# turn: a hole's rim followed the wrong way round, 3 checks red; the nodes not
# laid on the face, 2 (0.8 mm off a 4.5 mm hole); the nodes not moved with the
# dimensions, no model at all.
# A flow's model, 2026-12-24: a_flows_model_keeps_to_its_reynolds_number red
# (3 checks) while a number's uncertainty took its scale's sign.
# A flow's own values in a parameter study, 2026-12-24: test_study's flow
# checks red without the inlet's fields; test_reduced_model's card value red
# while an emptied "values" stayed in the study, and with "from card" unread.
# A mesher of the study's own, 2026-12-24: the_box_is_meshed_from_python red
# before the mesh worker looked in the study ("no mesh toolkit"); the
# walkthrough's a_studys_own_mesher_runs_only_when_allowed red with the
# window not holding it.
# Trained from the window, 2026-12-24: a_model_is_trained_from_the_window
# red before the button was there; and with the Prediction dock refusing
# every value not above 0, as it did, at "-5 is asked".
# What a derive step made, shown in its solve's place, 2026-12-24: with
# derivedResults giving none, test_study_run 4 checks red and the
# walkthrough's what_is_derived_from_a_solve_is_shown_in_its_place red;
# test_legend red while the caption said "solved by" of a derive step.
# NEGATIVE CHECK, 2026-12-24: a pipe's mesh laid over a wider one, in
# test_python_toolkits.py: its wall's nodes 6 mm off, round the pipe, while a
# face followed its edges by a smooth displacement alone.
# NEGATIVE CHECK, 2026-12-26: a stop that comes as a wait begins, taken after its whole 60 s
# without toolkit.py's _wake_until.
find_program(GF_TEST_PYTHON NAMES python3 python)
if(GF_TEST_PYTHON)
    add_test(NAME python_toolkits_solve_the_box_to_the_hand_answer
        COMMAND ${GF_TEST_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_python_toolkits.py $<TARGET_FILE:gf-study>
                ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/python-toolkits)
    set_tests_properties(python_toolkits_solve_the_box_to_the_hand_answer PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
endif()
add_executable(test_toolkit_install test_toolkit_install.cpp)
target_link_libraries(test_toolkit_install PRIVATE gf_core)
target_compile_definitions(test_toolkit_install PRIVATE GF_SHIPPED_TOOLKITS="${CMAKE_SOURCE_DIR}/toolkits")
add_test(NAME an_installer_is_opened_only_if_it_is_the_one_checked COMMAND test_toolkit_install)
# NEGATIVE CHECK, 2026-12-23: with the file's sha256 not compared,
# test_toolkit_install red (4 checks: another file opened, a broken one kept).
# NEGATIVE CHECK, 2026-11-28, the job's log and results: a_toolkits_standard_
# error_is_kept_as_its_log red before the fix (the traceback printed by the
# test program itself), results_named_outside_the_job_folder_are_not_taken
# red (both paths taken, nothing said).
# NEGATIVE CHECKS, 2026-11-14, toolkits: the 8 cases written first, all red
# against stubs (17 checks). Then each rule undone, the test run, restored:
#   features not compared: a_missing_feature_is_named red;
#   kinds not compared: the run crashes (null stage dereferenced, exit 139);
#   a second toolkit of one id appended, not replacing: the override case red;
#   no check for {job}, for the trust word or for the stage word: the
#     broken-manifest case red, each;
#   requirements ignored: the missing-programs case red;
#   the toolkit's own folder not searched for its program: the
#     missing-programs and command cases red.

# A study's set-up read from study.json and checked (study spec, section 4).
# NEGATIVE CHECK (2026-12-10): meshParameters not setting sizeFromScale:
# an_si_studys_mesh_sizes_reach_the_mesher_in_millimetres red.
add_executable(test_setup test_setup.cpp)
target_link_libraries(test_setup PRIVATE gf_core)
target_compile_definitions(test_setup PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
# NEGATIVE CHECK, 2026-12-13, a mesh step's "around": its check and its
# metres-to-millimetres written first, red (5 checks); green with them.
add_test(NAME the_setup_is_read_and_checked COMMAND test_setup)
# NEGATIVE CHECK, 2026-12-13: a nested array of one written in braces,
# QJsonArray({QJsonArray{1, 2}}), is [[1,2]] under GCC but [1,2] under
# clang, which takes it as a copy (seen with Ubuntu's clang 21; the macOS
# ports run red in test_setup, test_gmsh_job and test_mesher's map::at).
# The tests build such arrays by appending, QJsonArray() << QJsonArray{1,
# 2}: [[1,2]] under both, seen.
# Again 2026-12-24, in the walkthrough's model on Windows (MSVC): a check
# now looks for it, red on that line before it was mended.
if(GF_TEST_PYTHON)
    add_test(NAME no_list_of_one_list_is_written_in_braces
        COMMAND ${GF_TEST_PYTHON} ${PROJECT_SOURCE_DIR}/tools/check-nested-arrays.py ${PROJECT_SOURCE_DIR})
endif()
# NEGATIVE CHECK, 2026-12-10: refine's group of solids (as solidSizes, and
# in metres) red against the Setup.cpp that refused it ("is solids; a size
# is set on faces"): 12 failures; green with it.
# NEGATIVE CHECK, 2026-12-08 (review 2026-11-28, the study file's
# numbers and values): the new checks red before the fix (7: a material
# value misspelt passed over; a face, modes and throughWall of 3e9 cast
# unchecked; an order of 2.5 read as 1, of 3 accepted here); green with
# core::wholeNumber and the values' keys checked.
# NEGATIVE CHECK, 2026-11-28, names alike: names_a_solver_would_take_for_one_
# are_refused red against a stub nameKey (10 checks). gf-study deck then
# refuses a group "Face1" and materials "Steel" and "steel" by name (exit 1),
# which it wrote without a word before.

# A mesh brought to the study's lengths: an SI study's in metres.
add_executable(test_study_lengths test_study_lengths.cpp)
target_link_libraries(test_study_lengths PRIVATE gf_core)
add_test(NAME a_mesh_is_brought_to_the_studys_lengths COMMAND test_study_lengths)
# NEGATIVE CHECK, 2026-11-28, study lengths: the 3 cases and test_setup's
# an_si_studys_mesh_sizes_reach_the_mesher_in_millimetres red against a
# stub (13 checks). Then toStudyLengths made to do nothing: box-metres in
# test_mesh_to_ccx red (the mesh as ccx took it, and as written today);
# that stub's deck solved by ccx gave 209.998 Pa for 2.1e8.
# NEGATIVE CHECK, 2026-11-18, a load's direction: the case red against a
# stub; then an axis direction's sign, and its other components, not
# checked: each red.
# NEGATIVE CHECKS, 2026-11-17, set-up: the 5 cases written first, all red
# against a stub (32 checks). Then each rule broken, the test run,
# restored: a solid given two materials allowed; units defaulted when
# missing; any direction name taken; a group of faces given a material;
# y read as z; face 0 accepted: each red.

# The window's support and load form, and the study.json entry it stands
# for (study spec 4.6; docs/survey/loads-and-supports.md).
add_executable(test_load_choice test_load_choice.cpp)
target_link_libraries(test_load_choice PRIVATE gf_core)
add_test(NAME a_support_or_load_is_chosen_as_in_the_precedents COMMAND test_load_choice)
# NEGATIVE CHECKS, 2026-11-18, the load form: the 6 cases written first,
# all red against stubs. Then each rule broken, the test run, restored: a
# measured normal taken as on an axis only when exactly so; components of
# nothing written; others held not read back; every direction held not
# written as fixed: each red.

# FreeCAD material cards in a study's units (fixtures/materials).
add_executable(test_material_card test_material_card.cpp)
target_link_libraries(test_material_card PRIVATE gf_core)
target_compile_definitions(test_material_card PRIVATE
    GF_MATERIALS="${CMAKE_SOURCE_DIR}/resources/materials" GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME material_cards_are_read_in_the_studys_units COMMAND test_material_card)

# A foam's terms fitted to a compression test (docs/foams.md).
# NEGATIVE CHECKS, 2026-12-26: red with a mu below 0 let through, always three terms, the
# grid's alphas not narrowed, the widening left out, the curve still named once a term is
# changed; the walkthrough's with the curve not kept from the window. And, a foam past its
# test (test_mesh_to_ccx, and ccx_presses_a_foam_past_its_test_and_it_is_told): red with a
# turn taken for a stretch, the widening told as a pull, terms typed judged, the note
# not made.
# NEGATIVE CHECKS, 2026-12-27, each seen red: PZT-8's d31 as its source prints it, the poling's
# sense lost, the shear coupling left out along the poling, the free permittivity for the clamped.
add_executable(test_ceramic test_ceramic.cpp)
target_link_libraries(test_ceramic PRIVATE gf_core)
add_test(NAME a_piezo_ceramic_is_turned_to_its_poling COMMAND test_ceramic)
add_executable(test_foam_fit test_foam_fit.cpp)
target_link_libraries(test_foam_fit PRIVATE gf_core)
target_compile_definitions(test_foam_fit PRIVATE GF_EXAMPLES="${PROJECT_SOURCE_DIR}/examples")
add_test(NAME a_foam_is_fitted_to_its_compression_test COMMAND test_foam_fit)

# A material's plastic curve (docs/material-window.md, the plastic curve)
add_executable(test_plastic_curve test_plastic_curve.cpp)
target_link_libraries(test_plastic_curve PRIVATE gf_core)
target_compile_definitions(test_plastic_curve PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_EXAMPLES="${PROJECT_SOURCE_DIR}/examples")
add_test(NAME plastic_curves_are_read_checked_and_kept_in_the_study COMMAND test_plastic_curve)
# NEGATIVE CHECK, 2026-12-22: all 8 cases red against stubs (nothing
# read, checked, written or kept). The walkthrough's a_plastic_curve_is_
# read_pasted_checked_and_applied red three ways: no plastic section in
# Properties; Apply curve on despite a problem; no note of rows changed by
# hand.
# The material library: every card in a list of folders, inheritance,
# each value's source (fixtures/material-library; resources/materials).
add_executable(test_material_library test_material_library.cpp)
target_link_libraries(test_material_library PRIVATE gf_core)
target_compile_definitions(test_material_library PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_SHIPPED_MATERIALS="${CMAKE_SOURCE_DIR}/resources/materials")
add_test(NAME material_library_is_read_from_any_folders COMMAND test_material_library)
# Undo and Redo for a study, apart from the window.
add_executable(test_study_history test_study_history.cpp)
target_link_libraries(test_study_history PRIVATE gf_core)
target_compile_definitions(test_study_history PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_studys_changes_are_undone_and_redone COMMAND test_study_history)
# NEGATIVE CHECKS, 2026-12-26: what was undone not forgotten at the next change, and no
# end to the steps kept: red. In the window (a_deleted_load_comes_back_by_undo): a
# file changed by another program written over, and values typed and not applied
# lost: red.
# The shipped examples, listed and copied (examples/).
add_executable(test_examples test_examples.cpp)
target_link_libraries(test_examples PRIVATE gf_core)
target_compile_definitions(test_examples PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME an_example_is_copied_where_it_can_be_written COMMAND test_examples)
# NEGATIVE CHECKS, 2026-12-26: results copied along, a read-only file left so, a
# second copy over the first, the installed ones not looked for: each red.
# The material window's logic, apart from its widgets (fixtures/material-library).
add_executable(test_material_choice test_material_choice.cpp)
target_link_libraries(test_material_choice PRIVATE gf_core)
target_compile_definitions(test_material_choice PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_materials_values_needs_and_comparison_are_shown COMMAND test_material_choice)
# NEGATIVE CHECK, 2026-12-19: all 11 cases red against a stub returning
# nothing; Recent not moving a card chosen again to the front: recent_
# keeps_the_last_five_newest_first red.
# Step 5 (2026-12-20): the link cases red against stubs (keys by name,
# no path found, every link missing).
# Searching the library by words and value ranges (resources/materials).
add_executable(test_material_search test_material_search.cpp)
target_link_libraries(test_material_search PRIVATE gf_core)
target_compile_definitions(test_material_search PRIVATE
    GF_SHIPPED_MATERIALS="${CMAKE_SOURCE_DIR}/resources/materials")
add_test(NAME material_library_is_searched_by_words_and_ranges COMMAND test_material_search)
# NEGATIVE CHECKS, 2026-12-19, search: the 11 cases written first, 10 red
# against a stub (an empty answer holds Water in no range). Then spaces
# kept in the comparison ("en10025" not finding "EN 10025"): red; an upper
# bound excluded: red.
# Importing cards into the user's library (fixtures/materials, material-library).
add_executable(test_material_import test_material_import.cpp)
target_link_libraries(test_material_import PRIVATE gf_core)
target_compile_definitions(test_material_import PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME material_cards_are_imported_into_the_users_library COMMAND test_material_import)
add_executable(test_material_save test_material_save.cpp)
target_link_libraries(test_material_save PRIVATE gf_core)
target_compile_definitions(test_material_save PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_studys_material_is_kept_as_a_card_of_the_users COMMAND test_material_save)
# NEGATIVE CHECKS, 2026-12-27, a material kept as a card, each seen red: the density written in
# the study's unit; a metre study taken for millimetres; a taken name written over; the same
# card kept twice; the maker of the card it came from left out; what is left out, or the plastic
# curve's loss, not said; a card the reader refuses left there; a file name with a slash. And
# FreeCAD 26.3 read all ten values of such a card as written.
# NEGATIVE CHECKS, 2026-12-19, importing cards: the 7 cases written first,
# all red against a stub. Then an identical card copied again: red.
# NEGATIVE CHECKS, 2026-12-19, the material library: the 10 cases written
# first, 9 red against a stub (an empty library has no cards in a missing
# folder either). Then a parent's value let overwrite the card's own: red.
# The decimal comma: a_decimal_comma_is_read_as_freecad_reads_it and the
# shipped-cards case red before the rule. A card with no Models (FreeCAD's
# appearance cards): a_card_with_only_an_appearance_is_read_with_no_values
# and a_parent_with_only_an_appearance_is_found_and_adds_no_values red
# before the fix.
# NEGATIVE CHECKS, 2026-11-17, material cards: the 8 cases written first,
# red against a stub (the fill case crashed on the missing values). Then
# each rule broken, the tests run, restored: density in mm off by 1000;
# GPa taken as kPa; an unknown unit passed as is; the card overruling the
# study's own value; the LinearElastic model (TenSense's) not read: each
# red; a Poisson's ratio with a unit passed: survived at first (no card
# had one); poisson-unit.FCMat added, now red.
# NEGATIVE CHECK, 2026-12-19: a_density_written_in_the_linear_elastic_
# model_is_read, written first, red (no density read from LinearElastic).

# A study read from study.json and checked (study spec, sections 1, 2).
# NEGATIVE CHECK (2026-12-10): a mesh step sized by a solve's error; each
# of its six refusals taken out in turn (targetError alone, a link to no
# solve, no target, another mesher, no "stress error" asked, a solve on
# linear tetrahedra): a_mesh_step_sized_by_a_solves_error_is_read_and_checked
# red each time; and linear hexahedra refused too: red.
add_executable(test_study test_study.cpp)
target_link_libraries(test_study PRIVATE gf_core)
target_compile_definitions(test_study PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME a_study_is_read_and_checked COMMAND test_study)
# NEGATIVE CHECK, 2026-12-19, the material window's placing: giving_a_group_a_
# material_moves_its_solids_and_says_from_where red with the old
# material kept on the moved group; the card's value left out of the
# hint: what_can_be_edited_is_offered_with_its_value_and_unit red; an
# update from the library refused for a name taken, not numbered:
# a_materials_link_to_its_library_card_is_kept_updated_and_dropped red.
# NEGATIVE CHECK, 2026-12-08 (review 2026-11-28): a study of version 2.0,
# or of none, red (read as 1.0) before the version was read; green after.
# NEGATIVE CHECK, 2026-11-28, a study's folder: nothing_of_a_study_lies_
# outside_its_folder red before the fix (5 checks: "../../outside" and
# "a.b" as ids, an absolute and a "../" input file accepted, and
# "inputs/../dogbone.step" not found without inputs/).
# NEGATIVE CHECK, 2026-11-28, edits leave a study that opens: an_edit_never_
# leaves_a_study_that_will_not_open red before the fix (6 checks; readStudy:
# "steps[3].inputs.measured: no step \"test\"" after the rename).
# NEGATIVE CHECK, 2026-11-28, an edit writes only what it changes: an_edit_
# writes_only_what_it_changes red before the fix (the rename added
# "supports": [] to the dogbone's step).
# NEGATIVE CHECK, 2026-11-17, addFaceGroup: both cases red against a stub
# (6 checks).
# NEGATIVE CHECKS, 2026-11-18, items from the form and directions: the 3
# cases written first, red against stubs. Then each rule broken, the test
# run, restored: a normal not turned round with its numbers; an axis kept
# without its component (green at first: a case added, now red); a step's
# fixed support put among its loads: each red.
# NEGATIVE CHECKS, 2026-11-17, study and outline: the cases written first,
# red against stubs. Then: a link's output not checked; a plastic step not
# shown with large displacements: each red.

# A study's steps run (study spec 2.2): run records, out of date, links.
# A running child stopped: asked, given its time, then ended.
add_executable(gf_stand_in_sleeper stand_in_sleeper.cpp)
add_executable(test_process_tree test_process_tree.cpp)
target_link_libraries(test_process_tree PRIVATE gf_core)
target_compile_definitions(test_process_tree PRIVATE GF_SLEEPER="$<TARGET_FILE:gf_stand_in_sleeper>")
add_dependencies(test_process_tree gf_stand_in_sleeper)
add_test(NAME a_running_child_is_asked_to_stop_then_ended COMMAND test_process_tree)

# A file replaced whole, even while another process reads it (Windows).
add_executable(test_file_write test_file_write.cpp)
target_link_libraries(test_file_write PRIVATE gf_core)
add_test(NAME a_file_is_replaced_whole_even_while_it_is_read COMMAND test_file_write)

add_executable(test_study_run test_study_run.cpp)
target_link_libraries(test_study_run PRIVATE gf_core)
target_compile_definitions(test_study_run PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_study_runs_only_its_out_of_date_steps COMMAND test_study_run)

# A solve over time's table: its text, and what is drawn of it first.
# The walkthrough draws it. NEGATIVE CHECK, 2026-12-24: results shown before
# any mesh seen from inside the part (a corner at 20 views' width) until the
# camera was placed on them.
add_executable(test_time_table test_time_table.cpp)
target_link_libraries(test_time_table PRIVATE gf_core)
add_test(NAME a_table_over_time_is_written_read_and_shown COMMAND test_time_table)

# A camera's field beside a solve; its fixture is SurView's (fixtures/field).
add_executable(test_field_compare test_field_compare.cpp)
target_link_libraries(test_field_compare PRIVATE gf_calculix)
target_compile_definitions(test_field_compare PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_measured_field_is_compared_with_a_solve COMMAND test_field_compare)

# A solve stage's job folder: written from a set-up and mesh, read back.
add_executable(test_test_curve test_test_curve.cpp)
target_link_libraries(test_test_curve PRIVATE gf_calculix)
target_compile_definitions(test_test_curve PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_measured_curve_is_set_beside_the_predicted_one COMMAND test_test_curve)
# NEGATIVE CHECK, 2026-12-08 (review 2026-11-28, group names): the case
# of "Dragen (ände)" beside "Dragen_nde" red before the fix (4 checks:
# HDF5 refused the second link, the set not found); the older file's
# lookup by node name red with setBlock's fallback taken out.
# NEGATIVE CHECK, 2026-12-08, the read-back: missingFrom's cases red
# against a stub (4 checks); end to end, with the old colliding node
# names put back, writeVtkHdf now refuses ("read back, the node set
# \"Dragen_nde\" is not in it") where it had said the file written. An
# HDF5 error handler was tried first and dropped: VTK's writer swaps
# HDF5's handler during a write, so the refusal was never heard. The
# read-back costs about 0.1 s of 3.5 s converting crm661 (223 MB).
# NEGATIVE CHECKS, 2026-11-18, measured against predicted: the cases
# written first, red against a stub (10). Then each rule broken, the test
# run, restored: the gauge's points not moved with the part: red (2); the
# force taken across the gauge, not along it: red; the first crossing's
# guard dropped: survived at first (the unloading case could not tell),
# the case sharpened (and a curve starting above the strain added): red.
# The window's case (a_test_s_curve_is_set_beside_the_run_s) written
# first (it did not build: no CurvePlot); then Compare enabled before a
# solve: red. Kept in the study (2026-11-19): test_study's two cases
# red against stubs (19), the run of a kept comparison red against its
# stub (6); the window's case red until the form kept it, and then red on
# a real fault: adding the test's curve, an input step, made the window
# mesh again (the keep-mesh rule counted every input); the rule now
# counts the mesh's own inputs, and the case is red with the old rule.
# The plot's ticks: 0.6 made by adding 0.2 three times was
# red against the exact list, the ticks now made as whole multiples.

add_executable(test_refine test_refine.cpp)
target_link_libraries(test_refine PRIVATE gf_core)
add_test(NAME a_study_is_meshed_by_its_error_until_its_peak_settles COMMAND test_refine)
# NEGATIVE CHECK, 2026-12-23: before withStressError, gf-study refine on a
# study made in the window solved it and stopped: "steps[3].inputs.sizeFrom:
# the set-up's steps ask no "stress error"".
add_executable(test_convergence test_convergence.cpp)
target_link_libraries(test_convergence PRIVATE gf_core)
add_test(NAME a_mesh_convergence_check_says_how_far_a_result_can_be_trusted COMMAND test_convergence)
# A parameter study's plan and its cases (core/Sweep).
add_executable(test_sweep test_sweep.cpp)
target_link_libraries(test_sweep PRIVATE gf_core)
add_test(NAME a_parameter_studys_plan_is_read_and_its_cases_made COMMAND test_sweep)
# A trained model run without Python, against the Python that trained it.
add_executable(test_reduced_model test_reduced_model.cpp)
target_link_libraries(test_reduced_model PRIVATE gf_core)
target_compile_definitions(test_reduced_model PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME a_trained_model_predicts_as_the_python_that_trained_it COMMAND test_reduced_model)
add_test(NAME cli_predicts_and_says_it_is_a_prediction
    COMMAND gf-study predict ${CMAKE_SOURCE_DIR}/examples/plate-hole-model/model --set radius=5
            -o ${CMAKE_CURRENT_BINARY_DIR}/predict-out)
set_tests_properties(cli_predicts_and_says_it_is_a_prediction PROPERTIES
    PASS_REGULAR_EXPRESSION "PREDICTION, not solved.*OUTSIDE the range it was trained over: radius 5 mm.*how far off is not known")
# The running of it, through gf-study with the stand-in ccx.
add_executable(test_sweep_run test_sweep_run.cpp)
target_link_libraries(test_sweep_run PRIVATE gf_core)
target_compile_definitions(test_sweep_run PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_STUDY="$<TARGET_FILE:gf-study>" GF_FAKE_CCX="$<TARGET_FILE:gf_fake_ccx>"
    GF_FAKE_FREECADCMD="$<TARGET_FILE:gf_fake_freecadcmd>")
add_dependencies(test_sweep_run gf-study gf-calculix gf_fake_ccx gf_fake_freecadcmd)
add_test(NAME a_parameter_study_is_run_and_every_case_kept COMMAND test_sweep_run)
# A quick look at a study: made coarse, solved beside it, and labelled.
add_executable(test_quick_look test_quick_look.cpp)
target_link_libraries(test_quick_look PRIVATE gf_core)
target_compile_definitions(test_quick_look PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_STUDY="$<TARGET_FILE:gf-study>" GF_FAKE_CCX="$<TARGET_FILE:gf_fake_ccx>")
add_dependencies(test_quick_look gf-study gf-calculix gf_fake_ccx)
add_test(NAME a_quick_look_is_solved_beside_the_study COMMAND test_quick_look)
# NEGATIVE CHECK, 2026-12-28: each planted and seen red. test_quick_look: the
# largest element, a refined group or a region left at its size; straight
# elements kept; the thin wall asked for as before; a look at an impact, or at a
# quick look; somebody's own folder written into. The walkthrough's
# a_quick_look_is_never_taken_for_the_studys_own_solve: the view saying nothing
# of it; the status bar calling it solved.
# A FreeCAD file's dimensions, by FreeCAD itself where there is one.
add_executable(test_drawn_part test_drawn_part.cpp)
target_link_libraries(test_drawn_part PRIVATE gf_mesh)
target_compile_definitions(test_drawn_part PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME freecad_draws_a_part_with_other_dimensions COMMAND test_drawn_part)
set_tests_properties(freecad_draws_a_part_with_other_dimensions PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
# NEGATIVE CHECKS, 2026-12-24, each undone in core/DrawnPart and put back,
# test_drawn_part red: the features' states not looked at (a hole of radius -1
# "drawn", with the hole it had before); what expressions work out offered too.
# test_sweep_run's a_freecad_files_dimension_is_varied has FreeCAD (its
# stand-in) end in the middle of a study.
# The window's Dimensions button came on again while FreeCAD still read the
# file, once a mesh ended: found by a_dimension_of_the_part_is_offered_from_
# its_freecad_file, red until the button's state was kept in one place.
# NEGATIVE CHECKS, 2026-12-23, parameter studies, each broken in
# gf-study sweep and put back, test_sweep_run red: a drawn geometry's faces
# not compared with the first case's; a geometry drawn again though it was
# drawn for the same values; a failed run called solved. The sampled cases'
# first (test_sweep) was worked out by a Mersenne twister written apart, in
# Python, itself checked by the C++ standard's own value for mt19937_64.
# A Poisson's ratio of 0.7 or a Young's modulus of 0 went through to ccx,
# found by this test: test_setup's elastic_constants_no_solid_can_have red
# until core/Setup refused them.
# NEGATIVE CHECKS, 2026-12-23, parameter studies in the window, each broken
# and put back: gf-study sweep not catching the signal a Stop sends,
# test_sweep_run red; a script's comments read as its constants, test_sweep
# red; a plan's own names dropped for the script's, and the open case's
# ring lost from the plot, the walkthrough red in its two cases.
# NEGATIVE CHECK, 2026-12-23, results files mostly of empty room:
# test_results_handoff's small_sets_do_not_fill_the_file red (102 MB)
# before the writer's blocks were made smaller.
# NEGATIVE CHECKS, 2026-12-23, a trained model without Python, each broken
# in core/ReducedModel and put back, test_reduced_model red: how sure it is
# worked out wrong (against scikit-learn's); a case outside the range not
# said; a mesh turned inside out let through; an array file too long. And
# of the Prediction dock: a study it was not trained on let through (red
# here and in a_prediction_is_never_taken_for_a_solve), a solve at other
# values set against the prediction.
# first, red against a stub (14, then the peaks' 3). Then each rule broken,
# the test run, restored: the band's 1.25 as Roache's two-mesh 3.0: red
# (2); oscillation not told apart: red (2); the extrapolation's sign
# turned: red (4). The finer recipe (test_mesher) red before it was read
# or applied. The formulas checked against the aorta GCI paper (arXiv
# 2309.05509, its equations 2 to 10) and NASA NPARC's spatial convergence
# tutorial; the order for unequal ratios is solved from f = f0 + C h^p
# itself (Celik's iteration not checked against its paper). NOT held by
# the CLI test: that the three meshes differ (the stand-in ccx replays one
# result); the mesher's test holds finer, the README's run real ccx.
# NEGATIVE CHECKS, 2026-11-18, a finer mesh on a group ("refine"): the
# mesher's case red before faceSizes was applied (36 nodes on the face
# against 38); meshParameters' case red against a stub (5); setFinerMesh's
# red against a stub. Then the window handed the worker the raw
# parameters: the walkthrough red (508 nodes, then 508). The CLI grep red
# when asked for "at 9". NOT held: that a refined group's faces changing
# remeshes a kept mesh (the keep-mesh rule compares resolved parameters).

add_executable(test_mesh_run test_mesh_run.cpp)
target_link_libraries(test_mesh_run PRIVATE gf_core)
target_compile_definitions(test_mesh_run PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_STUDY="$<TARGET_FILE:gf-study>")
add_dependencies(test_mesh_run gf-study)
add_test(NAME meshing_runs_in_its_own_process_and_cannot_take_the_window_down COMMAND test_mesh_run)
# NEGATIVE CHECKS, 2026-11-18, meshing in its own process: the 9 cases
# written first, red against a stub (the file cases failed at once, the
# process cases waited out their time). The window's two cases (Stop, a
# crashing stand-in) red against the window meshing on a thread: Stop
# not enabled, the crash not said. The open box (test_mesher) ended the
# test program (Netgen: double free) before the check; the ball ended
# gf-study (our edge code asking a pole for points) before its fix. Then
# each rule broken, the tests run, restored: seams counted as openings:
# the benchmark red (bracket, twoparts, duct refused); poles counted: the
# ball red.

add_executable(test_job test_job.cpp)
target_link_libraries(test_job PRIVATE gf_mesh)
target_compile_definitions(test_job PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_job_folder_holds_everything_a_toolkit_needs COMMAND test_job)
# NEGATIVE CHECK, 2026-12-22, a plastic file's units: the two new cases
# (MPa into an m-N-s job; a file that is not a curve) red against the
# copy as it was (5 checks), green with the conversion.
# NEGATIVE CHECKS, 2026-11-17, job folder: the 4 cases written first, all
# red against a stub. Then each rule broken, the tests run, restored: set
# members lost; the values' sources dropped (crashed: read back missing);
# the plastic block left outside the job: each red; the set arrays left
# on the grid: survived at first, now checked, red.

# Radiation in a cavity (docs/heat.md).
# NEGATIVE CHECKS, 2026-12-25: test_view_factors red with what one face gives another
# left as one of them saw it, and with the cavities' middles not followed when
# starts are sought (green at first, with the sphere held at 300 K);
# test_deck_writer with the cavity called by its name; test_setup with a closed
# cavity taken to set a level; the ball solved by ccx with its own view factors,
# not fitted. The walkthrough's nothing_in_the_properties_is_cut_off with the
# rows' heights measured once, as Qt's form does.
add_executable(test_view_factors test_view_factors.cpp)
target_link_libraries(test_view_factors PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_view_factors PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME what_the_faces_of_a_cavity_see_is_fitted COMMAND test_view_factors)
# Solved by the real ccx, where tools/build-ccx.sh has built it.
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_view_factors gf-study gf-calculix)
    add_test(NAME ccx_passes_a_balls_heat_on_to_the_sphere_around_it
        COMMAND test_view_factors --ball $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/ball-in-sphere)
    set_tests_properties(ccx_passes_a_balls_heat_on_to_the_sphere_around_it PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# Heat across a contact (docs/heat.md).
# NEGATIVE CHECKS, 2026-12-25: test_contact_heat red with no *GAP CONDUCTANCE
# written (the rod by ccx too: no heat), with the distance to the other face
# taken to a flat piece of it (0.6 % of the heat lost), with a pair in a heat
# step written as it is for the forces, with an untied pair let by in a thermal
# stress step, with "contact" asked of a heat step, and with faces beside each
# other taken to be across; test_setup with a stiffness asked of a heat step.
# The walkthrough's contact forms, and nothing_in_the_properties_is_past_the_
# panels_edge, red with the forms as they were: 497 and 385 wide in 266.
add_executable(test_contact_heat test_contact_heat.cpp)
target_link_libraries(test_contact_heat PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_contact_heat PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME heat_crosses_a_contact_by_its_conductance COMMAND test_contact_heat)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_contact_heat gf-study gf-calculix)
    add_test(NAME ccx_passes_a_rods_heat_through_its_sleeve_as_by_hand
        COMMAND test_contact_heat --sleeve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/rod-in-sleeve)
    set_tests_properties(ccx_passes_a_rods_heat_through_its_sleeve_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# A part shaken over a range of frequencies (docs/frequency-response.md).
# NEGATIVE CHECKS, 2026-12-26, hung free: red with a free part's base shaken, with damping by
# mass taken, test_next_step with nothing said of it, and test_study with it called missing.
# NEGATIVE CHECKS, 2026-12-26, moving as a swing starts: red with an even push of one step in
# place of the shaped one, and with no push at all; the walkthrough's with a moving part no load.
# NEGATIVE CHECKS, 2026-12-26, what holds a shaken part: red with the second half of the
# cycle left out, the mass not counted, the balance told of a load not summed; over time
# with the mass's part left out, or weighed without its bend; and
# test_results_file's with the force's halves offered as fields.
# NEGATIVE CHECKS, 2026-12-26, damping by mass and stiffness: red with the two changed about
# in the deck, a coefficient below 0 let through, the single modes'
# kept beside it, no note of modes damped too much; the walkthrough's with the button dead.
# NEGATIVE CHECKS, 2026-12-25: test_frequency_response red with the two halves of
# a cycle added as if at right angles, the shape drawn at the first half's moment,
# the supports written in the response's step and not with the modes, a support
# that is moved let by, a damping of 0 let by, and too few modes not said. The
# walkthrough's shaken beam red with the last frequency shown first, ccx's halves
# offered to color by, the plot on a plain scale, Move offered as a load, and the
# von Mises stress of one half taken for the whole.
# Loads by a table of the frequency, the same day: red with the table left out of the deck,
# with it going on past its ends instead of held, and with the form writing it over time.
# An unbalance beside a force on its faces, the same day: red with the two taken for
# loads by one table, and with the sum's table one load short.
# Damping by mode, the same day: red with the mode's line before the one for all (it is
# then the step's), with a mode past the last taken, and with it kept out of the deck.
# An unbalance, the same day: red going round the wrong way, to and fro, by the speed
# and not its square, given to a static step, and taken for a moment by the form.
# Loads out of step, the same day: red with one leading for lagging, its second half
# on the first card, a lag taken in a static step, and one lost by the form.
# The modes in a range, the same day: red with the end of the search not said and with
# none kept where none lies in it; test_calculix_adapter with the results or the report
# not picked; test_setup with the range's ends the wrong way round let by; test_study
# with an end not taken away.
# Each mode's share of the mass, 2026-12-25: red with masses told for shares, the
# participation factors read for them, and a .dat cut short told.
add_executable(test_frequency_response test_frequency_response.cpp)
target_link_libraries(test_frequency_response PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_frequency_response PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures" GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME a_part_is_shaken_over_a_range_of_frequencies COMMAND test_frequency_response)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_frequency_response gf-study gf-calculix)
    add_test(NAME ccx_shakes_a_beam_as_by_hand
        COMMAND test_frequency_response --beam $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/shaken-beam)
    set_tests_properties(ccx_shakes_a_beam_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    # NEGATIVE CHECKS, 2026-12-26: test_frequency_response red with the floor's acceleration left out
    # of what the part feels, and with its lag. Red too with the springs along the faces left
    # out of what they give, and with the push left out of what is passed on.
    add_test(NAME ccx_shakes_a_beam_on_springs_as_by_hand
        COMMAND test_frequency_response --mounts $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/sprung-beam)
    set_tests_properties(ccx_shakes_a_beam_on_springs_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
    # NEGATIVE CHECKS, 2026-12-26, shaken at random: test_frequency_response red with the sum taken
    # plainly straight, the spectrum going on past its ends, other loads beside it, a spectrum
    # beginning below the range let by and the floor left out of what is felt; this one with the
    # size of the shake not divided out, half of the cycle left out, and the results file
    # not to be read back; the walkthrough's with the form writing the levels as shares.
    add_test(NAME ccx_shakes_a_beam_at_random_as_by_hand
        COMMAND test_frequency_response --random $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/random-beam)
    set_tests_properties(ccx_shakes_a_beam_at_random_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
    add_test(NAME ccx_shakes_a_free_beam_as_by_hand
        COMMAND test_frequency_response --free $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/free-beam)
    set_tests_properties(ccx_shakes_a_free_beam_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# A part shaken by loads that come and go by their tables (docs/response-over-time.md).
# NEGATIVE CHECKS, 2026-12-25: test_response_over_time red with loads that meet given
# the first one's table, two gravities the same way both written, steps that do not
# fit between the times kept, a pulse between two steps let by, a load's table
# passed over in a static step, "repeats" refused on a force, and neither the end nor
# the sparse times kept remarked on. The walkthrough's knocked beam red with the
# last moment shown first, the load form's choice as wide as its longest text, the
# base's table lost on Apply, and the sparse times not said.
add_executable(test_response_over_time test_response_over_time.cpp)
target_link_libraries(test_response_over_time PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_response_over_time PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME a_part_swings_as_its_loads_come_and_go COMMAND test_response_over_time)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_response_over_time gf-study gf-calculix)
    add_test(NAME ccx_follows_a_shocked_beam_as_by_hand
        COMMAND test_response_over_time --beam $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/shocked-beam)
    set_tests_properties(ccx_follows_a_shocked_beam_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# Faces resting on something that gives (study spec 4.6).
# NEGATIVE CHECKS, 2026-12-25: red with the stiffness put in without its root, a face's
# normal always up (the solved tube alone shows it), no temperature for the springs'
# nodes (solved alone), a support taken in a step or beside "fixed", and one not
# edited. The springs' nodes not held again in a replacing step shows in the deck
# only: ccx solved it all the same.
# What they carry, the same day: red with a face's side taken the wrong way, the first of a
# step's times taken, a small pull told, and a frequency step's modes taken for states.
# Pushing only, the same day: red with the step solved once, the faces' sides the
# wrong way round, large displacements off let through, what lifted off not
# told, and "pushes only" lost in the form.
# Along the faces, the same day: red with springs one way along them alone, with what
# they carry left out, with lifting off let through beside them, and lost by the form.
add_executable(test_elastic_supports test_elastic_supports.cpp)
target_link_libraries(test_elastic_supports PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_elastic_supports PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures" GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME faces_rest_on_elastic_supports COMMAND test_elastic_supports)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_elastic_supports gf-study gf-calculix)
    add_test(NAME ccx_rests_a_beam_on_an_elastic_bed_as_by_hand
        COMMAND test_elastic_supports --solved $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/bed)
    set_tests_properties(ccx_rests_a_beam_on_an_elastic_bed_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# Natural frequencies of a part already loaded (study spec 4.5).
# NEGATIVE CHECKS, 2026-12-25: red with the preload not written (solved, too), buckled
# modes not told, told without a preload, and the loads not shown as standing in
# the step.
# Parts in contact and bolted, the same day: red with contact let through without its
# preload (test_deck_writer), mortar let through, no preload set by itself, and the
# lines of a contact that rubs not read; in test_bolts, bolts let through without the
# preload, and a bolt's force told for the modes (solved).
add_executable(test_preloaded_frequencies test_preloaded_frequencies.cpp)
target_link_libraries(test_preloaded_frequencies PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_preloaded_frequencies PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples" GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_loaded_parts_frequencies_are_asked_for COMMAND test_preloaded_frequencies)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_preloaded_frequencies gf-study gf-calculix)
    add_test(NAME ccx_rings_a_spinning_blade_as_by_hand
        COMMAND test_preloaded_frequencies --solved $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/blade)
    set_tests_properties(ccx_rings_a_spinning_blade_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# A loaded part shaken (study spec 4.12, 4.13).
# NEGATIVE CHECKS, 2026-12-25: red with the modes taken of the part without its loads,
# contact let through without a static step before it, the loads' own step and the modes left among the
# results, a static step added after the shaking, and (walkthrough) the form left as
# the first step's when another is chosen. 2026-12-26: the pulled and shocked beam red
# (0.233 mm for 0.0727) with the gravity before the swing not ended.
add_executable(test_shaken_loaded test_shaken_loaded.cpp)
target_link_libraries(test_shaken_loaded PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_shaken_loaded PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples" GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_loaded_part_is_shaken_as_its_loads_leave_it COMMAND test_shaken_loaded)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_shaken_loaded gf-study gf-calculix)
    add_test(NAME ccx_shakes_a_pulled_beam_as_by_hand
        COMMAND test_shaken_loaded --solved $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/pulled-beam)
    # NEGATIVE CHECKS, 2026-12-25: red with the released ccx 2.24 (refused; let through, 3.0e-06 mm
    # for 4.36e-05), and with the bolts held in the shaking as in a static step.
    add_test(NAME ccx_shakes_a_bolted_joint_as_a_steady_pull_moves_it
        COMMAND test_shaken_loaded --joint $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/shaken-joint)
    set_tests_properties(ccx_shakes_a_bolted_joint_as_a_steady_pull_moves_it PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=2" PROCESSORS 6 TIMEOUT 600)
    set_tests_properties(ccx_shakes_a_pulled_beam_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=2" PROCESSORS 8 TIMEOUT 600)
endif()

# Parts that hit each other (study spec 4.15).
# NEGATIVE CHECKS, 2026-12-25: red with one ccx step for all the times, the harder
# side's stiffness, tables by each step's own time, both bars moving, one component of
# the force, more energy than there was let pass, tied contact let through, and a
# contact's old stiffness left on it; solved, with no velocity; the walkthrough's with
# 50 times Young's modulus proposed. The dented bars' with the curve left out of the
# deck; the plastic strain not asked for, and a foam let through. Johnson-Cook's: its
# rate left out of the deck, taken by a static step, dropped from the job, and one
# value of it kept alone. Tied: the *TIE left out, and the loose nodes not read.
# On springs: refused where nothing else is hit, springs that pull too, what they
# hold left unsaid, and the window still asking for a contact pair.
# Two struck metals named alike: the names written as given. (test_deck_writer: the
# stick slope left to ccx.)
# Tearing (2026-12-26): red with D3's sign not turned (the pulled bars, too), the outer faces
# alone in the contact, the part that tears let on either side, loads and springs let on it,
# what ccx leaves out of its results not counted, an unrepaired ccx let through, a law that tears at
# nothing, and typed values lost. The shot plate: stopped by ccx without
# struck-metal.patch; a crushed column without torn-contact.patch (by hand).
add_executable(test_impact test_impact.cpp)
target_link_libraries(test_impact PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_impact PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME parts_hit_each_other COMMAND test_impact)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_impact gf-study gf-calculix)
    add_test(NAME ccx_flies_one_bar_into_another_as_by_hand
        COMMAND test_impact --solved $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/colliding-bars)
    add_test(NAME ccx_dents_two_bars_as_by_hand
        COMMAND test_impact --dented $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/dented-bars)
    add_test(NAME ccx_dents_two_bars_by_johnson_cook_as_by_hand
        COMMAND test_impact --dented-by-law $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/dented-by-law)
    add_test(NAME ccx_passes_a_blow_through_glued_bars_as_by_hand
        COMMAND test_impact --glued $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/glued-bars)
    add_test(NAME ccx_lands_a_bar_on_a_springy_floor_as_by_hand
        COMMAND test_impact --landed $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/landed-bar)
    add_test(NAME ccx_tells_how_near_a_pulled_bar_is_to_tearing_as_by_hand
        COMMAND test_impact --pulled $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/pulled-bars)
    add_test(NAME ccx_presses_a_foam_past_its_test_and_it_is_told
        COMMAND test_foam_fit --pressed $<TARGET_FILE:gf-study> ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${CMAKE_CURRENT_BINARY_DIR}/pressed-foam)
    # What GridForge's repairs to ccx mend, and what its decks go round (docs/upstream/ccx-faults.md).
    # NEGATIVE CHECKS, 2027-01-02: with the ccx from before these repairs, 8 of the first test's 11 red
    # (three loads, both refusals, the preload, the modes after buckling, the names). Planted and seen red: no
    # empty step ahead (the second test, 4292 N in 50 increments; test_deck_writer); buckling with contact let
    # through (test_deck_writer); CCX_NPROC_EQUATION_SOLVER not set, the deck's own step counted, a ccx without
    # repairs not said (test_calculix_adapter); a factor below zero not said (test_preloaded_frequencies).
    if(GF_TEST_PYTHON)
        add_test(NAME ccx_is_right_where_its_repairs_mend_it
            COMMAND ${GF_TEST_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_ccx_repairs.py
                    ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx ${CMAKE_CURRENT_BINARY_DIR}/ccx-repairs)
        set_tests_properties(ccx_is_right_where_its_repairs_mend_it PROPERTIES PROCESSORS 4 TIMEOUT 600)
        add_test(NAME friction_is_the_same_in_one_increment_and_in_fifty
            COMMAND ${GF_TEST_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/test_ccx_repairs.py --rubbing $<TARGET_FILE:gf-study>
                    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${CMAKE_CURRENT_BINARY_DIR}/rubbing)
        set_tests_properties(friction_is_the_same_in_one_increment_and_in_fifty PROPERTIES
            ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=2" PROCESSORS 6 TIMEOUT 900)
    endif()
    # A film pressed, one with a skin that shrinks (flat, turned, and rolled up): plate and laminate theory.
    add_test(NAME ccx_presses_and_curls_films_as_by_hand
        COMMAND test_thin_film --solved $<TARGET_FILE:gf-study> ${CMAKE_CURRENT_BINARY_DIR}/films)
    set_tests_properties(ccx_presses_and_curls_films_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=2" PROCESSORS 2 TIMEOUT 600)
    add_test(NAME ccx_stretches_a_sheet_until_it_wrinkles
        COMMAND test_thin_film --wrinkled $<TARGET_FILE:gf-study> ${CMAKE_CURRENT_BINARY_DIR}/wrinkled)
    set_tests_properties(ccx_stretches_a_sheet_until_it_wrinkles PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
    # NEGATIVE CHECKS, 2027-01-01, each planted alone and seen red: a prism's two sides changed over
    # (test_layer_stress, and the film curled, sheared and rolled); what the film's bend pulls by left out (rolled);
    # the shear between two layers taken straight and not as a parabola (sheared); the sheet left perfectly flat,
    # "uneven" 0, which then never wrinkles. In the window (walkthrough, a_part_is_meshed_as_a_film_layer_by_layer):
    # a film that cannot be meshed not refused when applied; the picture's layers drawn to scale.
    # 10 MPa along x, the material's X 30 degrees off: 7.5 along its X, 2.5 along its Y, 4.33 of shear
    # by hand, held against 80, 2 and 6 (fixtures/limits, box-by-direction-turned's set-up).
    # NEGATIVE CHECKS, 2026-12-30, each planted alone and seen red: a pull held against the compression's limit
    #   (here and test_mesh_to_ccx); shear left out, a mode's stress taken, two materials' one stress given to
    #   either (test_mesh_to_ccx); ccx not asked for the stress (test_orientation); the limits left out of the
    #   job (test_job, here); a limit passed told as no warning, and the stress not turned for them (here); the
    #   form shown to who did not ask (the walkthrough).
    add_test(NAME ccx_pulls_a_box_over_a_limit_and_it_is_a_warning
        COMMAND gf-study solve ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/limits/pull.json ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step
                --size 10 --order 2 -o ${CMAKE_CURRENT_BINARY_DIR}/limits-out)
    set_tests_properties(ccx_pulls_a_box_over_a_limit_and_it_is_a_warning PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=2" TIMEOUT 120
        PASS_REGULAR_EXPRESSION "warning: Block is over a limit of Wood, at 1\\.25 times it: tension along Y, 2\\.5 of 2, at")
    add_test(NAME ccx_shoots_through_a_plate_that_tears
        COMMAND test_impact --shot $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/shot-plate)
    set_tests_properties(ccx_shoots_through_a_plate_that_tears PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=2" PROCESSORS 2 TIMEOUT 1800)
    set_tests_properties(ccx_tells_how_near_a_pulled_bar_is_to_tearing_as_by_hand ccx_lands_a_bar_on_a_springy_floor_as_by_hand ccx_passes_a_blow_through_glued_bars_as_by_hand ccx_flies_one_bar_into_another_as_by_hand ccx_dents_two_bars_as_by_hand ccx_dents_two_bars_by_johnson_cook_as_by_hand ccx_presses_a_foam_past_its_test_and_it_is_told PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=2" PROCESSORS 2 TIMEOUT 600)
endif()

# Solids turning at a steady speed (study spec 4.6).
# NEGATIVE CHECKS, 2026-12-25: red with the speed not squared (solved, too), an
# earlier step's axis left spinning beside the new one, two spins let on one solid,
# no density asked for; the walkthrough's spin red with its point not kept.
add_executable(test_spin test_spin.cpp)
target_link_libraries(test_spin PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_spin PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME a_spin_is_written_and_checked COMMAND test_spin)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_spin gf-study gf-calculix)
    add_test(NAME ccx_spins_a_disk_as_by_hand
        COMMAND test_spin --solved $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/spin)
    set_tests_properties(ccx_spins_a_disk_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# Moments on faces and forces through a point off them (study spec 4.6).
# NEGATIVE CHECKS, 2026-12-25: red with the corners' part of the moment dropped (as it
# first was: an even load gives a quadratic triangle's corners nothing), the arm
# turned round, the area's products left out, the load the same at any distance from
# the axis (solved, too), an earlier force's other directions left standing, a moment
# taking the force's place, the point not written; test_markers red with the turn
# drawn off the faces' middle.
add_executable(test_moments test_moments.cpp)
target_link_libraries(test_moments PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_moments PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME moments_are_spread_over_faces COMMAND test_moments)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_moments gf-study gf-calculix)
    add_test(NAME ccx_turns_a_shaft_as_by_hand
        COMMAND test_moments --solved $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/moments)
    set_tests_properties(ccx_turns_a_shaft_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# Bolts tightened to a force, the mesh cut across their shanks (docs/bolts.md).
# NEGATIVE CHECKS, 2026-12-25: test_bolts red with only those elements moved to the
# doubled nodes that have a whole side in the cut (as ccx's own section does), the axis
# left as the triangles' normals give it, the doubles left out of the sets, a hole
# taken for a shank, a bolt taken in a later step, an uncut mesh let through. Solved,
# red with the length not held after the first step, the ties along z alone (the
# tilted pin) and a plane of symmetry tied as well. The tightening force left on
# while the length is held changes nothing ccx gives: red in the deck alone. The
# walkthrough's pin red with no field for the force.
add_executable(test_bolts test_bolts.cpp)
target_link_libraries(test_bolts PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_bolts PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples")
add_test(NAME bolts_are_cut_across_and_tightened COMMAND test_bolts)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_bolts gf-study gf-calculix)
    add_test(NAME ccx_tightens_bolts_as_by_hand
        COMMAND test_bolts --solved $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples ${CMAKE_CURRENT_BINARY_DIR}/bolts)
    set_tests_properties(ccx_tightens_bolts_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()

# gf-calculix with a stand-in ccx replaying ccx 2.23's own files.
add_executable(test_calculix_adapter test_calculix_adapter.cpp)
target_link_libraries(test_calculix_adapter PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_calculix_adapter PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_ADAPTER="$<TARGET_FILE:gf-calculix>"
    GF_STUDY="$<TARGET_FILE:gf-study>")
add_dependencies(test_calculix_adapter gf-calculix gf-study)
add_test(NAME the_calculix_adapter_runs_a_job COMMAND test_calculix_adapter)
# NEGATIVE CHECKS, 2026-12-25, a results file says its units: red with the line left
# out of the CalculiX toolkit's provenance; test_python_toolkits.py red with a derive
# not taking those of the results it was given.
# NEGATIVE CHECKS, 2026-11-17, the adapter: the 6 cases written first, all
# red against a stub. Then each rule broken, the tests run, restored:
#   sets left out of the results: red;
#   the progress from the step's time only: survived at first (one step:
#   the same); box-twosteps, solved by ccx, added, now red;
#   an *ERROR with exit 0 passed: survived twice (the stand-in's quiet
#   failure first wrote no results either); it now writes them, now red;
#   the plastic block's path not seen from work/: no build at first (an
#   empty if); kept, a plastic job added, now red.
# NEGATIVE CHECKS, 2026-11-17, increments and box-plastic: the set-up and
# deck cases written first, red. box-plastic's checks first failed on the
# test's own mistakes (one time point assumed; the pull's tolerance not
# counting the coordinates' rounding; the card not filled before the
# deck was compared), corrected. Then: the plastic block left out of the
# deck, no room for the increments (INC): each red. The hand answer's
# last 0.11 % against ccx's converged value is not explained yet (its
# README).
# NEGATIVE CHECKS, 2026-11-27, hyperfoam: the set-up, deck and adapter
# cases written first, all red (the terms not read, no *HYPERFOAM written,
# the job without them). box-foam's stress first held to 1e-7 MPa: red at
# 6.3e-7, ccx's extrapolation to the nodes; held to 1e-4 of itself as the
# other fixtures. Then the deck solved again with nu 0.12 for 0.1: the
# stress, the movement, the reaction and the kept deck all red; restored.
# The foam from the window (addFoamMaterial, the form's Model): the core
# case and the walkthrough written first, red (no function; no Model).
# NEGATIVE CHECKS, 2026-11-27, replacing steps: the deck case written
# first, red (refused). box-replace passed at once, so solved again with
# step 2's *CLOAD without OP=NEW (step 2 at 315 MPa, off by 210: red) and
# step 3's *DLOAD without it (157.5, off by 105: red); restored.
# Steps from the window (addStep, a step's Properties): the core case
# written first, red (it did not build: no addStep, no choices); the tree's
# "replaces what came before" red; the walkthrough red (no Add Step).
# A step renamed, moved and deleted (renameStep, moveStep, deleteStep):
# the core case written first against stubs, red (20 failures); the
# walkthrough red with the step's buttons left out of Properties.
# NEGATIVE CHECKS, 2026-11-27, contact: the mesher case written first,
# red with the solids joined (11 faces, shared nodes); the set-up, deck
# and study cases written first, red (they did not build: no contacts, no
# Recipe::apart, no addContact). Deleting any group was then refused
# (QJsonObject's operator[] added a null "contact"): red, fixed by value().
# box-contact solved again with K 105000 for 210000: the stress (off by
# 9.55 MPa) and the reaction (-20045 N) red; restored by solving the kept
# deck again. The walkthrough red with Add Contact not connected.
# Contact results: the deck case written first, red (output "contact"
# refused as unknown); the fixture's CPRESS and COPEN case red before the
# split from CONTACT, and red again with it left out, as was the window's
# colour-by walkthrough; the study case red before a pair added asked
# every step for contact.
# NEGATIVE CHECKS, 2026-11-27, buckling: the set-up and deck cases written
# first, red (no modes; *STATIC written); the study's tree and table case
# red (kind "buckle", Pull's displacement kept). column-buckle solved
# again with E 200000: factors 10298.6 and 91225.1, red; restored. The
# frd coordinate check, made a unit of each coordinate's sixth digit for
# the 200 mm column, was red for every box at half a unit: ccx makes each
# coordinate a float before writing it (frd.c).
# Buckling in the window: the core cases (addStep of a kind, the modes in
# Properties) red before they built; the set-up's load-less step red
# while still refused; the column's time point names red before
# FrdToVtk named them; the adapter case and the walkthrough red with the
# names left out of results.json (the label then said "increment 4 of 4,
# time 95786.1, true scale"); the walkthrough's Auto red while the action
# was still disabled when the results were shown.
# Tied contact: the set-up and deck cases red before they built (no
# tied); box-tied solved again untied (LINEAR): the blocks came apart, sxx
# 0 and the reaction 0 against 210 and 21000, red; restored. The study's
# tied choice red at three fields; the walkthrough red with Tied not
# connected to the form.
# Geometry swap: followFaces written first, red before it built; with a
# face followed where two faces match (">= 1" for "== 1"), the twoboxes
# case red. moveGroupFaces and replaceGeometry red before they built. The
# walkthrough red without the follow offer; it first showed Pulled the
# old "keep them as they are now" advice beside it, which would have put
# the group on the y = 0 face: taken out where every face is found.
# Buckling preload: the set-up and deck cases red before they built (no
# preload); the study's case red (one field, earlier loads dropped);
# column-preload solved again without PERTURBATION: mode 1 at 10813.54
# where 5813.5 is due, red; restored.
# NEGATIVE CHECKS, 2026-12-22, natural frequencies: the set-up, deck,
# material, study, step form and first-mode cases red before the code (kind
# "frequency" refused; stubs for loadsSet and firstModeShown).
# column-frequency solved again with E 200000: red in four checks; restored.
# The mode's drawn size red at true scale (a 160 mm tip on a 200 mm column),
# in the view's case and in the walkthrough.
# Thermal values from cards (2026-12-22): the card, set-up and material row
# cases red before the code; the library's red while a parent's value stood
# in for one the card had and could not be read.
# Mortar contact: the set-up and deck cases red before they built (no
# mortar); box-mortar solved again with a linear behavior (K 210000): sxx
# -210 and the reaction -21000 against -220.5 and -22050, red; restored.
# The study case found QJsonObject's operator[] adding "method": null to
# a pair (every later edit refused): red, fixed by value(). The
# walkthrough red with Method not connected.
# NEGATIVE CHECKS, 2026-12-25: nothing_in_the_properties_is_past_the_panels_
# edge and the contact's walkthrough red with the forms as they were, 385 to
# 494 wide in a panel of 266; nothing_in_the_properties_is_cut_off with the
# rows' heights measured once.
# NEGATIVE CHECKS, 2026-11-17, cancel: both cases written first, red (the
# adapter and gf-study killed outright). Then each rule broken: the
# adapter ignoring SIGTERM: red; gf-study not passing the cancel on:
# survived at first (its 10 s SIGKILL still stopped everything in time);
# the toolkit's own "cancelled: ... after step 1, increment 1" within 9 s
# is now required, red. By hand with FreeCAD's Flatpak ccx: ccx ran on to
# the end after a cancel until tools/ccx-flatpak used --die-with-parent;
# since, it stops (job.sta frozen at the increment said).
# NEGATIVE CHECKS, 2026-11-17, single precision: the writer case changed
# first (float arrays, values to single precision, the provenance line),
# red against the double writer; then the conversion skipped: red.
# NEGATIVE CHECKS, 2026-11-17, extrapolation notes: the case written first,
# red against a stub. Then each rule broken, the test run, restored: PE
# counted below -1 instead of 0: red; the least taken as the last seen:
# survived at first (the least came last); the fixture's least now
# first, red.
# Found by the real run (the dogbone, examples/dogbone-plastic), not by
# the stand-in: ccx 2.23 refuses a number with an exponent longer than 21
# characters (a Netgen coordinate, -4.7717021973877325e-06); the deck
# writer now keeps every number to 20 (test_inp_writer).

# CalculiX results: the .frd reader against files written by ccx 2.23, each
# with an answer known by hand (fixtures/calculix/*/README.md).
add_executable(test_frd_reader test_frd_reader.cpp)
target_link_libraries(test_frd_reader PRIVATE gf_calculix)
target_compile_definitions(test_frd_reader PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME frd_reader_reads_what_ccx_wrote COMMAND test_frd_reader)
# NEGATIVE CHECKS, 2026-11-16, frd reader: the 10 cases written first, all
# red against a stub (20 checks). Then each rule undone, the test run,
# restored:
#   data values read one column off: displacement and stress red (the
#     reaction alone stays green: a space before a positive number hides
#     the shift, so the negative -3.00000E-03 is what catches it);
#   a computed component (ALL, IEXIST 1) taken as supplied: five cases red;
#   unknown element types accepted: the unknown-type case red;
#   node y read into z: the mesh case red.
# NEGATIVE CHECKS, 2026-11-16, te10, increments and binary: the 8 new
# cases run against the ASCII-only reader: seven red (te10 refused, binary
# refused; the tip-displacement case red too, from a test bug: 0.025 * 3 is
# not 0.075 in floating point, now four literals). The eighth, the datasets
# of each increment, was green from the start: the reader already kept
# repeated datasets. Then each new rule undone, the test run, restored:
#   binary node y and z swapped: the binary mesh case red;
#   binary results one component off: the binary numbers case red;
#   a -3 expected after binary nodes: both binary cases red;
#   te10 taken as 4 nodes: the te10 case red;
#   a binary error placed by line, not by the record's byte: the
#     truncated-binary case red;
#   binary results read big-endian: the binary numbers case red.

# NEGATIVE CHECKS, 2026-11-16, he20, te4, pe6, pe15 (fixtures cube-*): the
# reader case and the hand-off case written first, red (type 4 refused by
# the reader; te4, pe6, pe15 refused by the converter). Then each mapping
# undone, the test run, restored:
#   he20 in the file's order: the hand-off case red (midside nodes off);
#   pe15 in the file's order: red the same way;
#   pe6 not mirrored: red (VTK's linear wedge faces the other way);
#   te4 mirrored: red.

# Named sets from the deck: the .frd has none.
add_executable(test_inp_sets test_inp_sets.cpp)
target_link_libraries(test_inp_sets PRIVATE gf_calculix)
target_compile_definitions(test_inp_sets PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME named_sets_are_read_from_the_deck COMMAND test_inp_sets)
# NEGATIVE CHECKS, 2026-11-16, named sets: the 8 cases written first, all
# red against a stub. Then each rule undone, the test run, restored:
#   an element's second line taken as a new element: the two-line case red;
#   names looked up by case: four cases red; set names inside a set by
#     case: three red; includes found from the working folder: six red;
#   GENERATE's step ignored, ids kept twice: both survived at first (step 1,
#     no overlap in the deck); the deck now has GENERATE 1, 3, 2 and Ends
#     lists node 1 again, and both are red.

# The mesh part of a deck, written and read back.
add_executable(test_inp_writer test_inp_writer.cpp)
target_link_libraries(test_inp_writer PRIVATE gf_calculix)
add_test(NAME the_mesh_is_written_as_a_calculix_deck COMMAND test_inp_writer)

# GridForge's mesh through CalculiX and back: gf_mesh, the deck writer,
# ccx 2.23 (fixture box-gfmesh), the .frd reader; uniaxial tension known
# by hand at every node.
add_executable(test_mesh_to_ccx test_mesh_to_ccx.cpp)
target_link_libraries(test_mesh_to_ccx PRIVATE gf_calculix gf_mesh)
target_compile_definitions(test_mesh_to_ccx PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME gridforges_mesh_solves_in_ccx_as_by_hand COMMAND test_mesh_to_ccx)
# Values place by place from a file: on each element, in the deck and in ccx.
add_executable(test_mapped test_mapped.cpp)
target_link_libraries(test_mapped PRIVATE gf_calculix gf_mesh VTK::IOHDF)
target_compile_definitions(test_mapped PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME values_place_by_place_reach_the_deck COMMAND test_mapped)
if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
    add_dependencies(test_mapped gf-calculix)
    add_test(NAME ccx_solves_values_place_by_place_as_by_hand
        COMMAND test_mapped --solve $<TARGET_FILE:gf-calculix> ${CMAKE_CURRENT_BINARY_DIR}/mapped-block)
    set_tests_properties(ccx_solves_values_place_by_place_as_by_hand PROPERTIES
        ENVIRONMENT "GF_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4" PROCESSORS 4 TIMEOUT 600)
endif()
# NEGATIVE CHECKS, 2026-12-29, each seen red here before the rework to general values, the cases kept since:
#   arrows added up as arrows and not as lines; an element asked nearer one corner; a density not taken into the
#   study's units; the file left out of what a solve goes by; every element the first one's way; another file of the
#   same name taken for the one kept; the least value misread. The stress kept where the axes turn by up to 80 degrees.
# And of the rework, the same day, each seen red:
#   a table not held beyond its last row; directions for a uniform material not said to change nothing; a table for a
#   value the material does not go by let through; XZ and YZ changed places in the stress in the material's axes; an element
#   without a density not told of: here.
#   A uniform material's part shown how it is turned: the walkthrough (a_part_takes_values_from_a_file_in_the_window).
# Beside a published beam of 88933 elements, by hand and not in the suite: docs/materials-by-direction-and-place.md.
# Stiffness by direction: its nine values, how they are turned, cards, refusals.
# Its answers in ccx are test_mesh_to_ccx's (box-by-direction, box-by-direction-turned, ring-by-direction).
add_executable(test_orientation test_orientation.cpp)
target_link_libraries(test_orientation PRIVATE gf_calculix gf_mesh)
target_compile_definitions(test_orientation PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME values_by_direction_and_how_they_are_turned COMMAND test_orientation)
# NEGATIVE CHECKS, 2026-12-29, each planted, seen red and put back:
#   about a line, the nine left in X, Y, Z order: the deck's text here; and a ring
#   solved by ccx from such a deck, its movement 0.021 of 0.036 mm off: red in test_mesh_to_ccx;
#   the shear moduli XY and XZ changed places in the turned block's deck, solved: 0.005 mm off, red there;
#   Y not made square to X; a ratio not held against its two moduli; a group renamed without its orientation;
#   a card's values of both kinds taken together; a shear modulus not read as a pressure; thermal stress let through;
#   Y left where it was as X is turned the same way; the line kept once Y is said; the shear modulus of a material given
#   values by direction E and not E / 2 (1 + nu): each red here. A round face's axis not let lean, and any curved face
#   taken for a cylinder: test_outer_surface. An arrow through the part and not on its line: test_markers. Nodes two
#   parts share given one's stress: test_mesh_to_ccx.
# And of the rework, the same day, each seen red:
#   the model's axes taken and not said in the deck; an output asked for twice, and not taken out again: here. The stress in
#   the material's axes given unasked: test_mesh_to_ccx. All left empty in the form taken as said: the walkthrough
#   (a_material_by_direction_is_turned_by_a_face_picked). The stress in the material's axes offered where no material
#   has any: the same, and the_tree_has_a_menu_and_its_items_are_renamed_and_deleted.
# NEGATIVE CHECKS, 2026-11-17, deck writer and the round trip: the 9
# writer cases written first, all red against a stub (24 checks). Two
# round-trip expectations were wrong and corrected: the .frd keeps six
# digits of each coordinate, so its middle nodes are not halfway to 1e-9
# (now: each node where GridForge put it, to 5e-5); ccx's nodal stress is
# 209.998, extrapolated (now to 1e-4, as the other fixtures). Then each
# rule broken, the tests run, restored:
#   y and z swapped; ids by place, not by the grid's ids; C3D10 middle
#   nodes reversed; sixteen ids to a line; a space allowed in a set
#   name: each red;
#   -0 written as "-0": survived at first (no coordinate was -0.0: the
#   integer -0 is +0.0); the fixture's first z is now -0.0, and it is red.

# A CalculiX job's deck from a study's set-up, around GridForge's mesh.
# NEGATIVE CHECK (2026-12-10): without "stress error" in the outputs map,
# a_step_can_ask_for_the_stress_error and the two unknown-output cases red.
add_executable(test_deck_writer test_deck_writer.cpp)
target_link_libraries(test_deck_writer PRIVATE gf_calculix gf_mesh gf_gmsh)
target_compile_definitions(test_deck_writer PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME the_setup_is_written_as_a_calculix_deck COMMAND test_deck_writer)
# NEGATIVE CHECKS, 2026-12-08, face sides (review 2026-11-28, a load on
# a curved face leaking onto its caps): a_pressure_acts_on_the_sides_the_
# mesh_says_are_on_its_face red before the deck took sides by face (4
# DLOAD lines for 2); every_outside_side_of_gridforges_mesh_says_its_face
# red with Netgen's sides not recorded (every side unsaid: box 176,
# dogbone 6782, column 1572), test_gmsh_to_ccx's kit cases red with the
# Face<n> surfaces not recorded, and test_wall_layers' layers_leave_every_
# outside_side_saying_its_face red (186 of 296 unsaid) before layers
# carried the sides over.
# NEGATIVE CHECKS, 2026-11-17, the deck from a set-up: the 13 cases
# written first, all red against stubs (28 checks). Then each rule
# broken, the tests run, restored: symmetry on the wrong axis; NLGEOM not
# turned on by a plastic material; raw lines dropped; a solid without a
# material passed; only the first face of a group taken; stress written
# as strain; a section's group name not made ccx-safe: each red (and the
# box-setup round trip red where the deck changes).
# NEGATIVE CHECKS, 2026-11-17, forces, pressure and gravity: the load
# cases written first, red (the set-up refused them; the deck had none).
# Then each rule broken, the tests run, restored: faces S2 and S3 swapped;
# a force on the corners of quadratic faces; a force not divided by the
# area; gravity reversed: each red (the deck cases, and the round trips
# where the deck changes); inner faces taken as outside: survived at
# first (no group of the box lies inside); a load on the two boxes'
# contact face is now refused, and that case is red.
# box-gravity first failed the round trip (reaction 0.4521 against
# 0.4650): ccx's FORC is the reaction less the node's own load; the
# test now adds the top nodes' consistent gravity load back (README). The mesh writer's
# name rule (spec 4.2: underscores, said in a comment; two names written
# alike refused) replaced its refusal of spaces: both cases seen red
# against the old rule first.

# A running job's progress: the .sta and .cvg ccx appends to.
add_executable(test_job_progress test_job_progress.cpp)
target_link_libraries(test_job_progress PRIVATE gf_calculix)
target_compile_definitions(test_job_progress PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME job_progress_is_read_as_ccx_writes_it COMMAND test_job_progress)
# NEGATIVE CHECK, 2026-12-08 (review 2026-11-28, solve progress):
# a_line_that_is_no_row_is_said_and_the_rows_after_it_are_read red
# against the parser that stopped at the bad row (2 checks), and
# a_steps_own_period_says_how_far_it_has_got red against solvedFraction
# written as the adapter had it, total time over the step count (3
# checks); test_calculix_adapter's progress_follows_each_steps_own_period
# red too (0.5, not 0.25). Green with the period-aware fraction.
# NEGATIVE CHECKS, 2026-11-16, job progress: the 6 cases written first,
# five red against a stub (the sixth, the two files agreeing, held with
# both empty). Then each rule undone, the test run, restored:
#   the U mark ignored or left on the attempt: five cases red;
#   an unfinished last line read as a row: the running-file case red;
#   force and displacement columns swapped: the residuals case red;
#   one .cvg header line too few: two cases red.

# The polyhedral dual of GridForge's tetrahedra and its hand-off as an
# OpenFOAM case's mesh, read back by VTK's own OpenFOAM reader.
add_executable(test_dual_mesh test_dual_mesh.cpp)
target_link_libraries(test_dual_mesh PRIVATE gf_mesh gf_openfoam VTK::IOGeometry)
target_compile_definitions(test_dual_mesh PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME the_polyhedral_dual_fills_the_part_cell_by_cell COMMAND test_dual_mesh)
# NEGATIVE CHECK, 2026-12-11, checkMesh's checks
# (a_finite_volume_mesh_is_checked_as_openfoams_checkmesh_checks_it):
# with the header and words in but skewness, pyramids, the boundary's
# closure and aspect ratio not measured, 7 checks red, while the hand
# mesh's own closure, volume (4) and 45 degrees held. Not covered: the
# face centre's weighting by projected area changes only warped faces,
# and no hand mesh here has one.
# NEGATIVE CHECKS, 2026-11-28, the dual: the cases written first, the
# build red without Dual.cpp and PolyMeshWriter.cpp. Three test
# expectations were wrong and corrected against what was measured: VTK
# 9.5's reader reads a cell with six four-sided faces as a hexahedron; the
# hole's patch is not within 2 % of the cylinder (the dual's fans pull in
# by up to cos 15 across each fold of the 12 chords: now held between the
# triangles' area and that times cos 15); the triangles around the hole
# are 188.0000004, not 188 (the circle's nodes, to OpenCASCADE's
# projection). Then each rule broken, the tests run, restored:
#   no feature-edge middle in the inside faces: 2 cases red (not closed);
#   inside faces not turned owner to neighbour: 3 red;
#   the node left out of a boundary face at a feature edge: 3 red;
#   a doubtful triangle given its lowest face: survived at first (no mesh
#   here has one), so a case was made of one: red;
#   inside faces not sorted: survives, and rightly: the edges are taken
#   from an ordered map, owner then neighbour already; the sort keeps it
#   so if that changes.

# Thin films: known as films, one side covered and carried through as
# 15-node prisms (test_thin_film.cpp).
add_executable(test_thin_film test_thin_film.cpp)
target_link_libraries(test_thin_film PRIVATE gf_mesh)
target_compile_definitions(test_thin_film PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_thin_film_is_meshed_as_one COMMAND test_thin_film)
# Its stress layer by layer (calculix/LayerStress).
add_executable(test_layer_stress test_layer_stress.cpp)
target_link_libraries(test_layer_stress PRIVATE gf_calculix)
add_test(NAME a_films_stress_is_read_layer_by_layer COMMAND test_layer_stress)
# Negative, surfaces alone: half the thickness not taken off for "middle": red;
# the faces across numbered before the surface's own: red.
# NEGATIVE CHECKS, 2027-01-01, each planted alone and seen red: a prism's middle
# nodes in Netgen's order; a rim's sides not said; curved faces left to Netgen's
# sizes; about a line, the shrinkage's axes not put in ccx's order
# (test_orientation); a film layer's metres not made millimetres (test_setup).
# ccx_presses_and_curls_films_as_by_hand was red with the shrinkage's temperature
# never raised, and its roll 3 % off at twice the size.

# Wall layers: prisms on chosen walls, each wall's coverage said; the box
# and the plate by hand (test_wall_layers.cpp).
# NEGATIVE CHECK, 2026-12-11, the layers' own quality: test_mesh_quality's
# two wedge cases red against stub fields (12 checks), and the Gmsh
# prisms' case red while wedges were "shape not measured"; the hand
# answers first missed by 1e-8 (vtkPoints in floats, acos near 1), fixed
# in the test grid and by atan2.
add_executable(test_wall_layers test_wall_layers.cpp)
target_link_libraries(test_wall_layers PRIVATE gf_mesh)
target_compile_definitions(test_wall_layers PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
# NEGATIVE CHECKS, 2026-12-23, a part's sharp edges: red as first found, the
# layered dual round the box (41 cells of no or negative volume), the plain
# one (15 face pyramids) and layers on one face alone (taken, with a fin);
# test_openfoam_flow's a_node_with_several_cells_has_their_mean red before
# the mean.
add_test(NAME wall_layers_fill_the_walls_and_say_where_they_could_not COMMAND test_wall_layers)
# NEGATIVE CHECK, 2026-11-28, joined solids: the_face_between_two_solids_
# stays_where_it_is red before the fix (the face moved 0.146 mm; Solid1
# 1005.21, Solid2 994.79 mm3).
# NEGATIVE CHECKS, 2026-11-28, wall layers: the cases written first, the
# build red without Layers.cpp. Three expectations were wrong and
# corrected: layers taking half the room each leave the tetrahedra
# between none (now four tenths each, a fifth between, and a second cut
# said after the first); a stale message from an earlier call ended
# addLayers and dualMesh early (each now asks the outside with a message
# of its own: a real fault the refusal case found); a prism whose top
# nodes move by different amounts has twisted sides, so its volume is
# its Jacobian's integral, as both prisms beside the twist agree, not a
# split of each face (9000.7577 by the split, 9000 exactly so). Then
# each rule broken, the tests run, restored:
#   a corner moved along its mean normal, not by every wall it is on: 2
#   cases red; the wall opposite not asked: the plate red; nothing
#   thinned where a tetrahedron turns over: the plate red (inverted);
#   the prisms upside down: 3 red; a face without layers not given the
#   layers' nodes: its case red;
#   a wall node not held to a face without layers, and the inside nodes
#   on such a face not sliding in it: both survived on the box (its ends
#   are square to its walls, so nothing moves across them) and are red
#   on the slanted block made for them.

# A core of cubes in a shell of tetrahedra, for a finite-volume solver:
# the box's 120 cubes by hand, the whole filling it, sound.
add_executable(test_hex_core test_hex_core.cpp)
target_link_libraries(test_hex_core PRIVATE gf_mesh gf_calculix)
target_compile_definitions(test_hex_core PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_BENCH_MODELS="${CMAKE_SOURCE_DIR}/tools/mesh-bench/models")
add_test(NAME a_core_of_cubes_fills_the_part_with_its_shell COMMAND test_hex_core)
# NEGATIVE CHECK, 2026-12-09: the_shell_around_a_core_has_no_row_of_
# points_crowded_against_the_front red on the fork without the 0.3 bound
# on new points (82.5 and 83.8 at most), green with it (67.6 and 64.8).
# The benchmark baseline written again for it: bracket 33450 to 33411
# cells (smallest dihedral 15.97 to 16.45); the other four the same.
# NEGATIVE CHECK, 2026-12-09: the_shell_around_a_core_is_optimised_after_
# netgen_recovers red on the fork without the release of fixed elements
# (87.3 and 87.2 at most), green with it (72.9 and 68.0); the benchmark's
# meshes the same either way.
# The benchmark baseline written again, 2026-12-23, for the wedge rule in
# measureWalls: bracket 33411 to 17248 cells (2.78 mm was measured into the
# corner of the rib's slope and its side; its walls are 8), duct 34866 to
# 29076 (4.57 into where the rod meets the pipe; the gap is 7). Smallest
# mean ratios 0.418 to 0.452 and 0.495 to 0.499; the other three the same.
# NEGATIVE CHECK, 2026-12-08 (review 2026-11-28):
# the_drawn_surface_is_the_parts_outside_and_not_the_cores_squares red
# without the split in Surface's outerFaces (area 4500 drawn against the
# box's 2200, 736 triangles on no face); green with it.
# NEGATIVE CHECKS, 2026-11-28, the core of cubes: the cases written first,
# red without the core (the recipe's hexCore unread). Measured, not a
# test's error: half a cube of clearance left the dogbone's shell too thin
# (non-orthogonality 82 at most against the tetrahedra's own 48); a cube
# clear gives 60, and the case now holds it under 70. Then each rule
# broken, the tests run, restored:
#   the core's triangles turned the wrong way: Netgen stops ("Illegal
#   position in Geomsearch"), the core refused, 2 cases red;
#   a cube's square not given as the two triangles that meet it: 2 red;
#   no clearance asked of the cubes: the dogbone's case red;
#   the mesh writer not asking whether a cube meets two triangles: the
#   deck case red;
#   Netgen's turn read from one triangle, probed from past it (as first
#   written): the ball's case grinds past ten minutes, killed (exit 124);
#   the surface's signed volume says out for every part tried, the probe
#   in for the ball and the pipe;
#   the cubes held still under wall layers: let move, the layers-with-a-
#   core case red. Survives, and rightly: the cells put back in another
#   order (a core is one solid, whose set holds every cell).
# NEGATIVE CHECKS, 2026-12-11, a finite-volume case in a study: test_setup's
# a_mesh_steps_finite_volume_case_is_checked_before_meshing red (4
# checks) before meshParameters knew it; test_study_run's
# a_mesh_runs_outputs_are_its_mesh_and_every_file_of_its_case red against
# a stub giving mesh.vtu alone; test_study's
# a_mesh_steps_finite_volume_case_is_chosen_from_properties aborted before
# the eleventh field; the window recording mesh.vtu alone: the
# walkthrough's a_studys_wall_layers_are_made_and_said_in_the_window red.
# NEGATIVE CHECKS, 2026-12-11, a case in metres (OpenFOAM's user guide
# 4.1.1.1: points are in metres; GridForge had written millimetres):
# test_dual_mesh's two cases through VTK's reader red with the scale
# stubbed to 1 (volume 6000, not 6e-6 m3; the box 10 mm, not 0.01).
# NEGATIVE CHECKS, 2026-12-11, a core in each solid (test_hex_core's
# each_solid_of_a_part_has_its_own_core): written first, red (the part
# refused, "a core of cubes is made in one solid"); every cube put in the
# first solid's set again: red, 27 times (the second box's cubes).
# NEGATIVE CHECKS, 2026-11-28, the dual with wall layers (its case in
# test_wall_layers, the reader's in test_dual_mesh, the CLI's): written
# first, red (unlinked). The first design (triangle prisms under the
# polyhedra, each triangle's quarters between) passed the box but on the
# duct left faces 91.5 degrees from square: the polyhedra are node-
# centred, the prisms were not; rebuilt as node columns. A middle missing
# from the prisms' sides then passed every area check: cells are now
# checked closed by their edges too (PolyQuality::openEdges), which was
# red on it. Then each rule broken, the tests run, restored:
#   the dual's fan without the middles it crosses; the levels between
#   layers not turned from one cell to the next; the wall under a column
#   not parted where its geometry faces change; no strips where the wall
#   meets a face without layers: each red in both cases.

# The Gmsh toolkit's job: Gmsh's entities found among GridForge's by their
# measures (never guessed), the script Gmsh is given, its mesh named as
# gf_mesh names its own.
add_executable(test_gmsh_job test_gmsh_job.cpp)
target_link_libraries(test_gmsh_job PRIVATE gf_gmsh)
target_compile_definitions(test_gmsh_job PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME gmshs_mesh_is_named_as_gridforge_numbers_the_geometry COMMAND test_gmsh_job)
# NEGATIVE CHECK, 2026-11-28, hexahedra under a finer face: hexahedra_are_
# refused_where_a_face_asks_smaller_than_their_cut red before the fix (4
# checks); gf-study then refuses the plate as hexahedra (exit 1, face 5,
# 0.5 against 5), which had made 8 hexahedra, one through its wall.

# The Gmsh toolkit as a user runs it, with Gmsh: nothing outside the job
# (Gmsh's own settings files in its home) reaches the mesh.
add_executable(test_gmsh_adapter test_gmsh_adapter.cpp)
target_link_libraries(test_gmsh_adapter PRIVATE gf_core)
target_compile_definitions(test_gmsh_adapter PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_STUDY="$<TARGET_FILE:gf-study>")
add_dependencies(test_gmsh_adapter gf-study gf-gmsh)
add_test(NAME gmshs_own_settings_do_not_reach_the_mesh COMMAND test_gmsh_adapter)
set_tests_properties(gmshs_own_settings_do_not_reach_the_mesh PROPERTIES SKIP_RETURN_CODE 77)
# NEGATIVE CHECK, 2026-12-11, hexahedra's shape (quality 1.2): test_mesh_
# quality's a_hexahedrons_shape_is_measured_by_its_corners red with the
# measure stubbed to a cube's (6 checks).
# NEGATIVE CHECK, 2026-12-11, Run Again in the window: the walkthrough's
# a_step_is_run_again_from_its_line_under_runs red before the action
# (not found), and red with --again not passed (no "mesh: run 2").
# NEGATIVE CHECKS, 2026-12-11, a group of solids and regions given to Gmsh:
# test_gmsh_job's a_solids_size_and_regions_of_space_are_given_to_gmsh_as_
# fields red (7 checks) while Gmsh refused them; the regions left out of
# the script: gmsh_meshes_a_studys_regions_at_their_own_size red (no
# tetrahedron in the ball, the slab's mean edge 5.3); the provenance
# line missing: red. The ball's bound calibrated by Gmsh 4.14 itself: the
# whole box at 0.75, mean edge 0.984.
# NEGATIVE CHECK, 2026-11-28, Gmsh's settings files: red before the fix
# (the box 10000 x 20000 x 30000, of VTK type 12: hexahedra);
# test_gmsh_job's a_mesh_of_other_elements_than_asked_is_refused red
# against a stub (2 checks). Gmsh 4.14 checked by hand first: a .gmshrc in
# HOME scales the mesh, and one in GMSH_HOME wins over HOME.
# NEGATIVE CHECKS, 2026-11-28, the Gmsh toolkit (test_gmsh_job, the
# box-gmsh-tet-tension, -hex-pressure and -hex-force cases of
# test_gmsh_to_ccx, and the cases added to test_mesher, test_deck_writer,
# test_outer_surface, test_mesh_quality and test_study): each written
# before its code and seen red against it (the geometry hand-off's 2
# cases, the deck writer's 3 on Gmsh's boxes, the quality's 4, the
# study's mesher case). Two test expectations were wrong and corrected:
# a 20-node hexahedron pushed sideways at a middle node does not fold
# (the Jacobian at the corner stays 0.125; past the quarter point along
# its side it does); VTK's reference wedge faces inward, so a cell type's
# reference element alone does not give a valid cell's sign. Then each
# rule broken, the tests run, restored:
#   alike faces not told apart by their owners: 3 job cases red;
#   alike within a tenth, not a millionth: the changed-face case red;
#   complete second order asked of Gmsh: 4 cases red (the scripts);
#   an 8-node face's force shared as a 4-node one's: the deck writer's
#   case and the force fixture red;
#   a quadratic edge not split at its middle: the naming case red (after
#   the case was made to chain every node on the edge; at first it saw
#   nothing);
#   hexahedron faces 1 and 2 swapped: the pressure fixture red, and ccx
#   on that deck puts the pressure on the opposite face (ux 0.0154 off);
#   one of an 8-node face's inner triangles turned over: the surface's
#   volume case red;
#   a linear cell's corners not checked, a quadratic node's sign ignored:
#   the inverted and folded cases red.

# Gmsh's meshes through CalculiX and back: hexahedra, prisms and
# tetrahedra of both orders written to a deck with their physical groups,
# solved by ccx 2.23 (fixtures box-gmsh-*), uniaxial tension by hand.
add_executable(test_gmsh_to_ccx test_gmsh_to_ccx.cpp)
target_link_libraries(test_gmsh_to_ccx PRIVATE gf_calculix gf_gmsh gf_mesh)
target_compile_definitions(test_gmsh_to_ccx PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME gmshs_meshes_solve_in_ccx_as_by_hand COMMAND test_gmsh_to_ccx)
# NEGATIVE CHECK, 2026-12-13: a file off Linux may differ in a number's
# last digits only (CellChecks.h, sameFileBody); with its tolerance opened
# to 1e-3 the case red at a number moved by 2e-10; green at 1e-12.
# NEGATIVE CHECKS, 2026-11-28: the six cases red before the writer took
# hexahedra and wedges (no fixtures yet, the hexahedron refused). One
# test expectation was wrong and corrected: the .frd keeps six digits, so
# a middle node read back from it sits up to 1e-4 from halfway, not 1e-9
# (CellChecks' misplacedCells took a tolerance). Then each order broken,
# the deck written and solved by ccx 2.23: a C3D6 not turned over, a C3D8
# upside down, a C3D20's and a C3D15's middles in the .frd's order: ccx
# stops on "nonpositive jacobian" each time; a C3D20 on one line: ccx
# refuses the line. The committed mesh case is red for each.

# Gmsh meshes: the .msh reader against files written by Gmsh 4.14.0, each
# a box with an answer known by hand (fixtures/gmsh/README.md).
add_executable(test_msh_reader test_msh_reader.cpp)
target_link_libraries(test_msh_reader PRIVATE gf_gmsh)
target_compile_definitions(test_msh_reader PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME msh_reader_reads_what_gmsh_wrote COMMAND test_msh_reader)

# The hand-off of a mesh to ParaView: one grid, physical groups as sets.
add_executable(test_mesh_handoff test_mesh_handoff.cpp)
target_link_libraries(test_mesh_handoff PRIVATE gf_gmsh)
target_compile_definitions(test_mesh_handoff PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME meshes_reach_paraview_with_their_groups COMMAND test_mesh_handoff)
# NEGATIVE CHECKS, 2026-11-17, .msh reader and mesh hand-off: the 18 cases
# written first, all red against stubs. Two test expectations were wrong
# and corrected against the files: the complete second-order file names
# its 9-node quadrangles (type 10) before its hexahedra; Gmsh writes ASCII
# coordinates to 16 digits, binary ones exactly. Then each rule broken,
# the tests run, restored:
#   tet10, hex20, prism15 middles in Gmsh's order; prism6 not mirrored;
#   tet4 mirrored; hex8 top and bottom swapped: the cell case red, each
#   (prism15 mirrored as prism6 is: volume -6000, VTK's quadratic wedge
#   faces the other way from its linear one);
#   groups of lower dimension as element sets too; groups looked up by
#   tag without their dimension; sets by descending tag; element sets
#   before node sets; unnamed groups as "Physical Surface 77": the set
#   cases red;
#   binary y and z swapped; binary sizes read as 4 bytes; node
#   coordinates read before the tags: the binary and reader cases red;
#   $Comments refused, not passed over: that case red;
#   the element's entity dimension unchecked: survived at first (no
#   fixture had it wrong); a block said to lie on a surface added, now red.
# Opened in ParaView 6.2.0 (Flatpak pvpython), 2026-11-17: all seven boxes,
# bounds 10 x 20 x 30, the assembly with Model, NodeSets (Solid, Fixed,
# Pulled, PhysicalSurface77, Edge, Origin), ElementSets (Solid).

# gf_mesh: STEP geometry meshed through Netgen, each fixture with an
# answer known without a mesher (fixtures/step/README.md).
# NEGATIVE CHECK (2026-12-10): recipeFrom not reading sizeFromScale:
# a_recipe_goes_to_a_toolkit_and_back_whole red.
add_executable(test_mesher test_mesher.cpp)
target_link_libraries(test_mesher PRIVATE gf_mesh)
target_compile_definitions(test_mesher PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME geometry_is_meshed_the_same_every_time COMMAND test_mesher)
# NEGATIVE CHECK, 2026-12-26: a_wall_thin_on_one_side_is_made_fine_on_that_side_only:
# gf-study built from the code before (515f387) made 529506 elements of the
# same tube at the same recipe, over the case's 120000; 54771 after. The test
# itself was not built against the code before.
# NEGATIVE CHECK, 2026-12-10: a_solid_can_be_meshed_finer_than_the_rest red
# on the fork without its two fixes to a solid's size (MaxHDomain counting
# from 0; one domain not given it): the box asked 2 at 10, 3636 tetrahedra
# against 4729 at 2 throughout; the last of two boxes 4201 against 4745.
# Green with them: 4660 and 4559. Its recipe fields red before they were.

# NEGATIVE CHECKS, 2026-12-24, found by meshing a thousand made parts:
# a_shafts_small_shoulder_is_meshed red at 8, 6 and 4 without measureNarrow
# ("face 3 could not be covered with triangles"); a face 0.0001 mm wide ended
# the program in Netgen's volume meshing ("double free or corruption"), which
# went on though the face was uncovered: a_sliver_of_a_face_is_said_and_
# never_ends_the_program.
# solids_that_nearly_touch_are_named red before join() looked for them.

# NEGATIVE CHECK, 2026-12-24: a_round_part_made_finer_is_finer red while
# Netgen's curvature safety was 2 whatever `finer` said (a ball: 106 elements
# at 1 and at 1.5). test_convergence's meshes_too_alike_give_no_verdict
# written with it: three equal values on one mesh had been "the same on all
# three meshes", and settled.
# NEGATIVE CHECK, 2026-12-24: a_folded_element_is_mended_with_those_around_it
# red with Netgen at 9da790fb, which mended each folded element on its own
# ("1 still folded"). Found by meshing 600 made round parts: 7 had one.

# Our Netgen fork's RepairSecondOrder on quadratic tetrahedra made by hand
# and folded on purpose: the same on every machine, where whether a
# part's mesh folds is not (the ring folded one here, none on CI).
# Sizes from a solve's stress error (mesh/ResultsSizes), held to hand-made
# tetrahedra and to the box remeshed from a made-up error.
# NEGATIVE CHECK (2026-12-10): the exponent 1 made a half (as if
# quadratic stresses fell as h squared): 9 checks red; no quarter floor: 1
# red; coarsening where under the target: 7 red; the first time point's
# error only: 2 red; ccx's error not weighed by von Mises: 1 red; the
# peak a fixed 100: 3 red; linear tetrahedra not refused: 2 red; the
# results left out of Netgen's size field: the box's corner stays at
# 6.465 (red).
add_executable(test_sizes_from_results test_sizes_from_results.cpp)
target_link_libraries(test_sizes_from_results PRIVATE gf_mesh)
target_compile_definitions(test_sizes_from_results PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME sizes_follow_a_solves_stress_error COMMAND test_sizes_from_results)

add_executable(test_second_order_repair test_second_order_repair.cpp)
target_link_libraries(test_second_order_repair PRIVATE gf_mesh nglib ngcore)
add_test(NAME a_folded_quadratic_element_is_mended COMMAND test_second_order_repair)
# NEGATIVE CHECKS, 2026-12-09: the fork's draw-in at once to straight (no
# steps): red (moved 0.5657, not 0.75 of it); no draw-in at all: red
# (still folded, by GridForge's Quality). The ring test had required a
# fold, and CI's machine meshed the ring with none: red there, so the
# repair is held here instead.
# NEGATIVE CHECKS, 2026-11-17, gf_mesh: the 12 cases written first, all red
# against a stub (20 checks). Two expectations were wrong and corrected
# against the meshes: Netgen's size is a target, not a bound (the box's
# longest edge at 3 is 6.1; the case now asks that half the size give
# about eight times the cells); the dogbone's R30 transitions are concave,
# so straight edges gain volume (+3.2e-4), not lose it. Then each rule
# broken, the tests run, restored:
#   tet4 not turned: the box, size, dogbone and solids cases red;
#   tet10 middles in Netgen's order: both quadratic cases red;
#   solids numbered backwards: the solids case red;
#   order 2 not made: crashed (a 4-node cell read as 10); the quadratic
#     cases now stop when the cells are not quadratic, and are red;
#   faces numbered one off: survived at first (every face was still a
#     plane of the box); each face is now held to its plane in
#     OpenCASCADE's order, as Gmsh 4.14 lists it, and the case is red;
#   the recipe's size ignored: the size case red;
#   a size of 0 accepted: that case red.
# Found in ParaView, not by a test first: Netgen keeps points no element
# uses (the dogbone's four arc centres, y = -35 and 35). The case
# every_node_handed_on_belongs_to_an_element was written, seen red, then
# the points were left out.
# Opened in ParaView 6.2.0 (Flatpak, VTK's HDF reader), 2026-11-17: the
# dogbone (0 to 150, -10 to 10, 0 to 4; 6292 quadratic tetrahedra) and the
# two boxes, with the assembly Model, NodeSets (Solid1.., Face1..),
# ElementSets (Solid1..).
# NEGATIVE CHECKS, 2026-11-17, joining touching solids: the 3 cases
# written first, red (the two boxes shared only some nodes where they
# touch: 258 nodes at x = 10, at 217 places; overlapping boxes meshed
# without a word). Then each rule broken, the tests run, restored:
#   the solids not joined: both touching cases red;
#   overlap not checked: the overlap case red;
#   solids named backwards after joining: the solids case red;
#   shared faces not counted: the face-set case red (its provenance).
# The benchmark's two parts (tools/mesh-bench, block and cylinder, R12
# contact disk), order 2 at 2 mm: 27767 nodes at 27767 places; outside
# area 8659.90 against OpenCASCADE's 8661.95 (straight facets, -0.02 %);
# every mesher in the study left the contact face inside it (+10.3 %).

# The mesh quality report: tetrahedra with measures known by hand, then
# gf_mesh's meshes.
# The mesh's outer surface, each triangle on its geometry face: the box's
# six faces have areas known without a mesher (fixtures/step/README.md).
add_executable(test_outer_surface test_outer_surface.cpp)
target_link_libraries(test_outer_surface PRIVATE gf_mesh gf_gmsh VTK::FiltersGeneral VTK::CommonTransforms)
target_compile_definitions(test_outer_surface PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME the_outer_surface_knows_its_geometry_faces COMMAND test_outer_surface)
# NEGATIVE CHECK, 2026-12-30: a_round_face_gives_its_axis_however_it_lies red with
# the torus's search started from other sides, before a cylinder was held against
# the face's own size: one of radius 41740 taken for it, 1.2 mm off (first seen in
# the Windows ports run).
# NEGATIVE CHECK, 2026-12-08: each_triangle_is_on_the_face_the_mesh_says
# red before Surface and Boundary took the mesh's side faces (every side
# of the hand-made tetrahedron drawn as face 1; Boundary refused it, its
# neighbours not settling which face).
# NEGATIVE CHECK, 2026-11-17: red against a stub returning an empty surface
# (8 checks). The flat-face check at first compared coordinates exactly;
# loosened to 1e-9 mm before the first run, not after a failure.
# NEGATIVE CHECKS, 2026-11-18, normals and centres: the 2 cases red against
# stubs. Then curved faces not refused; faces facing apart not refused;
# the centre not weighted by area: each red. The dogbone's 4 curved and 10
# flat faces are counted from its STEP file (CYLINDRICAL_SURFACE, PLANE).
# NEGATIVE CHECKS, 2026-11-18, the geometry's edges: the 2 cases red
# against stubs. Then quadratic segments not split at their middle node
# (green at first: straight edges cannot tell; a count added, now red);
# curved edges given a direction: each red. Every segment Netgen lists
# kept, duplicates and all: green, as Netgen's list holds each once; the
# set stays, and its comment says so instead of a guess.

# What the window draws for a step's supports and loads.
add_executable(test_markers test_markers.cpp)
target_link_libraries(test_markers PRIVATE gf_gui)
target_compile_definitions(test_markers PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME supports_and_loads_are_drawn_where_and_how_they_act COMMAND test_markers)
# NEGATIVE CHECKS, 2026-12-27, parts hidden and ceramic poled in the window, each seen red:
# a joined face shown whoever is hidden, or facing into the part seen, and an edge two faces
# share drawn twice (test_outer_surface); a face nobody sees given an arrow, a solid poled twice
# (test_markers); a pick kept on a face no longer seen, the last part hidden too, a face poled
# the wrong way, steel offered a poling (test_main_window_walkthrough). Not caught: the click's
# locator kept from before a part was hidden; the right face was still found.
# The same day, the tree's menu and drops, each seen red: a material renamed or deleted but left
# on its solids, the menu for the item chosen before, Delete offered for the geometry, any
# folder taken for a study.
# NEGATIVE CHECKS, 2026-11-18, markers: the 2 cases red against a stub.
# Then each rule broken, the test run, restored: cones not into the solid;
# arrows always out of the faces; a pressure drawn outward; a fixed support
# drawn with one cone: each red.
# NEGATIVE CHECK, 2026-11-18, the nearest edge: red against a stub; then a
# segment's ends ignored (measured to its line): red.

add_executable(test_mesh_quality test_mesh_quality.cpp)
target_link_libraries(test_mesh_quality PRIVATE gf_mesh gf_gmsh)
target_compile_definitions(test_mesh_quality PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME mesh_quality_is_measured_as_by_hand COMMAND test_mesh_quality)
# NEGATIVE CHECKS, 2026-11-17, mesh quality: the 10 cases written first,
# all red against a stub (45 checks). Then each rule broken, the tests
# run, restored:
#   a flat tetrahedron not inverted; the orientation reversed; the mean
#   ratio's exponent 1/3; the dihedral angle taken between the normals;
#   the quadratic shape gradients wrong; the worst cells reversed; the
#   element id ignored: each red;
#   the centre's Jacobian not checked: survived at first (every folded
#   fixture folded at a node too); a tetrahedron folded only at its
#   centre (middle nodes 1.2 of the way to it: +0.28 at the nodes, -0.008
#   at the centre, solved for beforehand) is now red;
#   below 0.3 counted at 0.1: survived at first (the poor fixture was
#   below both); one at 0.19 added, now red.
# Against the benchmark's own referee (tools/mesh-bench/evaluate.py,
# numpy), on Netgen's dogbone at 2 mm: 6292 tetrahedra, mean ratio
# 0.61743259526 at worst and 0.88238374856 on average, smallest dihedral
# 26.989832 degrees, the same to 11 digits (and the same mesh as the
# released Netgen 6.2.2608 made in the study).

# The meshing study's benchmark, kept as a test: the five models at the
# study's sizes, quadratic, against OpenCASCADE's volumes and areas and
# the committed baseline (tools/mesh-bench/gridforge-baseline.json). The
# table is printed and written to mesher-benchmark.json here.
add_executable(test_mesher_benchmark test_mesher_benchmark.cpp)
target_link_libraries(test_mesher_benchmark PRIVATE gf_mesh)
target_compile_definitions(test_mesher_benchmark PRIVATE
    GF_BENCH="${CMAKE_SOURCE_DIR}/tools/mesh-bench")
add_test(NAME the_mesher_holds_the_benchmark COMMAND test_mesher_benchmark)
# NEGATIVE CHECKS, 2026-12-09, a failed mesh names its faces: before
# whyNetgenFailed, red ("Netgen could not mesh shell.step" alone); with it
# but Netgen's warnings on, red (" WARNING: Intersecting elements 45 and
# 150" printed); with them off but the fork's cerr in MeshVolume, red
# ("Meshing of domain 1 failed with error: ..."). The faces whose own
# surface meshing fails (Netgen's facemeshstatus) are named by the same
# code, but no file that does that has been found to test it.
# NEGATIVE CHECKS, 2026-12-09, folded quadratic elements: without
# RepairSecondOrder, the torus red at both recipes (1 folded each, no
# "second order:" line). gf_mesh's Quality, written apart in VTK's order,
# is the judge of the fork's own criterion.
# NEGATIVE CHECKS, 2026-12-09, size regions: the recipe's regions read
# and said but not given to Netgen: red (no tetrahedron centred in the
# ball, the slab's mean edge 6.4 against 1). The field at the region's
# size inside and none outside (no grading out): the ball, at the size
# tree's middle, still found (0.92), the slab at the box's end missed
# (5.8): the grading outside is what leads the sampler to a region.
# 2026-12-09, Netgen pinned at cf0b2238 (from 7420b2f9): the five models'
# meshes identical (their hashes held), so the baseline stands.
# NEGATIVE CHECKS, 2026-11-17, benchmark: the baseline raised by hand
# (dogbone's worst mean ratio +0.1, bracket's outside error a tenth): both
# red; the solids not joined: the two parts red (outside +10.3 %, as every
# mesher in the study); quadratic middle nodes misordered: every model
# red (folded, volume). First run (2026-11-17) against the study's
# Netgen 6.2.2608 numbers: the same cells for the four single solids
# (6292, 13304, 55862, 29140) and the same curved volume errors; the two
# parts, now joined, 7877 cells and outside -0.05 % (straight facets).
# NEGATIVE CHECKS, 2026-11-18, thin walls: before measureWalls, the plate
# case red (no "face thickness"); with face sizes alone, red at 2514 of
# 2568 tetrahedra spanning the plate; with points at half the thickness,
# red at 2653 of 2689 (Netgen spans 2h); at a third, 420 of 12003. Without
# the width rule, the 10 mm box at 5 was made finer: red. recipeFrom, the
# field and its check, and --through-wall each red before their code.
# The benchmark baseline written again for it: thinwall 55862 to 665268
# cells (worst mean ratio 0.276 to 0.404), dogbone 6292 to 24184, bracket
# 13304 to 33283, duct 29140 to 34839; twoparts the same.
# 2026-11-18, the maths: with glibc's FMA routines hidden
# (GLIBC_TUNABLES=glibc.cpu.hwcaps=-AVX2,-FMA,-FMA4), four of the five
# benchmark meshes moved here (the cells the same, the nodes not); the
# flat-walled one did not. The benchmark now runs itself again with those
# plain routines on every machine, and its hashes are written under them.
# NEGATIVE CHECK, 2026-11-18, the mesh hash: one character of the
# dogbone's committed hash changed, red ("the mesh is not the committed
# one"); two runs here gave the same five hashes.

# gf-study mesh: a STEP in, one .vtkhdf out with its solids and faces as
# sets, said on the terminal.
add_test(NAME cli_meshes_a_step_with_its_solids_and_faces_as_sets
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 3 --order 2
            -o ${CMAKE_CURRENT_BINARY_DIR}/mesh-out)
set_tests_properties(cli_meshes_a_step_with_its_solids_and_faces_as_sets PROPERTIES
    PASS_REGULAR_EXPRESSION "wrote [^\n]*mesh-out/box\\.vtkhdf \\(a mesh: [0-9]+ nodes, [0-9]+ elements, 8 sets from its solids and faces\\)\n  mesher: Netgen .*quality \\([^\n]*mesh-out/box\\.quality\\.json\\):\n  ready for a solver: no inverted or folded elements\n  [0-9]+ tetrahedra; mean ratio 0\\.[0-9]+ at worst")
add_test(NAME cli_mesh_without_a_size_is_refused
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step)
set_tests_properties(cli_mesh_without_a_size_is_refused PROPERTIES PASS_REGULAR_EXPRESSION "gf-study: mesh needs --size, the largest element edge")

# gf-study mesh --through-wall: the thin wall's faces made finer by
# default, said; 0 leaves them to Netgen alone; a number it cannot be,
# refused.
add_test(NAME cli_makes_a_thin_wall_finer_and_says_so
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/plate.step --size 5
            -o ${CMAKE_CURRENT_BINARY_DIR}/thin-out)
set_tests_properties(cli_makes_a_thin_wall_finer_and_says_so PROPERTIES
    PASS_REGULAR_EXPRESSION "recipe: largest element 5, order 1, 2 elements through a wall\n[^\n]*\n[^\n]*\n  thin walls: 2 faces 1\.5 thick, sized 0\.5 for 2 elements through")
add_test(NAME cli_through_wall_0_leaves_a_thin_wall_alone
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/plate.step --size 5 --through-wall 0
            -o ${CMAKE_CURRENT_BINARY_DIR}/thin-off)
set_tests_properties(cli_through_wall_0_leaves_a_thin_wall_alone PROPERTIES
    PASS_REGULAR_EXPRESSION "recipe: largest element 5, order 1, no elements added through thin walls"
    FAIL_REGULAR_EXPRESSION "thin walls:")
# A long thin part's walls are measured with as many points as they need: a
# meter of pipe took 20 GB and gave no mesh (review 2026-12-26).
add_test(NAME cli_a_long_rod_asks_for_few_size_points
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/rod.step --size 10
            -o ${CMAKE_CURRENT_BINARY_DIR}/rod-out)
set_tests_properties(cli_a_long_rod_asks_for_few_size_points PROPERTIES ENVIRONMENT "GF_MESH_TRACE=1"
    PASS_REGULAR_EXPRESSION "trace: walls 3 faces, [0-9][0-9]?[0-9]?[0-9]?[0-9]? points")
# A size a thousand times too small is said, not begun (review 2026-12-26).
add_test(NAME cli_refuses_a_mesh_of_billions
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 0.02
            -o ${CMAKE_CURRENT_BINARY_DIR}/billions-out)
set_tests_properties(cli_refuses_a_mesh_of_billions PROPERTIES TIMEOUT 60
    PASS_REGULAR_EXPRESSION "box\\.step asks for about [0-9]+ million elements, more than GridForge begins \\(50 million\\): the largest element, 0\\.02, is too small")
# GF_MESH_TRACE: a fingerprint after each of the mesher's stages, to find
# where two machines' meshes of the same study part.
# (Without GF_MESH_TRACE no trace line is written: the test red.)
add_test(NAME cli_traces_the_meshers_stages
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5
            -o ${CMAKE_CURRENT_BINARY_DIR}/trace-out)
set_tests_properties(cli_traces_the_meshers_stages PROPERTIES ENVIRONMENT "GF_MESH_TRACE=1"
    PASS_REGULAR_EXPRESSION "trace: walls 6 faces, 0 points, [0-9a-f]+\ntrace: edges [^\n]*\ntrace: surface [^\n]*\ntrace: volume [^\n]*\ntrace: optimised [^\n]*[0-9a-f]+\n")
add_test(NAME cli_through_wall_not_a_whole_number_is_refused
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --through-wall 1.5)
set_tests_properties(cli_through_wall_not_a_whole_number_is_refused PROPERTIES PASS_REGULAR_EXPRESSION "gf-study: --through-wall is a whole number, 0 or more \\(0: none added\\), not 1\\.5")

# gf-study --size-from and --target-error: only together, the target a
# number, and not for a command that does not mesh by them.
# NEGATIVE CHECK (2026-12-10): sizeFromOnto returning true without the
# target: cli_size_from_without_a_target_is_refused red; without the
# number check: cli_target_error_not_a_number_is_refused red; "size-from"
# added to converge's options: cli_converge_refuses_size_from red.
add_test(NAME cli_size_from_without_a_target_is_refused
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --size-from results.vtkhdf)
set_tests_properties(cli_size_from_without_a_target_is_refused PROPERTIES
    PASS_REGULAR_EXPRESSION "--size-from \\(an earlier solve's results\\) and --target-error \\(in percent\\) go together")
# NEGATIVE CHECK, 2026-12-26: a foam fitted without a window: red with the terms asked for not
# passed on, and with one of --study and --name taken alone.
add_test(NAME cli_fits_a_foam_to_its_compression_test
    COMMAND gf-study fit-foam ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/foam-test/pressed.csv)
set_tests_properties(cli_fits_a_foam_to_its_compression_test PROPERTIES
    PASS_REGULAR_EXPRESSION "^mu 0\\.(5000|4999)[0-9]*, alpha (2|2\\.000[0-9]*|1\\.999[0-9]*), nu 0[\r\n]+1 term")
add_test(NAME cli_fits_a_foam_by_as_many_terms_as_asked
    COMMAND gf-study fit-foam ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/foam-test/pressed.csv --terms 2)
set_tests_properties(cli_fits_a_foam_by_as_many_terms_as_asked PROPERTIES PASS_REGULAR_EXPRESSION "[\r\n]2 terms")
add_test(NAME cli_a_fitted_foam_needs_a_name_in_its_study
    COMMAND gf-study fit-foam ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/foam-test/pressed.csv --study somewhere)
set_tests_properties(cli_a_fitted_foam_needs_a_name_in_its_study PROPERTIES
    PASS_REGULAR_EXPRESSION "--study \\(the study to add the foam to\\) and --name \\(what to call it\\) go together")
add_test(NAME cli_target_error_not_a_number_is_refused
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --size-from results.vtkhdf
            --target-error five)
set_tests_properties(cli_target_error_not_a_number_is_refused PROPERTIES
    PASS_REGULAR_EXPRESSION "--target-error is a percentage, not five")
add_test(NAME cli_converge_refuses_size_from
    COMMAND gf-study converge setup.json part.step --size-from results.vtkhdf --target-error 5)
set_tests_properties(cli_converge_refuses_size_from PROPERTIES
    PASS_REGULAR_EXPRESSION "--size-from is not an option of converge; it is for mesh, deck, solve")

# gf-study solve: the job written, the CalculiX toolkit found by its
# manifest and run (with the stand-in ccx), its progress shown.
# gf-study converge: three meshes, each finer by the ratio, three solves
# and the verdict. The stand-in ccx replays the same results whatever the
# mesh, so the values cannot move: "the same on all three meshes". What
# real ccx gives is in examples/dogbone-bend/README.md.
# gf-study solve says progress and the toolkit's own words; the solver's
# residual at each iteration only with --verbose (box-plastic replayed:
# its 50 increments' residuals in its job.cvg) (CRM 661's 52 increments
# gave 104 such lines, 2026-11-19). The adapter's info lines stay.
add_test(NAME cli_solve_keeps_the_residuals_for_verbose
    COMMAND gf-study solve ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-plastic/tension.json
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --order 2
            -o ${CMAKE_CURRENT_BINARY_DIR}/solve-quiet)
set_tests_properties(cli_solve_keeps_the_residuals_for_verbose PROPERTIES
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-plastic"
    PASS_REGULAR_EXPRESSION "100%  step 1, increment 50\n.*info: ccx finished; reading its results"
    FAIL_REGULAR_EXPRESSION "force residual")
add_test(NAME cli_solve_says_the_residuals_when_verbose
    COMMAND gf-study solve ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-plastic/tension.json
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --order 2 --verbose
            -o ${CMAKE_CURRENT_BINARY_DIR}/solve-verbose)
set_tests_properties(cli_solve_says_the_residuals_when_verbose PROPERTIES
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-plastic"
    PASS_REGULAR_EXPRESSION "force residual: ")
# NEGATIVE CHECKS, 2026-11-19, a quiet solve: both written first against
# box-setup's replay, whose one residual line... was none: the quiet case
# passed for nothing, so both moved to box-plastic's 50 increments; then
# both red (the residuals printed always; --verbose unknown). The
# adapter's case (the_adapter_says_what_it_does_after_ccx) red before
# its two lines.

# gf-study --refine: a group of faces meshed finer, said in the mesh's
# provenance; a group not there refused.
add_test(NAME cli_meshes_a_group_finer_when_asked
    COMMAND sh -c "\"$1\" deck \"$2/calculix/box-setup/tension.json\" \"$2/step/box.step\" --size 5 --refine Pulled=1 -o \"$3\" && grep -q '^\\*\\* finer faces: face 2 at 1$' \"$3/mesh.inp\""
            refine $<TARGET_FILE:gf-study> ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${CMAKE_CURRENT_BINARY_DIR}/refine-out)
add_test(NAME cli_refuses_to_refine_a_group_not_there
    COMMAND gf-study deck ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-setup/tension.json
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --refine Nope=1 -o ${CMAKE_CURRENT_BINARY_DIR}/refine-no)
set_tests_properties(cli_refuses_to_refine_a_group_not_there PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: the mesh's refine: no group \"Nope\"")

# gf-study compare: the solve's results (cli_solves_a_setup_through_its_
# toolkit's) beside a MatterSense curve. The words are what is checked here;
# the arithmetic is test_test_curve's. A gauge not given is refused.
add_test(NAME cli_sets_a_measured_curve_beside_the_predicted
    COMMAND gf-study compare ${CMAKE_CURRENT_BINARY_DIR}/solve-out/results/results.vtkhdf
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tensense/Zx3.vtp --force-on Pulled --gauge "2,10,15;8,10,15"
            --times 4 -o ${CMAKE_CURRENT_BINARY_DIR}/compare-out.csv)
set_tests_properties(cli_sets_a_measured_curve_beside_the_predicted PROPERTIES
    DEPENDS cli_solves_a_setup_through_its_toolkit
    PASS_REGULAR_EXPRESSION "measured: Zx3\\.vtp \\(MatterSense's analyzed curve\\), its strains counted from -0\\.0226 %, where its elastic line has no force\npredicted: results\\.vtkhdf, the force on Pulled, an extensometer of 6 from \\(2, 10, 15\\), its force times 4 \\(the model is 1/4 of the test piece\\)\npredicted against measured, at 1 strain [^\n]*\nwrote [^\n]*compare-out\\.csv")
# A camera's field likewise: SurView's of its synthetic tension, a face of the
# box; the arithmetic is test_field_compare's.
add_test(NAME cli_sets_a_measured_field_beside_the_predicted
    COMMAND gf-study compare ${CMAKE_CURRENT_BINARY_DIR}/solve-out/results/results.vtkhdf
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/field/surview-tension.vtu --seen-on Bottom
            --landmarks "left=0,10,0;right=10,10,0" --time 1 -o ${CMAKE_CURRENT_BINARY_DIR}/compare-out.vtu)
set_tests_properties(cli_sets_a_measured_field_beside_the_predicted PROPERTIES
    DEPENDS cli_solves_a_setup_through_its_toolkit
    PASS_REGULAR_EXPRESSION "measured: surview-tension\\.vtu, frame 1\n.*measured against predicted at [0-9]+ points.*\nwrote [^\n]*compare-out\\.vtu")
add_test(NAME cli_refuses_a_field_without_its_landmarks
    COMMAND gf-study compare ${CMAKE_CURRENT_BINARY_DIR}/solve-out/results/results.vtkhdf
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/field/surview-tension.vtu --seen-on Bottom --landmarks "left=0,10,0")
set_tests_properties(cli_refuses_a_field_without_its_landmarks PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: compare with a camera's field needs --seen-on GROUP")
add_test(NAME cli_refuses_a_comparison_without_its_gauge
    COMMAND gf-study compare ${CMAKE_CURRENT_BINARY_DIR}/solve-out/results/results.vtkhdf
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/tensense/Zx3.vtp --force-on Pulled)
set_tests_properties(cli_refuses_a_comparison_without_its_gauge PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: compare needs --force-on GROUP and --gauge")

add_test(NAME cli_checks_the_results_against_the_mesh
    COMMAND gf-study converge ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-setup/tension.json
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 10 --ratio 1.5
            -o ${CMAKE_CURRENT_BINARY_DIR}/converge-out)
set_tests_properties(cli_checks_the_results_against_the_mesh PROPERTIES
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-setup"
    PASS_REGULAR_EXPRESSION "mesh 1 of 3: every size over 1\n.*mesh 2 of 3: every size over 1\\.5\n.*mesh 3 of 3: every size over 2\\.25\n.*mesh convergence \\(ratio 1\\.5; Celik et al\\. 2008, grid convergence index\\):\n.*  largest displacement: [0-9.e-]+ mm on the finest mesh; the same on all three meshes\n.*wrote [^\n]*converge-out/convergence\\.json")
# NEGATIVE CHECKS, 2026-12-23, heat made inside: test_calculix_adapter's
# heat_made_inside_leaves_whole_through_the_held_face red with ccx's RFL
# alone (-1557.6 mW for the ball's 2000). test_deck_writer's power and
# test_load_choice's heat source written first, red until each was right.
# A heat study has no displacement: its temperatures and the heat through
# its held faces are compared (the stand-in gives column-heat's, 120 to 40
# degrees C, on every mesh). Red, 2026-12-23, as "largest displacement -1 mm".
add_test(NAME cli_checks_a_heat_study_by_its_temperatures
    COMMAND gf-study converge ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/column-heat
            -o ${CMAKE_CURRENT_BINARY_DIR}/converge-heat-out)
set_tests_properties(cli_checks_a_heat_study_by_its_temperatures PROPERTIES
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/column-heat;FAKE_CCX_JOB=heat"
    PASS_REGULAR_EXPRESSION "\n  hottest less coldest: 80 K on the finest mesh. the same on all three meshes\n"
    FAIL_REGULAR_EXPRESSION "displacement")
# NEGATIVE CHECKS, 2026-12-24, heat over time: test_deck_writer and
# test_mesh_to_ccx red with no longest step given to ccx;
# test_calculix_adapter's warming column with the first time's heat in every
# row, and with ccx's force residual said for its heat; the walls' push with an
# average over the nodes instead of the volume; the walkthrough's warming column
# with its table left in kelvin; test_deck_writer with a face at a temperature
# asked for where heat alone warms the part.
# Loads by a table, the same day: test_deck_writer and test_mesh_to_ccx red with
# the amplitudes left off their cards; test_setup with the second round of what
# repeats not gone through, and with a peak within one step let by; the
# walkthrough with the table's degrees Celsius written as kelvin.
# Radiation, the same day: test_mesh_to_ccx's balance red with the fourth powers
# made plain differences; test_deck_writer with the search started cold, and with
# the balance used for a thermal stress step; test_calculix_adapter with ccx's
# giving up passed on without what to do; the walkthrough with the temperature
# around it not written.
# Values by temperature, the same day: test_mesh_to_ccx and test_deck_writer red
# with ZERO at the start temperature, and with one line for a table; test_job
# with the one value written for the table; the walkthrough with degrees C
# written as kelvin.
# From a steady state, the same day: ccx itself stopped on column-settled's deck
# without its energy asked for; test_calculix_adapter's cooling column red with
# ccx's own running time left on, and test_deck_writer with the steady state's
# heat not dropped.
# Over time: by its average rise at the end and the heat then going in, not by
# how far apart its last temperatures are.
add_test(NAME cli_checks_a_warming_study_by_what_it_took_up
    COMMAND gf-study converge ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/column-warming
            -o ${CMAKE_CURRENT_BINARY_DIR}/converge-warming-out)
set_tests_properties(cli_checks_a_warming_study_by_what_it_took_up PROPERTIES
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/column-warming;FAKE_CCX_JOB=warming"
    PASS_REGULAR_EXPRESSION "\n  average temperature's rise: 85[^\n]*\n  heat in at Base, at the end: [^\n]*\n  the time step was 20 s on every mesh"
    FAIL_REGULAR_EXPRESSION "hottest less coldest")
# A mode's size is arbitrary, so its largest movement is no result to compare:
# the frequencies are, and the buckling factors. Red, 2026-12-23, as "largest
# displacement" (review).
foreach(gf_kind ring buckle)
    if(gf_kind STREQUAL ring)
        set(gf_from column-frequency)
        set(gf_said "natural frequency 1: 209\\.26 Hz on the finest mesh. the same on all three meshes\n.*natural frequency 3: 1296\\.7 Hz")
    else()
        set(gf_from column-buckle)
        set(gf_said "buckling factor 1: 10814  on the finest mesh. the same on all three meshes\n")
    endif()
    add_test(NAME cli_checks_a_${gf_kind}_study_by_its_modes
        COMMAND gf-study converge ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/column-${gf_kind}
                -o ${CMAKE_CURRENT_BINARY_DIR}/converge-${gf_kind}-out)
    set_tests_properties(cli_checks_a_${gf_kind}_study_by_its_modes PROPERTIES
        ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/${gf_from};FAKE_CCX_JOB=${gf_kind}"
        PASS_REGULAR_EXPRESSION "${gf_said}"
        FAIL_REGULAR_EXPRESSION "displacement")
endforeach()
# Faults of the command line found in review, each red first (2026-12-23):
# a ratio of inf meshed at size 0; the study under -o, whose own inputs were
# then deleted (here a copy made for this test); run called no
# command when its study was not given.
add_test(NAME cli_refuses_an_infinite_convergence_ratio
    COMMAND gf-study converge ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/column-heat --ratio inf
            -o ${CMAKE_CURRENT_BINARY_DIR}/converge-inf)
set_tests_properties(cli_refuses_an_infinite_convergence_ratio PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: --ratio is 1.3 or more, not inf")
add_test(NAME cli_says_what_a_command_takes
    COMMAND gf-study run)
set_tests_properties(cli_says_what_a_command_takes PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: run takes other arguments than were given"
    FAIL_REGULAR_EXPRESSION "not a command")
set(gf_nested ${CMAKE_CURRENT_BINARY_DIR}/converge-nested)
add_test(NAME cli_nested_study_copied
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/column-heat ${gf_nested}/mesh-1)
set_tests_properties(cli_nested_study_copied PROPERTIES FIXTURES_SETUP gf_nested_study)
add_test(NAME cli_refuses_a_convergence_check_over_its_own_study
    COMMAND gf-study converge ${gf_nested}/mesh-1 -o ${gf_nested})
set_tests_properties(cli_refuses_a_convergence_check_over_its_own_study PROPERTIES
    FIXTURES_REQUIRED gf_nested_study
    PASS_REGULAR_EXPRESSION "gf-study: converge writes its studies there. -o is a folder the study does not lie in")

add_test(NAME cli_refuses_a_convergence_ratio_below_1_3
    COMMAND gf-study converge ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-setup/tension.json
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 10 --ratio 1.1 -o ${CMAKE_CURRENT_BINARY_DIR}/converge-no)
set_tests_properties(cli_refuses_a_convergence_ratio_below_1_3 PROPERTIES PASS_REGULAR_EXPRESSION "gf-study: --ratio is 1\\.3 or more, not 1\\.1")

add_test(NAME cli_refuses_a_convergence_check_inside_its_own_study
    COMMAND gf-study converge ${CMAKE_SOURCE_DIR}/examples/pipe-flow -o ${CMAKE_SOURCE_DIR}/examples/pipe-flow/check)
set_tests_properties(cli_refuses_a_convergence_check_inside_its_own_study PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: converge copies the study. -o is a folder outside it")

# Options a command does not take are refused by name, never dropped
# (review 2026-11-28: --refine on mesh, layer options without --layers,
# --apart on deck, geometry's sizes all went without a word).
add_test(NAME cli_refuses_an_option_its_command_does_not_take
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 10 --refine Back=1
            -o ${CMAKE_CURRENT_BINARY_DIR}/option-out)
set_tests_properties(cli_refuses_an_option_its_command_does_not_take PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: --refine is not an option of mesh; it is for deck, solve, converge")
add_test(NAME cli_refuses_layer_options_without_the_layers
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 10 --growth 1.3
            -o ${CMAKE_CURRENT_BINARY_DIR}/growth-out)
set_tests_properties(cli_refuses_layer_options_without_the_layers PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: --growth is for wall layers; name their walls with --layers")
add_test(NAME cli_keeps_solids_apart_in_a_deck_when_asked
    COMMAND gf-study deck ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/cli/twoboxes.json
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/twoboxes.step --size 5 --order 2 --apart
            -o ${CMAKE_CURRENT_BINARY_DIR}/apart-out)
set_tests_properties(cli_keeps_solids_apart_in_a_deck_when_asked PROPERTIES
    PASS_REGULAR_EXPRESSION "the mesh: 167 nodes, 51 elements")
add_test(NAME cli_gives_the_geometry_its_recipe
    COMMAND gf-study geometry ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/plate.step --size 5 --through-wall 0
            -o ${CMAKE_CURRENT_BINARY_DIR}/geometry-out)
set_tests_properties(cli_gives_the_geometry_its_recipe PROPERTIES
    PASS_REGULAR_EXPRESSION "geometry\\.json \\(largest element 5, 0 faces given a size of their own\\)")

# NEGATIVE CHECK, 2026-11-28, options: the 4 cli_ cases above red before
# the fix (--refine and --growth on mesh accepted; the deck 146 nodes with
# --apart, as without; geometry silent on its sizes); test_mesher's
# a_recipe_goes_to_a_toolkit_and_back_whole and tracing_a_core_of_cubes_
# is_refused red against a stub (7 checks).
add_test(NAME cli_solves_a_setup_through_its_toolkit
    COMMAND gf-study solve ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-setup/tension.json
            ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --order 2
            -o ${CMAKE_CURRENT_BINARY_DIR}/solve-out)
set_tests_properties(cli_solves_a_setup_through_its_toolkit PROPERTIES
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-setup"
    PASS_REGULAR_EXPRESSION "solving with CalculiX .*100%  step 1, increment 1\n.*results: [^\n]*solve-out/results/results\\.vtkhdf \\(solved by CalculiX Version 2\\.23\\)")

# A study run as study spec 2.2 says (gf-study run): every step the first
# time, a mesh step sized by the first solve's error and a comparison with
# a test among them, each in
# steps/<id>/runs/1 with its record; then nothing, every step up to date,
# said so with no solver to be found. On a copy, so the runs never land in the fixture.
add_test(NAME cli_run_study_copy_cleared
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_CURRENT_BINARY_DIR}/run-study)
add_test(NAME cli_run_study_copy
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/box-sized
            ${CMAKE_CURRENT_BINARY_DIR}/run-study)
set_tests_properties(cli_run_study_copy_cleared PROPERTIES FIXTURES_SETUP run_study_copy)
set_tests_properties(cli_run_study_copy PROPERTIES FIXTURES_SETUP run_study_copy DEPENDS cli_run_study_copy_cleared)
add_test(NAME cli_runs_a_study_meshed_again_by_its_own_error
    COMMAND gf-study run ${CMAKE_CURRENT_BINARY_DIR}/run-study)
set_tests_properties(cli_runs_a_study_meshed_again_by_its_own_error PROPERTIES
    FIXTURES_REQUIRED run_study_copy
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-force;FAKE_CCX_JOB=force"
    PASS_REGULAR_EXPRESSION "part: box\\.step\ntest: Zx3\\.vtp\nmesh: run 1, meshing box\\.step\\.\\.\\.\nmesh: run 1 made 229 tetrahedra, 508 nodes [^\n]*\nsolve: run 1, solving with CalculiX \\(508 nodes, 229 elements\\)\n.*solve: run 1 made steps/solve/runs/1/results/results\\.vtkhdf \\(solved by [^\n]*\nfiner: run 1, meshing box\\.step\\.\\.\\.\nfiner: run 1 made [^\n]*\nfiner:   sizes from results: results\\.vtkhdf \\(sha256 [0-9a-f]+\\), [^\n]* over the target of 5 % at 0 of 508 nodes[^\n]*\nsolve-finer: run 1, solving with CalculiX \\([0-9]+ nodes, [0-9]+ elements\\)\n.*solve-finer: run 1 made steps/solve-finer/runs/1/results/results\\.vtkhdf \\(solved by [^\n]*\ncompare: solve-finer run 1 against the test: predicted against measured, ")
# gf-study refine (core/Refine): a copy of box-sized of its own. The
# stand-in ccx answers every solve with box-force's uniform tension, so
# the error is 0 to rounding (3.8e-13 %) and the peak 210 MPa whatever
# the mesh: under a target of 5 % it stops at once, with no step added;
# under 1e-14 % every node is over, one pass is added (a mesh sized by
# the error and a solve on it), and the peak, unchanged, has settled.
# --from is checked before anything runs.
# NEGATIVE CHECK (2026-12-11): with --from unchecked, "--from mesh" ran
# the study and then said "mesh's results give no von Mises stress:
# cannot read ", and the two refusal tests failed.
add_test(NAME cli_refine_copy_cleared
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_CURRENT_BINARY_DIR}/refine-study)
add_test(NAME cli_refine_copy
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/box-sized
            ${CMAKE_CURRENT_BINARY_DIR}/refine-study)
set_tests_properties(cli_refine_copy_cleared PROPERTIES FIXTURES_SETUP refine_copy)
set_tests_properties(cli_refine_copy PROPERTIES FIXTURES_SETUP refine_copy DEPENDS cli_refine_copy_cleared)
add_test(NAME cli_refine_refuses_to_start_from_a_mesh_step
    COMMAND gf-study refine ${CMAKE_CURRENT_BINARY_DIR}/refine-study --target-error 5 --from mesh)
set_tests_properties(cli_refine_refuses_to_start_from_a_mesh_step PROPERTIES
    FIXTURES_REQUIRED refine_copy
    PASS_REGULAR_EXPRESSION "^gf-study: mesh is a mesh step; refine starts from a solve\n$")
add_test(NAME cli_refine_refuses_a_step_the_study_has_not
    COMMAND gf-study refine ${CMAKE_CURRENT_BINARY_DIR}/refine-study --target-error 5 --from nosuch)
set_tests_properties(cli_refine_refuses_a_step_the_study_has_not PROPERTIES
    FIXTURES_REQUIRED refine_copy DEPENDS cli_refine_refuses_to_start_from_a_mesh_step
    PASS_REGULAR_EXPRESSION "^gf-study: the study has no step nosuch\n$")
add_test(NAME cli_refine_needs_a_target_error
    COMMAND gf-study refine ${CMAKE_CURRENT_BINARY_DIR}/refine-study)
set_tests_properties(cli_refine_needs_a_target_error PROPERTIES
    FIXTURES_REQUIRED refine_copy DEPENDS cli_refine_refuses_a_step_the_study_has_not
    PASS_REGULAR_EXPRESSION "^gf-study: refine needs --target-error, the stress error in percent to bring every node under\n$")
add_test(NAME cli_refine_stops_when_every_nodes_error_is_under_the_target
    COMMAND gf-study refine ${CMAKE_CURRENT_BINARY_DIR}/refine-study --target-error 5)
set_tests_properties(cli_refine_stops_when_every_nodes_error_is_under_the_target PROPERTIES
    FIXTURES_REQUIRED refine_copy DEPENDS cli_refine_needs_a_target_error
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-force;FAKE_CCX_JOB=force"
    PASS_REGULAR_EXPRESSION "\nrefine: solve-finer: 508 nodes, peak 210 MPa, 0 nodes over 5 % \\([^)]*\\)\nrefine: stopped: every node's error is under 5 % \\([^)]*\\)\n$")
add_test(NAME cli_refine_adds_a_pass_and_stops_when_the_peak_settles
    COMMAND gf-study refine ${CMAKE_CURRENT_BINARY_DIR}/refine-study --target-error 1e-14 --passes 1)
set_tests_properties(cli_refine_adds_a_pass_and_stops_when_the_peak_settles PROPERTIES
    FIXTURES_REQUIRED refine_copy DEPENDS cli_refine_stops_when_every_nodes_error_is_under_the_target
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-force;FAKE_CCX_JOB=force"
    PASS_REGULAR_EXPRESSION "refine: solve-finer: 508 nodes, peak 210 MPa, 508 nodes over 1e-14 % [^\n]*\nrefine: 508 nodes over 1e-14 %; pass 1: refine-1 \\(meshed by solve-finer's error, under 1e-14 %\\) and refine-1-solve added\n.*refine-1-solve: run 1 made steps/refine-1-solve/runs/1/results/results\\.vtkhdf [^\n]*\nrefine: refine-1-solve: 508 nodes, peak 210 MPa, [^\n]*\nrefine: stopped: the peak settled: 210 MPa, 0 % from the pass before\n$")
add_test(NAME cli_runs_only_a_studys_out_of_date_steps
    COMMAND gf-study run ${CMAKE_CURRENT_BINARY_DIR}/run-study)
set_tests_properties(cli_runs_only_a_studys_out_of_date_steps PROPERTIES
    FIXTURES_REQUIRED run_study_copy DEPENDS cli_runs_a_study_meshed_again_by_its_own_error
    ENVIRONMENT "GF_CCX=/nowhere/ccx"
    PASS_REGULAR_EXPRESSION "^part: box\\.step\ntest: Zx3\\.vtp\nmesh: up to date \\(run 1\\)\nsolve: up to date \\(run 1; ccx is not found here, so its version \\(2\\.23 when run\\) is not checked\\)\nfiner: up to date \\(run 1\\)\nsolve-finer: up to date \\(run 1; ccx is not found here, so its version \\(2\\.23 when run\\) is not checked\\)\ncompare: up to date \\(run 1\\)\n$")
# NEGATIVE CHECK, 2026-12-10, hashes and versions: test_toolkits's
# a_required_programs_version_is_asked_as_its_manifest_says and
# the_shipped_toolkits_ask_their_programs_versions red against stubs
# (7 checks); test_study_run's three new cases red against stubs (the
# cache, the full check, a program not found); the up-to-date run's
# regex red before the note was said.
# The full check (study spec 5.4): every file known by size and time, and
# every run's outputs, hashed again; nothing changed unseen.
add_test(NAME cli_checks_every_file_a_study_knows
    COMMAND gf-study check ${CMAKE_CURRENT_BINARY_DIR}/run-study)
set_tests_properties(cli_checks_every_file_a_study_knows PROPERTIES
    FIXTURES_REQUIRED run_study_copy DEPENDS cli_runs_only_a_studys_out_of_date_steps
    PASS_REGULAR_EXPRESSION "^1[0-9] files hashed again\nnothing changed unseen\n$")
# Run again though up to date (study spec 2.3): a repeatable step's new
# outputs are its last run's bytes, and the steps after it stay up to
# date; a solver that does not repeat itself is a fault, said and exit 1.
add_test(NAME cli_runs_steps_again_and_finds_the_same_bytes
    COMMAND gf-study run ${CMAKE_CURRENT_BINARY_DIR}/run-study --again mesh,solve)
set_tests_properties(cli_runs_steps_again_and_finds_the_same_bytes PROPERTIES
    FIXTURES_REQUIRED run_study_copy DEPENDS cli_checks_every_file_a_study_knows
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-force;FAKE_CCX_JOB=force"
    PASS_REGULAR_EXPRESSION "mesh: run 2 made the same bytes as run 1 from the same fingerprint \\(repeatable, checked\\)\n.*solve: run 2 made the same bytes as run 1 from the same fingerprint \\(repeatable, checked\\)\nfiner: up to date \\(run 1\\)\nsolve-finer: up to date \\(run 1\\)\ncompare: up to date \\(run 1\\)\n$")
add_test(NAME cli_says_a_repeatable_step_that_did_not_repeat
    COMMAND gf-study run ${CMAKE_CURRENT_BINARY_DIR}/run-study --again solve --jobs 1)
set_tests_properties(cli_says_a_repeatable_step_that_did_not_repeat PROPERTIES
    FIXTURES_REQUIRED run_study_copy DEPENDS cli_runs_steps_again_and_finds_the_same_bytes
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-force;FAKE_CCX_JOB=force;FAKE_CCX_DIFFER=1"
    PASS_REGULAR_EXPRESSION "gf-study: solve: run 3 is not what run 2 made from the same fingerprint \\(results/results\\.vtkhdf differ\\), and CalculiX is to repeat itself byte for byte \\(study spec 2\\.3\\); run 3 is kept, and the steps after go on from run 2\nfiner: up to date \\(run 1\\)\nsolve-finer: up to date \\(run 1\\)\ncompare: up to date \\(run 1\\)\n$")
add_test(NAME cli_says_a_repeatable_step_that_did_not_repeat_by_name
    COMMAND ${CMAKE_COMMAND} -E cat ${CMAKE_CURRENT_BINARY_DIR}/run-study/steps/solve/runs/3/run.json)
set_tests_properties(cli_says_a_repeatable_step_that_did_not_repeat_by_name PROPERTIES
    FIXTURES_REQUIRED run_study_copy DEPENDS cli_says_a_repeatable_step_that_did_not_repeat
    PASS_REGULAR_EXPRESSION "\"repeated\": {\n *\"run\": 2,\n *\"same\": false")

# Wall layers asked by a study's mesh step (study spec 2.1, "layers"):
# made by the mesh worker on the step's tetrahedra, said face by face, and
# solved on.
add_test(NAME cli_layers_study_copy_cleared
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_CURRENT_BINARY_DIR}/layers-study)
add_test(NAME cli_layers_study_copy
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/box-layers
            ${CMAKE_CURRENT_BINARY_DIR}/layers-study)
set_tests_properties(cli_layers_study_copy_cleared PROPERTIES FIXTURES_SETUP layers_study_copy)
set_tests_properties(cli_layers_study_copy PROPERTIES FIXTURES_SETUP layers_study_copy DEPENDS cli_layers_study_copy_cleared)
add_test(NAME cli_runs_a_mesh_step_with_wall_layers
    COMMAND gf-study run ${CMAKE_CURRENT_BINARY_DIR}/layers-study)
set_tests_properties(cli_runs_a_mesh_step_with_wall_layers PROPERTIES
    FIXTURES_REQUIRED layers_study_copy
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-force;FAKE_CCX_JOB=force"
    PASS_REGULAR_EXPRESSION "mesh: run 1 made 229 tetrahedra and 216 wedges, 264 nodes [^\n]*\nmesh:   wall layers: GridForge's, on faces 3, 4, 5, 6: 3 layers from 0\\.5, growing by 1\\.2, 1\\.82 in all; 216 prisms; 100\\.0 % of the walls' area at the full thickness\nmesh:   wall layers: face 3: 22 triangles, 1\\.82 asked, made\nmesh:   wall layers: face 4: [^\n]*\nmesh:   wall layers: face 5: [^\n]*\nmesh:   wall layers: face 6: [^\n]*\nmesh:   finite-volume case: the polyhedral dual, the wall layers' prisms kept, 264 cells, [0-9]+ faces, 6 patches, in metres \\(case/case\\.foam\\)\nmesh:   finite-volume case: sound as OpenFOAM's checkMesh checks it, filling 6000 mm3; non-orthogonality [0-9.]+ degrees at most, [0-9.]+ on average\nsolve: run 1, solving with CalculiX \\(264 nodes, 445 elements\\)\n.*solve: run 1 made ")
# Every file of the case kept in the mesh run's record, hashed.
add_test(NAME cli_keeps_a_mesh_steps_finite_volume_case_in_its_record
    COMMAND ${CMAKE_COMMAND} -E cat ${CMAKE_CURRENT_BINARY_DIR}/layers-study/steps/mesh/runs/1/run.json)
set_tests_properties(cli_keeps_a_mesh_steps_finite_volume_case_in_its_record PROPERTIES
    DEPENDS cli_runs_a_mesh_step_with_wall_layers
    PASS_REGULAR_EXPRESSION "\"case/constant/polyMesh/points\": {\n *\"file\": \"case/constant/polyMesh/points\",\n *\"sha256\": \"[0-9a-f]+\"")
# NEGATIVE CHECK, 2026-12-11, layers in a study: test_setup's
# a_mesh_steps_wall_layers_are_resolved_to_their_faces red before
# meshParameters knew "layers" (14 checks); recipeFrom not reading them:
# test_wall_layers' a_mesh_steps_layers_reach_the_mesher_in_its_recipe
# red and cli_runs_a_mesh_step_with_wall_layers red (no wedges);
# test_study's a_mesh_steps_wall_layers_are_set_from_properties red
# before the fields (aborted past the six fields there were); the
# window not saying the layers: the walkthrough's
# a_studys_wall_layers_are_made_and_said_in_the_window red.

# After the runs: every step up to date, from its latest run that
# repeated (the solve's run 3 did not, so run 2).
add_test(NAME cli_says_each_steps_state_after_its_runs
    COMMAND gf-study status ${CMAKE_CURRENT_BINARY_DIR}/run-study)
set_tests_properties(cli_says_each_steps_state_after_its_runs PROPERTIES
    FIXTURES_REQUIRED run_study_copy DEPENDS cli_says_a_repeatable_step_that_did_not_repeat_by_name
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX}"
    PASS_REGULAR_EXPRESSION "^mesh: up to date \\(run 2\\)\nsolve: up to date \\(run 2\\)\nfiner: up to date \\(run 1\\)\nsolve-finer: up to date \\(run 1\\)\ncompare: up to date \\(run 1\\)\n$")
# NEGATIVE CHECK, 2026-12-11, states: test_study_run's
# what_changed_since_a_run_is_said_in_words and
# each_steps_state_is_said_with_its_reason red against stubs (12 checks);
# the window not asking: the walkthrough's a_study_meshed_again_by_its_
# error_runs_from_the_window red (its Runs left "checking...").

# Two branches at the same time (study spec 2.2), and a derive step by
# the study's own toolkit: each solve of box-branches finishes only once
# the other has started (the fake ccx's rendezvous), so the derive step
# after both runs only if they ran together.
add_test(NAME cli_branch_study_copy_cleared
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_CURRENT_BINARY_DIR}/branch-study ${CMAKE_CURRENT_BINARY_DIR}/branch-rendezvous)
add_test(NAME cli_branch_study_copy
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/studies/box-branches
            ${CMAKE_CURRENT_BINARY_DIR}/branch-study)
set_tests_properties(cli_branch_study_copy_cleared PROPERTIES FIXTURES_SETUP branch_study_copy)
set_tests_properties(cli_branch_study_copy PROPERTIES FIXTURES_SETUP branch_study_copy DEPENDS cli_branch_study_copy_cleared)
# Each step's state (study spec 2.2), before anything runs: what has not
# run, and what runs after it.
add_test(NAME cli_says_each_steps_state_before_a_run
    COMMAND gf-study status ${CMAKE_CURRENT_BINARY_DIR}/branch-study)
set_tests_properties(cli_says_each_steps_state_before_a_run PROPERTIES
    FIXTURES_REQUIRED branch_study_copy
    PASS_REGULAR_EXPRESSION "^mesh: not run yet\ncoarse: not run yet\nsolve: runs after mesh\nsolve-coarse: runs after coarse\nsizes: runs after solve, solve-coarse\n$")
# The study's own toolkit does not run until it is allowed (core/
# ToolkitTrust), by gf-study trust; the shipped ones run.
# NEGATIVE CHECK, 2026-12-24: before it, opening a study (gf-study status)
# ran /usr/bin/touch, which its toolkit.json named as a requirement's
# place with the file to make as the version's arguments.
set(GF_BRANCH_TRUST GF_TRUSTED_TOOLKITS=${CMAKE_CURRENT_BINARY_DIR}/branch-study/trusted.json)
add_test(NAME cli_does_not_run_a_studys_own_toolkit_unasked
    COMMAND gf-study run ${CMAKE_CURRENT_BINARY_DIR}/branch-study --again sizes)
set_tests_properties(cli_does_not_run_a_studys_own_toolkit_unasked PROPERTIES
    FIXTURES_REQUIRED branch_study_copy DEPENDS cli_runs_a_studys_branches_derived_sizes
    ENVIRONMENT "GF_CCX=${GF_FAKE_CCX};GF_TRUSTED_TOOLKITS=${CMAKE_CURRENT_BINARY_DIR}/branch-study/none.json"
    PASS_REGULAR_EXPRESSION "gf-study: sizes: the study brings its own toolkit, Byte count \\([^\n]*\\), and it has not been allowed to run: gf-study trust STUDY allows it")
add_test(NAME cli_allows_a_studys_own_toolkit
    COMMAND gf-study trust ${CMAKE_CURRENT_BINARY_DIR}/branch-study)
set_tests_properties(cli_allows_a_studys_own_toolkit PROPERTIES
    FIXTURES_REQUIRED branch_study_copy DEPENDS cli_says_each_steps_state_before_a_run
    ENVIRONMENT "${GF_BRANCH_TRUST}"
    PASS_REGULAR_EXPRESSION "^allowed to run, until it changes: Byte count \\([^\n]*bytecount\\)\n$")
add_test(NAME cli_runs_a_studys_branches_at_the_same_time_and_derives_from_both
    COMMAND gf-study run ${CMAKE_CURRENT_BINARY_DIR}/branch-study --jobs 2)
set_tests_properties(cli_runs_a_studys_branches_at_the_same_time_and_derives_from_both PROPERTIES
    FIXTURES_REQUIRED branch_study_copy DEPENDS cli_allows_a_studys_own_toolkit
    ENVIRONMENT "${GF_BRANCH_TRUST};GF_CCX=${GF_FAKE_CCX};FAKE_CCX_FROM=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/box-force;FAKE_CCX_JOB=force;FAKE_CCX_RENDEZVOUS=${CMAKE_CURRENT_BINARY_DIR}/branch-rendezvous"
    PASS_REGULAR_EXPRESSION "sizes: run 1, deriving with Byte count \\(derive\\.count\\)\n.*sizes: run 1 made steps/sizes/runs/1/results/sizes\\.csv \\(derived\\)\n$")
add_test(NAME cli_runs_a_studys_branches_derived_sizes
    COMMAND ${CMAKE_COMMAND} -E cat ${CMAKE_CURRENT_BINARY_DIR}/branch-study/steps/sizes/runs/1/results/sizes.csv)
set_tests_properties(cli_runs_a_studys_branches_derived_sizes PROPERTIES
    FIXTURES_REQUIRED branch_study_copy DEPENDS cli_runs_a_studys_branches_at_the_same_time_and_derives_from_both
    PASS_REGULAR_EXPRESSION "^input,bytes\ninputs/results/1-results\\.vtkhdf,[0-9]+\ninputs/results/2-results\\.vtkhdf,[0-9]+\n$")
# NEGATIVE CHECK, 2026-12-10, branches, logs, repeats and derive steps:
# test_study_run's steps_on_separate_branches_may_start_together red
# against stubs (7 checks); test_job's a_derive_job_holds_its_inputs_...
# red against a stub; the branch study run with --jobs 1: solve alone at
# the rendezvous, sizes not run, exit 1; HDF5's times left on:
# cli_runs_steps_again_and_finds_the_same_bytes red; the outputs not
# compared: cli_says_a_repeatable_step_that_did_not_repeat and its
# _by_name red; a run that did not repeat still linked: test_study_run's
# a_run_that_did_not_repeat_is_kept_and_not_linked red (2 checks) and the
# steps after it made again; the window's solve recorded without its log: the
# walkthrough's a_study_meshed_again_by_its_error_runs_from_the_window red.
# NEGATIVE CHECK, 2026-12-10, study runs: test_study_run red against a
# stub (52 checks, all 6 cases); outOfDate always true: test_study_run and
# cli_runs_only_a_studys_out_of_date_steps red; the sized mesh not given
# the solve's results: cli_runs_a_study_meshed_again_by_its_own_error red.
# NEGATIVE CHECK, 2026-12-11, Refine by Error in the window: without the
# study read again when gf-study refine ends, the walkthrough's
# a_study_is_refined_by_its_error_from_the_window red (the results shown
# still the first solve's, not refine-1-solve's); with Stop not reaching
# gf-study refine, stop_ends_a_refine_and_leaves_nothing_running red.

# The status bar's next step for each state of the window (a banner's until 2026-12-25).
# NEGATIVE CHECKS, 2026-12-25, in the walkthrough: gridforge_is_told_from_paraview_at_a_
# glance red with the sentence over the view again; a_study_that_cannot_be_read_is_said_in_
# messages red with messages that stay; the case of a study changed after its solve red
# with the warning kept out of Messages; a_load_opened_while_meshing_finds_its_direction_
# once_meshed red with the form not told of the mesh, and with the mesh there was kept.
add_executable(test_next_step test_next_step.cpp)
target_link_libraries(test_next_step PRIVATE gf_gui)
add_test(NAME the_status_bar_says_the_one_next_step COMMAND test_next_step)
# The camera outside the part however long it is along the view: the fit
# before, stepping nearer the part's middle, went inside a plate seen end
# on (2026-12-23, found by walking the first study).
# NEGATIVE CHECK, 2026-12-23: with that fit, the first study's walkthrough
# clicked face 4, the hole, through the plate's open end, and not face 6.
add_executable(test_camera_fit test_camera_fit.cpp)
target_link_libraries(test_camera_fit PRIVATE gf_gui)
add_test(NAME the_camera_sees_the_whole_part_from_outside_it COMMAND test_camera_fit)

add_executable(test_legend test_legend.cpp)
target_link_libraries(test_legend PRIVATE gf_gui)
add_test(NAME the_legend_says_what_the_colours_are COMMAND test_legend)
# NEGATIVE CHECK, 2026-12-26: a solver's rounding written as it is at the scale's end: red.

# The Job dock's residual plot, apart from the window (offscreen).
add_executable(test_metric_plot test_metric_plot.cpp)
target_link_libraries(test_metric_plot PRIVATE gf_gui)
add_test(NAME the_residuals_are_kept_and_drawn_on_a_log_scale COMMAND test_metric_plot)
# NEGATIVE CHECK, 2026-12-22, the residual plot: test_metric_plot red
# against a stub (6 checks), test_toolkits' metric case red against stubs
# (4 checks), the walkthrough's residuals case red with no plot in the window.

# Pictures kept with a study (gui/KeptPicture); drawn in the walkthrough.
add_executable(test_kept_picture test_kept_picture.cpp)
target_link_libraries(test_kept_picture PRIVATE gf_gui Qt6::Test)
add_test(NAME a_picture_is_kept_with_its_study COMMAND test_kept_picture)
# NEGATIVE CHECKS, 2026-12-27, pictures kept, each seen red: run 9 taken for later than 10; the
# same name kept twice; a file not understood written over, or a later version's read; a name or
# results leading out of the study; the time point one off; the slice forgotten; a parallel view
# made one of depth. And the walkthrough red while the drawing needed a view to have loaded
# OpenGL before it.

# The graphs drawn by hand, saved as SVG, PDF and PNG (offscreen).
add_executable(test_graph test_graph.cpp)
target_link_libraries(test_graph PRIVATE gf_gui Qt6::Test)
add_test(NAME a_graph_is_saved_whole_on_white_paper COMMAND test_graph)
# Red on GitHub, 2027-01-02, with no screen there and the offscreen platform not asked for.
# NEGATIVE CHECKS, 2026-12-27, graphs saved, each seen red: the panel's shape or colors kept on
# paper; an empty graph saved; a PNG no sharper than the screen; the quantity's name left off;
# the time shown or the case's ring on paper; a logarithmic axis drawn straight; a menu that
# asks nothing.

# A group's Properties form, apart from the window (offscreen).
add_executable(test_group_form test_group_form.cpp)
target_link_libraries(test_group_form PRIVATE gf_gui)
target_compile_definitions(test_group_form PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_groups_form_edits_the_study_and_says_so COMMAND test_group_form)

# A contact's Properties form, apart from the window (offscreen).
add_executable(test_contact_form test_contact_form.cpp)
target_link_libraries(test_contact_form PRIVATE gf_gui)
target_compile_definitions(test_contact_form PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_contacts_form_checks_and_adds_it COMMAND test_contact_form)

# The material window, apart from the main window (offscreen).
add_executable(test_material_window test_material_window.cpp)
target_link_libraries(test_material_window PRIVATE gf_gui)
target_compile_definitions(test_material_window PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME the_material_window_finds_shows_compares_and_imports_cards COMMAND test_material_window)
# NEGATIVE CHECK, 2026-12-19: a stub dialog crashed the test (no widgets);
# no card hidden by the search: search_shows_only_the_cards_that_match and
# a_range_shows_only_the_cards_within_it red; Recent not kept on OK:
# ok_gives_the_card_and_puts_it_first_in_recent red; appearance cards
# offered: a_card_with_only_an_appearance_is_not_offered red.

# A comparison's Properties form, apart from the window (offscreen).
add_executable(test_compare_form test_compare_form.cpp)
target_link_libraries(test_compare_form PRIVATE gf_gui)
target_compile_definitions(test_compare_form PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_comparisons_form_keeps_changes_and_takes_it_out COMMAND test_compare_form)

# An analysis step's Properties forms, apart from the window (offscreen).
add_executable(test_step_forms test_step_forms.cpp)
target_link_libraries(test_step_forms PRIVATE gf_gui)
target_compile_definitions(test_step_forms PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_steps_forms_add_rename_move_and_delete_it COMMAND test_step_forms)

# gf-study from the window, apart from it: its lines, its status, its two
# processes (the stand-in sleeper, and gf-study status itself).
add_executable(test_study_process test_study_process.cpp)
target_link_libraries(test_study_process PRIVATE gf_gui)
target_compile_definitions(test_study_process PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_SLEEPER="$<TARGET_FILE:gf_stand_in_sleeper>" GF_STUDY_PROGRAM="$<TARGET_FILE:gf-study>")
add_dependencies(test_study_process gf_stand_in_sleeper gf-study)
add_test(NAME gf_study_is_run_and_asked_from_the_window COMMAND test_study_process)

# The results as the view draws them, apart from the window.
# A part's values place by place, seen before a solve (no display needed).
add_executable(test_mapped_look test_mapped_look.cpp)
target_link_libraries(test_mapped_look PRIVATE gf_gui)
target_compile_definitions(test_mapped_look PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_parts_values_are_seen_before_a_solve COMMAND test_mapped_look)
# NEGATIVE CHECKS, 2026-12-30, each planted alone and seen red: a side in another element's color; the
#   table not gone by; a cut at the very end, which met nothing; sticks drawn on a cut alone, and said to be a
#   velocity; a card's density not read; the part left on the whole mesh's points: here. Its values still shown
#   with another item selected: the walkthrough (a_part_takes_values_from_a_file_in_the_window). Values and a turn
#   for a group given no material itself let by: test_mapped.
# And the same day, red before a file's density was counted: what goes through springs with the damping's share
#   (test_frequency_response), and a study refused for a density its file gives (test_mapped).

# NEGATIVE CHECKS, 2026-12-30, color maps, planted together, each seen red in a test of its own: a signed
#   field's middle not at zero (test_results_view); a speed given the default map (test_legend); a picture kept
#   without a map given its field's usual one (test_kept_picture); the choice not read back with the window's
#   layout (the walkthrough of heat along a column).
add_executable(test_results_view test_results_view.cpp)
target_link_libraries(test_results_view PRIVATE gf_gui)
add_test(NAME the_results_view_draws_the_model_its_legend_and_caption COMMAND test_results_view)

# A run's results as the window reads them (no display needed).
# NEGATIVE CHECKS, 2026-12-26, the colors' range and playing (docs/pictures-and-animations.md):
# red, one at a time, with values beyond the range not marked, the bands not
# cut (test_results_view); the file's last numbers not read for the range over
# all (test_results_file); the colors always over the moment shown, or never,
# a play that never ends, a loop that stops (the walkthrough of the knocked beam).
# NEGATIVE CHECKS, 2026-12-27, pictures and films saved: that walkthrough red,
# one at a time, with the part left under the legend, a see-through picture's
# ground filled, the results' whole path in the file, every moment the first's.
# NEGATIVE CHECK, 2026-12-29: it is red too with a picture's own drawing left
# current after it (the sanitizers: gf-study's pictures used it once freed).
add_executable(test_results_file test_results_file.cpp)
target_link_libraries(test_results_file PRIVATE gf_gui gf_calculix)
target_compile_definitions(test_results_file PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME a_runs_results_are_read_for_the_window COMMAND test_results_file)
# NEGATIVE CHECK, 2026-12-26: a_time_without_displacements_... red with the part moved by
# the values it has none of (it was drawn nowhere).
# NEGATIVE CHECK, 2026-12-25, a field only some steps gave: test_results_file's
# a_field_its_step_did_not_give_... red with the holes left to VTK (a step
# showing an earlier one's reactions; a field from a later step not read at
# all), and the walkthrough's a_step_not_asked_for_a_field_... with it.
# NEGATIVE CHECK, 2026-12-22, a flow's slice and arrows: test_results_file's
# two flow cases red against stubs (12 checks), then the outline round a
# sliced part red before it was made; test_results_view's two slice cases
# red against a stub; the walkthrough's flow case red with no slice
# controls in the window. The suite's the_view_gets_most_of_the_window red
# (the step bar squeezed at 1400x900) with Deform's and Slice's controls
# both in the row; the flow case red with Deform's shown beside Slice's
# (at its visibility check, before its 1280x720 width check).
# NEGATIVE CHECK, 2026-12-13, a results file closed once read: VTK 9.5's
# reader leaves its groups open, so the file stayed open (Windows: "cannot
# write"). With core::closeLeftOpen returning at once the case red after
# every reading; with each reader's own closing taken out in turn (the
# window's ResultsFile, resultPeaks, predictedCurve, errorSizes) red at
# that reading first; green with all. The process had carried two HDF5s
# (serial ours, OpenMPI VTK's): closing reached VTK's open groups only once
# HDF5_PREFER_PARALLEL made them one.

# --- Walkthrough: the real window (layout A) --------------------------------
add_executable(test_main_window_walkthrough test_main_window_walkthrough.cpp)
target_link_libraries(test_main_window_walkthrough PRIVATE gf_gui gf_calculix Qt6::Test)
target_compile_definitions(test_main_window_walkthrough PRIVATE GF_EXAMPLES="${CMAKE_SOURCE_DIR}/examples"
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    GF_SHIPPED_TOOLKITS="${CMAKE_SOURCE_DIR}/toolkits"
    GF_ADAPTER_DIR="$<TARGET_FILE_DIR:gf-calculix>")
add_dependencies(test_main_window_walkthrough gf-calculix gf-gmsh gf_fake_python gf_fake_freecadcmd
    GridForge)  # which draws the pictures kept, for gf-study
target_compile_definitions(test_main_window_walkthrough PRIVATE GF_FAKE_PYTHON="$<TARGET_FILE:gf_fake_python>"
    GF_FAKE_FREECADCMD="$<TARGET_FILE:gf_fake_freecadcmd>" GF_STUDY_PROGRAM="$<TARGET_FILE:gf-study>")
vtk_module_autoinit(TARGETS test_main_window_walkthrough MODULES ${VTK_LIBRARIES})
# HEADLESS BY CONSTRUCTION (TenSense's and SurView's lesson): the test shows
# real windows, so it runs on its own private X server (xvfb-run, 24-bit
# for the GL context, software GL so no graphics card is involved); started
# any other way, it puts itself there (ensureHeadless in the test).
find_program(GF_XVFB_RUN xvfb-run)
if(GF_XVFB_RUN)
    # NEGATIVE CHECK, 2026-12-21: the_window_and_its_dialogs_carry_
    # gridforges_mark red with the mark not in the resources (no picture),
    # then red with it there but not set as the application's icon (the
    # window's empty); green once set.
    # NEGATIVE CHECK, 2026-12-19: the chosen card not put in the form:
    # a_card_chosen_in_the_material_window_fills_the_form red (since
    # replaced by ..._becomes_a_material); the first material left waiting
    # for a group: the_release_walkthrough_from_a_freecad_export_to_a_
    # paraview_file red. No word on opening a study whose card differs
    # from the library's: a_card_chosen_in_the_material_window_becomes_a_
    # material red.
    # "Give it" doing nothing: a_card_picked_and_overridden_reaches_the_
    # deck red (the box's solid section kept Steel).
    # In six parts (2026-12-25: in one, and 2026-12-28: in three, it ran past its 300 s on a busy
    # computer). Each looks for a free X server from its own number on, so that two do
    # not take the same one.
    foreach(part 1 2 3 4 5 6)
        math(EXPR gf_server "100 + 50 * ${part}")
        add_test(NAME the_window_is_walked_through_${part}
                 COMMAND ${GF_XVFB_RUN} -a -n ${gf_server} -s "-screen 0 1700x1100x24" $<TARGET_FILE:test_main_window_walkthrough> --part ${part}/6)
    endforeach()
# NEGATIVE CHECK, 2026-12-09: closing_the_window_during_a_solve_stops_
# the_solve_and_nothing_after red while another session's watcher loop ran
# "sleep 60" (pgrep found it, exit code 0), twice; green beside the same
# loop once the stand-in waits 60.<the test's process id> seconds and only
# that is looked for. A leftover wait of that form is still found.
else()
    message(WARNING "xvfb-run not found: the walkthrough would open windows on the desktop. Install xvfb.")
    foreach(part 1 2 3 4 5 6)
        add_test(NAME the_window_is_walked_through_${part} COMMAND test_main_window_walkthrough --part ${part}/6)
    endforeach()
endif()
# NEGATIVE CHECK, 2026-12-24, the study's own solver from the window:
# run_solves_with_a_studys_own_solver_and_derives_from_it red while Run
# looked among the shipped toolkits only and passed derive steps over;
# red again until a toolkit.json that cannot be read was said.
# NEGATIVE CHECK, 2026-12-10, a study run from the window: a_study_meshed_
# again_by_its_error_runs_from_the_window red with the rest of the study
# not run after the first solve, and red with an up-to-date mesh made
# again instead of read from its run.
# NEGATIVE CHECK, 2026-11-28, the window's job lifetime: closing_the_window_
# during_a_solve_... red before the fix (the test program ended by SIGSEGV
# in onJobFinished, from ~JobRunner); another_study_opened_during_a_solve_
# ... red (no "Run 1 of" said), an_edit_during_a_solve_keeps_the_runs_
# number red ("not run" after the Apply), a_study_without_results_shows_
# none_of_the_last_ones red (the increment label kept).
# NEGATIVE CHECKS, 2026-11-17, the window: its first run crashed, which is
# what it is for: (1) a window closed while meshing left the meshing
# thread writing into it (now the mesh comes back through the future, and
# a window waits for its meshing before it goes); (2) two meshings at once
# crashed inside Netgen (global state; gf_mesh now meshes one at a time,
# and test_mesher meshes on two threads at once: it crashed 1 run in 3
# before the lock, none in 6 after).
# NEGATIVE CHECK, 2026-11-17, a run without results.json: red before
# (the tree said "run 1,  by ", blank, nothing said).
# NEGATIVE CHECK, 2026-11-17, Properties scrolled: red before the scroll area.
# NEGATIVE CHECKS, 2026-11-17, curved faces drawn curved: the volume case
# red with corner triangles only (8706.38 against 8699.69 both ways), the
# edges case red against a stub. The bound was first a quarter of the
# corner triangles' error; the split met it at 0.2501 (half the spacing
# quarters a chord's sag), so it asks below half. Drawing it found that
# per-triangle colours (cell scalars) are not drawn at all on Mesa's
# llvmpipe once a mesh's own edges are off: the four ember cases red; drawn
# with three points per triangle and point colours: green.
# NEGATIVE CHECKS, 2026-11-17, renaming and deleting groups: the cases red
# against stubs (13 checks) and before Properties offered it; then the
# supports and loads not renamed: red; the material assignment not renamed
# (found by reading study.json, not by a failure: "assign" names groups):
# red; uses not checked before deleting: red; the assignment not checked:
# red; the renamed group not selected again: red.
# NEGATIVE CHECKS, 2026-11-17, the face under the mouse: the case red before
# hover was written; then no tint: red; not named: red; the name left after
# the tint: red. Two at first green: a tint while dragging (VTK turns the
# camera on the same move, so the pixels cannot tell; the status bar does:
# red), and the tint kept on leaving the view (the test only moved off the
# model; a real Leave event then: red).
# NEGATIVE CHECKS, 2026-11-17, the Steps dock: the cases red against a stub
# table and before the dock was a table; then a value never said kept:
# red; nothing kept from step to step: red; a click selecting nothing: red.
# NEGATIVE CHECKS, 2026-11-17, the deformed shape: the cases red against
# stubs (no deformation, a factor of 1 always); then the factor ignored:
# red; the shape not said beside the increment: red; the rounding margin
# taken out: at first green (a feared case, 10 / 1e-5, rounds right
# anyway), so a case found where it matters (5 / 1e-5: 20000, not 50000):
# red.
# NEGATIVE CHECKS, 2026-11-17, the Deck dock: the protocol, adapter and
# walkthrough cases red before the role was read, said or shown (6 cases);
# the runner taking a deck line for the results: red (the stand-in toolkit
# says its deck after its results).
# NEGATIVE CHECKS, 2026-11-17, picking faces: the cases red against no
# picking at all (Picked empty, nothing lit); then each rule taken out, red:
# a drag counted as a click; the groups back among the mesh's inputs (the
# box meshed twice); the groups' sets not made again on the kept mesh (at
# first green: the check had landed in another case; moved, then red);
# Ctrl+click not taking a picked face out; a selected group not lit. The
# ember check reads a 9 x 9 patch by proportion: one pixel read 159 119 106
# on a mesh edge, and the dimly lit side 106 43 14.
# NEGATIVE CHECKS, 2026-11-17, Properties after a run and the legend: the
# study's "Runs" not refreshed when a run finishes: red ("none yet"); the
# refresh made regardless of edits not yet applied: red (the typed value
# wiped); legendLeft fixed at 0.86: red (legendLeft since replaced by
# legendPlace, 2026-12-14).
# NEGATIVE CHECKS, 2026-11-17, the status bar (seen by David: a note ran
# over the units): the case red first for the test's own fault (a folder
# that did not exist is named by its parent, short); then the message not
# shortened: red.
# NEGATIVE CHECKS, 2026-11-17, editing in Properties: the core cases red
# against a stub (it crashed on a missing value); the window's cases passed
# at once, so: the mesh never kept: red (meshed twice); Apply never lit:
# red.
# NEGATIVE CHECKS, 2026-11-17, polish (seen by David): Properties shows the
# study when nothing is selected (its case red first: empty, then Units
# empty while the label was not yet filled); the Job dock keeps under 300
# px when it comes to the front (red against the first run's layout).
# NEGATIVE CHECKS, 2026-11-17, coloured messages (David's idea): the tone
# cases and the window's colour case written first, red. Then: no colours
# applied: the window case red; ccx's *ERROR not taken as a problem:
# test_next_step red.
# NEGATIVE CHECKS, 2026-11-17, the ember tab line: the line not drawn: the
# pixel case red.
# NEGATIVE CHECKS, 2026-11-17, the identity layer: the banner's function
# and its tests were written together; then the running state and the
# mesh problem each left unsaid: test_next_step red each.
# NEGATIVE CHECKS, 2026-11-17, reopening (seen by David): the tree said
# "not run" beside run 1's results, and the results' notes were not shown.
# Both cases written with the fix; then the job's state and the notes
# each left out: each red.
# NEGATIVE CHECKS, 2026-11-17, results in the window: the reader's cases
# and the window's results cases written first, red. Found on the way: the
# window crashed at start (the actions' states set before the results
# toolbar existed), and showed "time 0" for a run of one increment: VTK
# 9.5's HDF reader reports no time step (nor its value) for a file of one,
# so results.json now lists the time points and the window reads them
# there (a_single_time_point_keeps_its_time, red before).
# NEGATIVE CHECKS, 2026-11-17, running from the window: the run, stop and
# no-ccx cases written first, red (Run disabled for ever). Then: Stop not
# wired: the stop case red; every run in runs/1: the window case and the
# study case red. The mesh case went red once the run cases were added
# (meshing() said done before the window had taken the mesh in); meshing()
# now stays true until it has.
# NEGATIVE CHECKS, 2026-11-18, the support and load form: the 3 cases
# written first, red (no form). Then each rule broken, the test run,
# restored: an axis clicked again not turned round; the group the faces
# already are not offered (2 cases red); the normal not measured on the
# mesh; Apply lit before anything changed: each red. A support's place not
# following its kind stayed green (no case chose a load first): the case
# now chooses Move, then Fixed, and is red without the rule.
# NEGATIVE CHECKS, 2026-11-18, markers in the view: the selected item not
# lit; a force into the faces drawn from them; the markers left out of the
# model's layer: each red. Seen on the way: a force's first colour, red
# (220, 60, 60), passed the ember test, as it would pass a user's eye; now
# yellow, as Abaqus/CAE's. The face-colour cases now look at face 2 off its
# centre, where its pull's arrow starts.
# NEGATIVE CHECKS, 2026-11-18, a force along a picked edge: the case red
# (Edge disabled). Then the click not taken for an edge; the edge's
# direction not measured for the form: each red.
# NEGATIVE CHECKS, 2026-11-18, the deformed view: with viewAcross a stub
# returning the view as given, the turned-view case red, and the deform
# case red at the button not lit; the turn alone disabled, the deform case
# red at 47.2 degrees from the corner's movement (47 by hand). The view's
# grey left as it was: red.
# NEGATIVE CHECK, 2026-11-18, the sanitized build: the geometry edges read
# through netgen::OCCEdge, gf-study fails to link under GF_SANITIZE
# ("undefined reference to typeinfo for netgen::OCCEdge"), as on CI.
# NEGATIVE CHECKS, 2026-11-18, face signatures (study spec 4.2): with
# sameFace always true, describeFace and faceSignatureJson empty,
# faceSignature none, addFaceGroup and signGroup writing nothing, each of
# the setup, study, deck writer and outer surface cases red; in the window,
# a group made from picked faces unsigned, red; the group check after
# meshing left out, red; Run not held back by a changed group, red.
# NEGATIVE CHECK, 2026-11-18, every root of a STEP file: read through
# Netgen's LoadOCC_STEP (first root only), tworoots.step gave one solid,
# red; the committed meshes stay line for line the same after the change.
# NEGATIVE CHECK, 2026-11-18, the mesh's settings and kernel in its
# provenance: before they were written, the provenance case red at both;
# the committed meshes then differed at the new header lines only.
# NEGATIVE CHECKS, 2026-12-23, the window's part of the review
# (docs/review/2026-12-23.md), each case first run against the window as
# reviewed and red: return_in_a_properties_field_applies_it (a crash),
# a_mesh_still_being_made_is_not_taken_for_another_study, a_geometry_
# replaced_on_disk_is_meshed_on_reload, a_pasted_plastic_curve_keeps_its_
# units (301 MPa read as 0.000301), what_is_typed_stays_when_another_part_
# is_applied, a_group_left_unnamed_takes_the_name_shown, a_study_changed_
# since_its_solve_is_not_called_solved, the_last_studys_mesh_report_goes_
# with_it, refining_is_offered_only_where_there_is_a_stress. remove_takes_
# the_parameter_studys_chosen_row red with the cell last clicked not looked
# at (the last row went, not the one clicked).
# NEGATIVE CHECKS, 2026-12-23, the rest of the review's first two parts, each
# red against the code as reviewed: a_group_named_by_a_number_..., a_later_
# steps_force_leaves_the_earlier_ones_whole (1000 of 1500 N kept, less the
# shared edge; against ccx 2.23 1875 N of 1958, and 1958 since), what_a_step_
# cannot_take_is_refused_not_dropped, a_step_whose_output_is_gone_..., a_group_
# is_renamed_wherever_it_is_used, the plastic curve in changing_a_materials_
# card_..., the lost face in a_groups_faces_follow_..., the five cli_ tests
# named for theirs. With SIGINT not caught by the adapter, ctrl_c_reaching_
# the_adapter_is_a_cancel red; with the old results left, an_earlier_solves_
# results_are_not_left_in_the_job red.
# NEGATIVE CHECK, 2026-12-24: fixtures/damaged. Each file ended or hung
# the program built before the checks (gf-study mesh, and suggestedSize
# called as the window did).
# NEGATIVE CHECK, 2026-12-24: bends_with_sharp_inner_edges_are_sound_with_
# layers red on the code before (elbow, tee and mitre each with face
# pyramids turned inside out).
# NEGATIVE CHECK, 2026-12-24: run_is_prepared_beside_the_window_and_stop_
# ends_it_there red with Stop's flag not heeded ("running (run 1)").
# NEGATIVE CHECKS, 2026-12-23, the review's mesher and flow parts, each red
# against the code as reviewed: a_rod_through_the_water_..., a_sealed_cavity_
# takes_no_fluid, a_cone_that_comes_to_a_point_..., faces_that_meet_in_a_
# wedge_are_no_thin_wall (test_mesher did not end in 150 s), a_narrow_ducts_
# dual_is_sound_with_layers (32 cells not closed), a size below 0 in sizes_
# are_read_from_a_results_file_..., the pressure solved about in
# the_pipe_becomes_a_flow_case_... and in each wall's force (mutated), a_turbulent_flow_that_no_longer_moves_has_settled (against
# a stub), the turbulent layers in a_study_is_made_finer_with_its_wall_
# layers; the pipe flow example in "openfoam pipe's water". In the core: two
# forces of a kind in the step table, 273.15 added by an empty edit, a model
# with no measured error said 0.00 % off, a damaged imports.json lost.
# On Linux on the private X server; on Windows and macOS (CI's runners
# only, no one's desktop) on the platform's own window system, as xcb is
# Linux's alone.
# Under the sanitizers it runs two to three times slower: 223 to 291 s of
# the 300 in CI's sanitized job, then over it (2026-12-20, 0458c76, with
# the material window's cases added), so 900 there.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(GF_SANITIZE)
        set(gf_walkthrough_timeout 900)
    else()
        set(gf_walkthrough_timeout 300)
    endif()
    set_tests_properties(the_window_is_walked_through_1 the_window_is_walked_through_2 the_window_is_walked_through_3 the_window_is_walked_through_4 the_window_is_walked_through_5 the_window_is_walked_through_6 PROPERTIES TIMEOUT ${gf_walkthrough_timeout}
        ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;QT_QPA_PLATFORM=xcb;WAYLAND_DISPLAY=;GF_WALKTHROUGH_XVFB=1")
    # The guide's study to its end, solved and refined by the real ccx: the
    # walkthrough's own run of it stops before Run (review 2026-12-26).
    # NEGATIVE CHECK, 2026-12-26: the hand answer made 10 % larger: red.
    if(EXISTS ${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx)
        add_test(NAME the_first_study_is_solved_in_the_window_as_its_guide_says
                 COMMAND ${GF_XVFB_RUN} -a -n 300 -s "-screen 0 1700x1100x24" $<TARGET_FILE:test_main_window_walkthrough>
                         the_first_study_goes_as_its_guide_says)
        set_tests_properties(the_first_study_is_solved_in_the_window_as_its_guide_says PROPERTIES PROCESSORS 4 TIMEOUT 600
            ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;QT_QPA_PLATFORM=xcb;WAYLAND_DISPLAY=;GF_WALKTHROUGH_XVFB=1;GF_REAL_CCX=${CMAKE_SOURCE_DIR}/build-ccx/install/bin/ccx;OMP_NUM_THREADS=4")
    endif()
elseif(WIN32)
    # Drawn by Mesa's llvmpipe on CI's runner, about 10 minutes (2026-12-14).
    set_tests_properties(the_window_is_walked_through_1 the_window_is_walked_through_2 the_window_is_walked_through_3 the_window_is_walked_through_4 the_window_is_walked_through_5 the_window_is_walked_through_6 PROPERTIES TIMEOUT 1200)
else()
    set_tests_properties(the_window_is_walked_through_1 the_window_is_walked_through_2 the_window_is_walked_through_3 the_window_is_walked_through_4 the_window_is_walked_through_5 the_window_is_walked_through_6 PROPERTIES TIMEOUT 300)
endif()

# NEGATIVE CHECK, 2026-12-08, a run's end and Properties: a_finished_run_
# leaves_every_form_in_properties_as_typed written first, red (the load's
# size typed as 0.02 was 0.01 again after the run). With the run's end
# redrawing only a Properties of words: the load, Add Material and a
# group's rename green; the picked faces red only by the test itself (the
# Results tab in front). Its last part then found opening a study showing
# the last one's picked faces (red: no "Runs" row); green with the picks
# cleared before Properties is drawn.

# NEGATIVE CHECK, 2026-12-08, the window's thread: the freeze test now
# measures the longest wait between its timer's ticks; with the mesh's
# quality, surface and edges made back on the window's thread it is red
# ("held up 588 ms"), with them on the worker green (about 70 ms).
# an_apply_keeps_the_results_shown_as_they_were written first, red (the
# colour went back to von Mises stress: the results read again).

# NEGATIVE CHECK, 2026-12-08, results read on a worker:
# the_results_are_read_off_the_windows_thread written first, red (no such
# thing as reading results); with the read done inline on the window's
# thread again, red ("w.readingResults()" false as openStudy returns).
# a_frame_is_the_increment_drawn_with_its_sizes red with frame()'s surface
# not moved by the displacements. The first run of the walkthrough with
# the worker crashed in HDF5 ("Virtual Object Layer: Bad value", SIGSEGV):
# the comparison read the results on the window's thread meanwhile, and
# this HDF5 is built without H5_HAVE_THREADSAFE. With core/Hdf5.h's lock
# around every HDF5 use, and the walkthrough run four times: green.

# NEGATIVE CHECK, 2026-12-08, the toolkit tests' wait: their loop of
# processEvents(AllEvents, 10) did not wait (about 250 of its 500 turns in
# 0 ms), so a_deck_said_after_the_results_is_not_taken_for_them failed now
# and then in the sanitized suite. With the toolkit made to sleep 0.3 s
# first: the old loop red, waitForEnd (an event loop, up to 10 s) green.

# NEGATIVE CHECK, 2026-12-08, ties in the Gmsh matching (review
# 2026-11-28: the tie test passed without forming a tie). The old faces
# case got "is none of GridForge's faces" (GridForge's side changed only)
# and stayed green with a matcher that guesses a tie; rewritten with Gmsh's
# side alike too, it asks the tie's own words and is red with that
# matcher. The curve cases, new: red with the matcher taking the first
# alike edge and ignoring the faces each bounds; green with the real one.

# NEGATIVE CHECK, 2026-12-08, the layers' give-up words: layers_that_
# cannot_fit_say_how_thin_they_were_tried written first, red ("even at a
# hundredth of their thickness"); green with the node thinned most and its
# own fraction said (0.00013, 0.8^40).

# NEGATIVE CHECK, 2026-12-08, GF_<PROGRAM> read one way: a_program_named_
# by_the_environment_means_the_same_everywhere written first, red at the
# window's availability (a bare name on PATH, "sh", taken for a file and
# not found, while the adapters looked it up); green with core::
# namedProgram read by the window and both adapters.

# NEGATIVE CHECK, 2026-12-08, a Stop as the solver or mesher ends: the
# stand-ins send SIGTERM to the adapter as they end (fake-ccx's
# FAKE_CCX_TERM_PARENT; fixtures/gmsh/stop-as-it-ends around the real
# Gmsh). a_cancel_as_ccx_ends_... and a_cancel_as_gmsh_ends_... written
# first, red five times and three (exit 0, the results offered); green
# with the adapters checking for a Stop after each step that follows.
#
# the_mesh_job_of_a_deck_is_kept_beside_the_deck (test_gmsh_adapter)
# written first, red (mesh-job/ made in the folder gf-study ran from);
# green with deck() placing it beside the deck.

# Named groups from FreeCAD (docs/specs/groups-v1.md): the macro's group
# file read against GridForge's mesh, each face found by its signature.
add_executable(test_groups_file test_groups_file.cpp)
target_link_libraries(test_groups_file PRIVATE gf_mesh)
target_compile_definitions(test_groups_file PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME groups_from_freecad_are_found_by_their_faces_signatures COMMAND test_groups_file)
# GridForge's FreeCAD macro, run in FreeCAD where FreeCAD is installed (or
# its Flatpak); skipped elsewhere (CI). Its group file against the one
# written by hand from the box's faces; then GridForge reads its files.
add_test(NAME the_freecad_macro_writes_the_groups_as_specified
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/freecad/run-macro-test.sh ${CMAKE_SOURCE_DIR}
            ${CMAKE_CURRENT_BINARY_DIR}/freecad-out)
set_tests_properties(the_freecad_macro_writes_the_groups_as_specified PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 300 FIXTURES_SETUP freecad_macro)
add_test(NAME groups_the_freecad_macro_wrote_are_read COMMAND test_groups_file)
set_tests_properties(groups_the_freecad_macro_wrote_are_read PROPERTIES
    FIXTURES_REQUIRED freecad_macro
    ENVIRONMENT "GF_FREECAD_OUT=${CMAKE_CURRENT_BINARY_DIR}/freecad-out")
# NEGATIVE CHECKS, 2026-11-18, groups from FreeCAD: each group-file case
# red against stubs of readGroupsFile and facesMatching; createStudy,
# addGroup and suggestedSize red against stubs; the window's case red
# against a stub newStudy, and with the offer after meshing left out. The
# macro's test red with one area of the hand-written file changed (600 to
# 601). FreeCADCmd keeps neither prints nor exit codes, so the verdict is
# a file the runner reads.

# NEGATIVE CHECKS, 2026-11-18, the AppImage's layout: the shipped toolkits
# found beside the program, red against a stub and red with both folders
# (the source tree's calculix replaced the installed one: found running
# the AppImage); the adapter finding ccx beside itself, red before.
# The AppImage's smoke test (gone with it after 1.0; release.yml solves with
# the installed packages instead) failed first on ccx's licence not carried, then on that toolkit; both
# fixed, it solves the box with the ccx it carries.

# 2026-11-18, the toolkits installed in lib/gridforge/toolkits, not
# share/ (programs: Debian policy): the toolkit-folder case red against
# the share/ path, green after.

# NEGATIVE CHECKS, 2026-11-18, the release walkthrough (ROADMAP Phase 3's
# exit): red at its first banner before the set-up steps were said; red at
# "Give the part a material" with the material left out of the banner's
# state. addMaterial and assignMaterial red against stubs. The study the
# walkthrough made, kept once and solved by the real ccx 2.23: the
# reaction on the held face 98.5095 N, the load 100 N less the 1.4905 N
# on the edge it shares with the loaded face (ccx's FORC leaves out a
# node's own load).

# Derived stress quantities against hand answers.
add_executable(test_stress test_stress.cpp)
target_link_libraries(test_stress PRIVATE gf_core)
add_test(NAME derived_stresses_match_hand_answers COMMAND test_stress)

# The hand-off to ParaView: .frd to VTK grids, then .vtu files and a .pvd.
# NEGATIVE CHECK, 2026-12-25: sets_of_the_same_members_are_stored_once_and_
# found_by_every_name red with a block to every set (5 copies of the whole).
add_executable(test_results_handoff test_results_handoff.cpp)
target_link_libraries(test_results_handoff PRIVATE gf_calculix)
target_compile_definitions(test_results_handoff PRIVATE
    GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME results_reach_paraview_as_ccx_wrote_them COMMAND test_results_handoff)
# NEGATIVE CHECK, 2026-12-13: a_written_vtkhdf_file_is_closed_when_the_
# writing_returns red before writeVtkHdf closed what its read-back left
# open (the file still open after the move into place); green with it.
# NEGATIVE CHECK, 2026-11-28, times that do not increase: every_time_point_
# is_kept_when_the_times_do_not_increase red against the writer keyed by
# time (a point's largest movement not its own: the press lost), and
# increasing_times_are_kept_as_the_keys red without the "time" field;
# test_results_file's time_points_that_do_not_increase_... red while the
# window showed the keys as times.
# NEGATIVE CHECK, 2026-12-10, the same results the same bytes: the_same_
# results_written_twice_are_the_same_bytes red before core/Hdf5's
# clearObjectTimes (HDF5's object times, VTK's writer leaving them on).
# By hand: two solves of box-setup by ccx 2.23 (FreeCAD's Flatpak) a second
# apart, results.vtkhdf 744 bytes apart before, the same bytes after.

# gf-study convert: a .frd in, one .vtkhdf out with the sets of the deck
# beside it (or, with --pvd, a .vtu series), said on the terminal.
# A full disk, stood in for by a limit on a file's size (ulimit -f, in
# blocks of 512 bytes): said, with nothing half written left (review 2026-12-26).
if(UNIX)
    foreach(blocks 4 100 400)
        add_test(NAME cli_says_a_full_disk_at_${blocks}_blocks
            COMMAND sh -c "trap '' XFSZ; rm -f \"$2\"/*; ulimit -f ${blocks}; \"$0\" convert \"$1\" -o \"$2/\" >/dev/null 2>&1; echo \"exit $?\"; ls \"$2\" | wc -l"
                    $<TARGET_FILE:gf-study> ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/bar-tension/bar.frd
                    ${CMAKE_CURRENT_BINARY_DIR}/full-${blocks})
        set_tests_properties(cli_says_a_full_disk_at_${blocks}_blocks PROPERTIES PASS_REGULAR_EXPRESSION "exit 1[\r\n]+ *0")
    endforeach()
endif()
add_test(NAME cli_converts_a_frd_to_vtkhdf_with_the_decks_sets
    COMMAND gf-study convert ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/bar-increments/bar.frd
            -o ${CMAKE_CURRENT_BINARY_DIR}/convert-out)
set_tests_properties(cli_converts_a_frd_to_vtkhdf_with_the_decks_sets PROPERTIES
    PASS_REGULAR_EXPRESSION "wrote [^\n]*convert-out/bar\\.vtkhdf \\(4 time points, 20 nodes, 4 elements, 6 sets from bar\\.inp\\)")
add_test(NAME cli_converts_a_frd_to_a_pvd_series
    COMMAND gf-study convert ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/calculix/bar-increments/bar.frd
            -o ${CMAKE_CURRENT_BINARY_DIR}/convert-out-pvd --pvd)
set_tests_properties(cli_converts_a_frd_to_a_pvd_series PROPERTIES
    PASS_REGULAR_EXPRESSION "wrote [^\n]*convert-out-pvd/bar\\.pvd \\(4 time points, 20 nodes, 4 elements, no sets: a \\.vtu series has no blocks\\)")
# The polyhedral dual from the command line: the box at 5 mm, its 96 nodes
# 96 cells, filling its 6000 mm3; quadratic tetrahedra refused.
add_test(NAME cli_writes_the_polyhedral_dual_as_a_case
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --dual
            -o ${CMAKE_CURRENT_BINARY_DIR}/dual-out)
set_tests_properties(cli_writes_the_polyhedral_dual_as_a_case PROPERTIES
    PASS_REGULAR_EXPRESSION "dual-out/box-dual \\(the polyhedral dual: 96 cells, [0-9]+ faces, 6 patches; points in metres; open box-dual\\.foam in ParaView\\)\n  sound: 0 cells not closed \\(by area or by edge\\), 0 of no or negative volume, 0 faces out of order; volume 6000;")
add_test(NAME cli_refuses_the_dual_of_quadratic_tetrahedra
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --order 2 --dual
            -o ${CMAKE_CURRENT_BINARY_DIR}/dual-out-2)
set_tests_properties(cli_refuses_the_dual_of_quadratic_tetrahedra PROPERTIES
    PASS_REGULAR_EXPRESSION "gf-study: the dual is made of linear tetrahedra; this mesh has quadratic ones")
# NEGATIVE CHECK, 2026-12-26: five refusals were WILL_FAIL, green for any failure, a crash
# too; each held to its words now, and each red with gf-study ended by abort().

# Wall layers from the command line: the box's four long sides, all at the
# full thickness, the mesh's own cells written as a sound case of 6000 mm3.
add_test(NAME cli_puts_wall_layers_on_and_writes_the_cells_as_a_case
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --layers 3,4,5,6
            --first-layer 0.5 --case -o ${CMAKE_CURRENT_BINARY_DIR}/layers-out)
set_tests_properties(cli_puts_wall_layers_on_and_writes_the_cells_as_a_case PROPERTIES
    PASS_REGULAR_EXPRESSION "216 prisms; 100\\.0 % of the walls' area at the full thickness.*layers-out/box-case \\(the mesh's own cells: 445 cells, [0-9]+ faces, 6 patches.*\n  sound: 0 cells not closed \\(by area or by edge\\), 0 of no or negative volume, 0 faces out of order; volume 6000;")
add_test(NAME cli_refuses_wall_layers_without_a_thickness
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --layers 3,4
            -o ${CMAKE_CURRENT_BINARY_DIR}/layers-out-2)
set_tests_properties(cli_refuses_wall_layers_without_a_thickness PROPERTIES PASS_REGULAR_EXPRESSION "gf-study: --layers needs --first-layer")

# A core of cubes from the command line: the box at 2.5 mm, its 120 cubes
# and their shell written as a sound case of 6000 mm3.
add_test(NAME cli_writes_a_core_of_cubes_as_a_case
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 2.5 --hex-core 2.5 --case
            -o ${CMAKE_CURRENT_BINARY_DIR}/core-out)
set_tests_properties(cli_writes_a_core_of_cubes_as_a_case PROPERTIES
    PASS_REGULAR_EXPRESSION "core: 120 cubes of 2\\.5.*core-out/box-case \\(the mesh's own cells: [0-9]+ cells, [0-9]+ faces, 6 patches.*\n  sound: 0 cells not closed \\(by area or by edge\\), 0 of no or negative volume, 0 faces out of order; volume 6000;")

# The dual with wall layers from the command line: polyhedra and prisms,
# a sound case of 6000 mm3.
add_test(NAME cli_writes_the_dual_with_wall_layers_as_a_case
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5 --layers 3,4,5,6
            --first-layer 0.5 --dual -o ${CMAKE_CURRENT_BINARY_DIR}/dual-layers-out)
set_tests_properties(cli_writes_the_dual_with_wall_layers_as_a_case PROPERTIES
    PASS_REGULAR_EXPRESSION "dual-layers-out/box-dual \\(the polyhedral dual: 264 cells, [0-9]+ faces, 6 patches.*\n  sound: 0 cells not closed \\(by area or by edge\\), 0 of no or negative volume, 0 faces out of order; volume 6000;")

# NEGATIVE CHECKS, 2026-12-13, the fluid around a part (test_mesher's
# five cases and the recipe's round trip written first, red: 6 cases).
# Then each rule undone, restored after: the box's sides added before the
# part's shells: the box and ball cases red (the part's faces renumbered);
# the part's shells not turned inside out: the box, ball and two-parts
# cases red; the part's extent not checked against the box: the refusal
# case red; touching solids let through: their refusal case red.
# The checkMesh case first written with the polyhedral dual: red, 4 cells
# of negative volume (the dual with layers where the fluid turns 270
# degrees round the part's edges; ROADMAP Phase 6); the mesh's own cells
# pass.
# NEGATIVE CHECKS, 2026-12-23, a part that reaches its box (test_mesher's
# block, half ball, cut and refusal cases): written first; then each rule
# undone, restored after: the walk's face numbers for the part's: all three
# red; a side only just touched let through: Netgen never came to an end
# (test_mesher stopped by hand, twice). A set of no members refused when
# read back: gf-study mesh on the grounded block red. The layers refusing a
# dry face: red as first found. A group's force left out for its dry face:
# test_openfoam_flow's a_group_with_a_dry_face_keeps_its_force red.
# The fluid around a part from the command line (Recipe::around): the box
# inside a box 30 x 40 x 50, its dual a sound case of 60000 - 6000 mm3,
# a patch for each of the part's six faces and the box's six sides.
add_test(NAME cli_writes_the_fluid_around_a_part_as_a_case
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5
            --around -10,-10,-10,20,30,40 --dual -o ${CMAKE_CURRENT_BINARY_DIR}/fluid-out)
set_tests_properties(cli_writes_the_fluid_around_a_part_as_a_case PROPERTIES
    PASS_REGULAR_EXPRESSION "fluid-out/box-dual \\(the polyhedral dual: [0-9]+ cells, [0-9]+ faces, 12 patches.*\n  sound: 0 cells not closed \\(by area or by edge\\), 0 of no or negative volume, 0 faces out of order; volume 54000;")
add_test(NAME cli_refuses_a_box_the_part_is_not_in
    COMMAND gf-study mesh ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step --size 5
            --around 20,-10,-10,40,30,40 -o ${CMAKE_CURRENT_BINARY_DIR}/fluid-out-2)
set_tests_properties(cli_refuses_a_box_the_part_is_not_in PROPERTIES
    PASS_REGULAR_EXPRESSION "does not reach into the box")

# openCFS behind the toolkit door (opencfs/ElectricCase, the adapter
# gf-opencfs; study spec 4.16): the case as it reads it, what has no one answer
# refused, the field and charges of two slabs between plates by hand.
add_executable(test_opencfs test_opencfs.cpp)
target_link_libraries(test_opencfs PRIVATE gf_opencfs gf_mesh)
target_compile_definitions(test_opencfs PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME opencfs_takes_an_electric_field_step_and_gives_back_the_hand_answer COMMAND test_opencfs)
# NEGATIVE CHECKS, 2026-12-26, each seen red: what fills a solid ignored, a short
# circuit let through (this test); a tetrahedron's nodes in VTK's order, a face's
# middle nodes left out, millimeters taken for meters (the solve below); a face at
# two potentials, a permittivity below 1 (test_setup); one potential called enough
# (test_study).
# NEGATIVE CHECKS, 2026-12-27, an electric current (4.17), each seen red: the heat not
# scaled by the current's square, the current density left in A/m2, the potential not
# settled, two currents taken (this test); a current alone called enough (test_setup); MS/m
# read as S/m (test_material_card); the amperes written as volts (the walkthrough).
# NEGATIVE CHECKS, 2026-12-27, an acoustic resonance (4.18), each seen red: the 0 Hz one
# kept, the resonances not sorted, a shape's size left as it came, the check of its
# frequency without its 2 pi, a density left in t/mm3, an opening not written or written
# elsewhere (this test); a face in two openings (test_setup); a renamed group's opening
# lost (test_study); an opening not offered (the walkthrough).
# NEGATIVE CHECKS, 2026-12-27, a magnetic field (4.19), each seen red: two materials in one
# fit at a node, an unsettled field taken, everything taken to conduct, the outside left
# open (this test); openCFS's own small term beside iron, the energy not scaled by the
# current's square, the field not scaled (the solve below); a permeability of 0 (test_setup);
# no conductivity offered (test_study); no amperes in the form (the walkthrough).
# The spherical capacitor solved end to end by gf-study run, where
# tools/build-opencfs.sh has built openCFS.
if(EXISTS ${CMAKE_SOURCE_DIR}/build-opencfs/install/bin/cfs)
    add_test(NAME opencfs_solves_the_spherical_capacitor_to_the_hand_answer
        COMMAND test_opencfs --solve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples/spherical-capacitor
                ${CMAKE_CURRENT_BINARY_DIR}/opencfs-capacitor)
    # A quarter ring of copper carrying 100 A (study spec 4.17).
    add_test(NAME opencfs_solves_the_bent_busbar_to_the_hand_answer
        COMMAND test_opencfs --solve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples/copper-busbar
                ${CMAKE_CURRENT_BINARY_DIR}/opencfs-busbar)
    # The air in an organ pipe (study spec 4.18), closed at one end and at both.
    foreach(end open closed)
        add_test(NAME opencfs_rings_an_organ_pipe_${end}_as_by_hand
            COMMAND test_opencfs --solve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples/organ-pipe
                    ${CMAKE_CURRENT_BINARY_DIR}/opencfs-pipe-${end})
    endforeach()
    # Piezoelectric ceramic (study spec 4.20): a stack, exactly; a strip on steel; a bar both ways.
    # NEGATIVE CHECKS, 2026-12-27, each seen red: the coupling left out of the stress, two of the
    # stress's parts swapped, one poling for every ceramic, a force not divided by the area, a part
    # free to turn and ceramic with nothing held taken (test_opencfs); an unconnected electrode
    # written as joined, a free part's ways to move counted as resonances, the sides between two solids
    # left out (these solves); a resonance under a voltage taken (test_setup).
    add_test(NAME opencfs_moves_a_piezo_stack_as_by_hand
        COMMAND test_opencfs --stack $<TARGET_FILE:gf-study> ${CMAKE_CURRENT_BINARY_DIR}/opencfs-stack)
    add_test(NAME opencfs_bends_a_piezo_strip_as_by_hand
        COMMAND test_opencfs --solve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples/piezo-strip ${CMAKE_CURRENT_BINARY_DIR}/opencfs-strip)
    foreach(electrodes joined unconnected)
        add_test(NAME opencfs_rings_a_piezo_bar_${electrodes}_as_by_hand
            COMMAND test_opencfs --solve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples/piezo-bar ${CMAKE_CURRENT_BINARY_DIR}/opencfs-bar-${electrodes})
    endforeach()
    # 100 A through a wire in a tube of iron (study spec 4.19).
    add_test(NAME opencfs_solves_the_field_of_a_wire_in_iron_to_the_hand_answer
        COMMAND test_opencfs --solve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples/wire-in-iron-tube
                ${CMAKE_CURRENT_BINARY_DIR}/opencfs-wire)
    set_tests_properties(opencfs_moves_a_piezo_stack_as_by_hand opencfs_bends_a_piezo_strip_as_by_hand
                         opencfs_rings_a_piezo_bar_joined_as_by_hand opencfs_rings_a_piezo_bar_unconnected_as_by_hand
                         opencfs_solves_the_field_of_a_wire_in_iron_to_the_hand_answer opencfs_rings_an_organ_pipe_open_as_by_hand opencfs_rings_an_organ_pipe_closed_as_by_hand
                         opencfs_solves_the_spherical_capacitor_to_the_hand_answer
                         opencfs_solves_the_bent_busbar_to_the_hand_answer PROPERTIES
        ENVIRONMENT "GF_CFS=${CMAKE_SOURCE_DIR}/build-opencfs/install/bin/cfs" SKIP_RETURN_CODE 77 PROCESSORS 4 TIMEOUT 300)
endif()

# FEBio behind the toolkit door (febio/Model, PlotFile, Results, the adapter gf-febio; docs/febio.md).
add_executable(test_febio test_febio.cpp)
target_link_libraries(test_febio PRIVATE gf_febio)
target_compile_definitions(test_febio PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME febio_takes_a_static_step_and_its_plot_file_is_read COMMAND test_febio)
# Blocks that swell, are pressed and pulled, solved end to end where tools/build-febio.sh has built FEBio.
if(EXISTS ${CMAKE_SOURCE_DIR}/build-febio/install/bin/febio4)
    add_test(NAME febio_swells_presses_and_pulls_a_block_as_by_hand
        COMMAND test_febio --solve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples/swelling-gel ${CMAKE_CURRENT_BINARY_DIR}/febio-blocks)
    set_tests_properties(febio_swells_presses_and_pulls_a_block_as_by_hand PROPERTIES
        ENVIRONMENT "GF_FEBIO4=${CMAKE_SOURCE_DIR}/build-febio/install/bin/febio4" SKIP_RETURN_CODE 77 PROCESSORS 4 TIMEOUT 300)
endif()

# NEGATIVE CHECK, 2027-01-01, FEBio: the blocks solved red with the reactions left as FEBio signs them
# (three), with supports held by its "zero displacement", of which it tells no reaction (three), and with
# the swelling left out (four, and two cases of test_febio); test_febio red with an elastic support let
# through. Without GF_FEBIO4 the solve is skipped (77), not passed: a check of it has to name one.

# OpenFOAM's solid solver behind the toolkit door (openfoam/SolidCase,
# FieldFile, DualResults; the adapter gf-openfoam): the set-up as its
# files, worked by hand; what it cannot do refused by name; its own files
# for the box (fixture openfoam/box-tension, written by OpenFOAM 14) read
# and given to the mesh's nodes, the hand answer at every one.
add_executable(test_openfoam_solid test_openfoam_solid.cpp)
target_link_libraries(test_openfoam_solid PRIVATE gf_openfoam gf_mesh)
target_compile_definitions(test_openfoam_solid PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME openfoams_solid_solver_takes_the_set_up_and_gives_back_node_values COMMAND test_openfoam_solid)
# NEGATIVE CHECK, 2026-12-13, signals on every platform: test_toolkits
# killed by its own SIGTERM (exit 143) with catchSignals catching none.
# NEGATIVE CHECK, 2026-12-13, PATH and programs on every platform:
# test_toolkits red with pathWith putting its folder first again when it
# is there, and with programIn taking a file that does not run.
# NEGATIVE CHECK, 2026-12-13, the fluid's box in Properties: test_study's
# the_fluid_around_a_part_is_set_from_properties_as_a_box written first,
# red (no such fields), then the code.
# NEGATIVE CHECKS, 2026-12-13, the first flow (study spec 4.10), each test
# written first or seen red against the code taken out: a flow step's
# reading taken out, test_setup aborted (no outlets read); the water card
# red before the Fluid model was read (6 checks); a flow written as a
# CalculiX deck, red before its refusal; the flow case's walls given slip,
# red; the walls' nodes not held still, red (1e-1 off); a study's flow
# items put in its loads, test_study aborted (no inlet); the load form
# shown for a flow, the walkthrough red. The pipe through OpenFOAM with
# linearUpwind's gradient by Gauss's theorem: +1.39 % from
# Hagen-Poiseuille, over the 1 % the test holds it to; least squares:
# -0.28 %.
# OpenFOAM's steady incompressible flow (openfoam/FlowCase, study spec
# 4.10, added 2026-12-13): a flow step as the incompressibleFluid case,
# worked by hand for the pipe; what it cannot do refused by name.
add_executable(test_openfoam_flow test_openfoam_flow.cpp)
target_link_libraries(test_openfoam_flow PRIVATE gf_openfoam gf_mesh)
target_compile_definitions(test_openfoam_flow PRIVATE GF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME openfoams_flow_solver_takes_a_flow_step_as_its_case COMMAND test_openfoam_flow)
# The pipe flow example solved end to end by gf-study run through the
# OpenFOAM toolkit, where OpenFOAM is installed (skipped elsewhere, as in
# CI), held to Hagen-Poiseuille where the flow is developed. In a folder
# with a space and an apostrophe in its name, which OpenFOAM does not take:
# red, 2026-12-23, until its case was reached by a plain path (review).
add_test(NAME openfoam_solves_the_pipe_flow_example_to_hagen_poiseuille
    COMMAND test_openfoam_flow --solve $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            "${CMAKE_CURRENT_BINARY_DIR}/openfoam pipe's water")
set_tests_properties(openfoam_solves_the_pipe_flow_example_to_hagen_poiseuille PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 1200)
# A bent tube given hollow (examples/pipe-bend), its water found inside it,
# held to White's friction in curved pipes. NEGATIVE CHECK, 2026-12-23: red
# at 0.8 mm (-7.7 %).
add_test(NAME openfoam_solves_the_bent_tube_to_whites_friction
    COMMAND test_openfoam_flow --solve-bent-tube $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-bend)
set_tests_properties(openfoam_solves_the_bent_tube_to_whites_friction PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 1200)
# The turbulent pipe (examples/pipe-turbulent) by k-omega SST, held to
# Prandtl's law.
# NEGATIVE CHECKS, 2026-12-23, each seen red: k without its 1.5; no warning
# from y+ 0.2 to 30; the convection's gradient unlimited; an inlet's
# turbulence taken on a laminar step, or over 1 (test_setup); left behind
# when the step is made laminar, and "First increment" offered on a flow
# (test_study); the inlet's field hidden, and "Symmetry" cut at the panel's
# edge (the walkthrough; that last one green at first, asked before the
# form was laid out).
# OpenCFD's line of the same case, 2026-12-23, each seen red: the inlet
# blowing outward, its force.dat read as the Foundation's, the version of
# its Windows build with the folder's name; and test_toolkits' places by
# the alphabet (openfoam9 over 14), or taken over a program the user named.
# The toolkit a step names: the walkthrough's no_ccx_is_said_and_nothing_runs
# red while the window took any ready one.
add_test(NAME openfoam_solves_the_turbulent_pipe_example_to_prandtls_law
    COMMAND test_openfoam_flow --solve-turbulent-pipe $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-turbulent)
set_tests_properties(openfoam_solves_the_turbulent_pipe_example_to_prandtls_law PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 1200)
# The same pipe over time: still at its steady flow, then half as fast again.
# NEGATIVE CHECKS, 2026-12-24: test_openfoam_flow's a_turbulent_flow_over_time_
# case red with "bounded" kept, omega going with the square of the share too, no
# floor at rest, the ratio of viscosities kept at the first moment, the
# turbulence solved in the last pass alone; its y+ over all times red with the
# last one's. Without relaxation factors of 1 the pipe blew up at once (by hand).
# test_time_table's what_does_not_repeat_... red with another wall's periods
# taken (green at first: the test's walls repeated for as long), and with the
# whole time averaged.
add_test(NAME openfoam_speeds_the_turbulent_pipe_up_to_its_steady_flow
    COMMAND test_openfoam_flow --speed-up-turbulent-pipe $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-speeds-up)
set_tests_properties(openfoam_speeds_the_turbulent_pipe_up_to_its_steady_flow PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 1200)
# The sphere's drag (examples/sphere-flow) the same way. NEGATIVE CHECKS,
# 2026-12-22: the force's cases and the sphere red before the code; the run
# with OpenFOAM's environment read red as first found (the case given
# without -case: "Wrong number of arguments").
add_test(NAME openfoam_solves_the_sphere_flow_example_to_its_published_drag
    COMMAND test_openfoam_flow --solve-sphere $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-sphere)
# The pipe driven by a total pressure, to Hagen and Poiseuille's flow rate.
# NEGATIVE CHECK, 2026-12-24: an_inlet_at_a_total_pressure_... red with the
# pressure the case is solved about left in the inlet's.
add_test(NAME openfoam_finds_the_flow_a_pressure_drives
    COMMAND test_openfoam_flow --drive-pipe $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-driven)
set_tests_properties(openfoam_finds_the_flow_a_pressure_drives PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
# NEGATIVE CHECK, 2026-12-24: the node values' case red while a flow's results
# held the mesh's own tables.
# A parameter study's flows each begun from the nearest solved one, held to the
# same begun from still fluid.
add_test(NAME openfoam_begins_a_studys_flows_from_their_nearest
    COMMAND test_openfoam_flow --sweep-pipe $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-sweep)
set_tests_properties(openfoam_begins_a_studys_flows_from_their_nearest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
# NEGATIVE CHECK, 2026-12-28: red with a gf-study that begins each from still
# fluid. Planted and seen red: test_sweep, the inputs not taken over their
# ranges, not the middle case first, begun from the furthest, in one long chain,
# one inlet's ratio for all, a pressure inlet's; test_openfoam_flow, the pressure
# multiplied once, a list's length multiplied, the boundary left, a start in a
# flow over time, a start's folder anywhere, a start with no hash.
# And a_crash_is_not_told_as_numbers_that_grew, red as the adapter read the log before.
# Its water coming in fully developed (openfoam/InletProfile): the drop is
# Hagen and Poiseuille's over the whole length.
add_test(NAME openfoam_solves_the_pipe_developed_from_its_inlet
    COMMAND test_openfoam_flow --developed-pipe $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-developed)
set_tests_properties(openfoam_solves_the_pipe_developed_from_its_inlet PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
# The same from rest, over time, to Szymanski's series at every step.
# NEGATIVE CHECK, 2026-12-24: 36 % off with each step's velocity relaxed
# by 0.7. OpenCFD's pimpleFoam (tools/simplefoam-docker.sh): green, 1.1 % off.
add_test(NAME openfoam_starts_the_pipe_from_rest_as_szymanskis_series
    COMMAND test_openfoam_flow --pipe-from-rest $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-from-rest)
set_tests_properties(openfoam_starts_the_pipe_from_rest_as_szymanskis_series PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
# A cylinder that sheds its swirls (examples/cylinder-shedding) to Schaefer and
# Turek's benchmark 2D-2, what repeats told by core/TimeTable.
# NEGATIVE CHECKS, 2026-12-24: by Euler the lift is 0.61, by one pass a step
# the Strouhal number 0.215 (docs/flow-over-time.md); test_time_table's case
# red with one crest to a period.
add_test(NAME openfoam_sheds_swirls_behind_a_cylinder_as_the_benchmark
    COMMAND test_openfoam_flow --shedding-cylinder $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-cylinder)
set_tests_properties(openfoam_sheds_swirls_behind_a_cylinder_as_the_benchmark PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
# The square one in a turbulent stream (examples/square-cylinder), to Lyn and
# Rodi's measurements.
# NEGATIVE CHECKS, 2026-12-24: omega ran away on a finer mesh with k and omega
# second order in time and their correction for skewed cells unlimited (by hand,
# five variants; docs/flow-over-time.md): a_turbulent_flow_over_time_ holds the
# schemes, a_turbulence_model_that_ran_away_is_found the check, whose refusal
# was seen from a real run with its limit at 0.5.
add_test(NAME openfoam_sheds_a_turbulent_wake_as_measured
    COMMAND test_openfoam_flow --square-cylinder $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-square-cylinder)
set_tests_properties(openfoam_sheds_a_turbulent_wake_as_measured PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
# Inlets that vary over time: a pulsing pressure to Womersley's exact flow, and
# a shaped inlet to its table at every step.
# NEGATIVE CHECKS, 2026-12-24: the pulse red (and test_setup's case) with its
# repeating left out; test_study's red with the table left on a steady flow.
# OpenCFD's pimpleFoam (tools/simplefoam-docker.sh): green.
# The window's table: the walkthrough's a_flow_is_set_up_in_the_window, seen
# red while the form put an empty table in every steady inlet. The start from
# a steady flow: red while it was left at rest.
add_test(NAME openfoam_pulses_the_pipe_as_womersley
    COMMAND test_openfoam_flow --pulse-pipe $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-pulse)
set_tests_properties(openfoam_pulses_the_pipe_as_womersley PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
# The pipe's pressure drop against the mesh (gf-study converge STUDY).
# NEGATIVE CHECKS, 2026-12-23: red before converge took a study, as were
# test_convergence's cases of a finer study and a flow's values.
add_test(NAME openfoam_checks_the_pipe_flow_against_the_mesh
    COMMAND test_openfoam_flow --converge-pipe $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-pipe-converge)
set_tests_properties(openfoam_checks_the_pipe_flow_against_the_mesh PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 1200)
# And with wall layers on the sphere. NEGATIVE CHECK, 2026-12-23: red
# before the toolkit made their dual ("this mesh has other cells"), as
# was test_wall_layers' numbering of its cells (95 of 264 astray).
add_test(NAME openfoam_solves_the_sphere_with_wall_layers_to_its_published_drag
    COMMAND test_openfoam_flow --solve-sphere-layers $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-sphere-layers)
# Half of it, the box's side through its middle a plane of symmetry (a part
# that reaches its box, mesh/Mesher's fluidCut): twice its drag.
add_test(NAME openfoam_solves_half_the_sphere_to_half_its_drag
    COMMAND test_openfoam_flow --solve-half-sphere $<TARGET_FILE:gf-study> ${CMAKE_SOURCE_DIR}/examples
            ${CMAKE_CURRENT_BINARY_DIR}/openfoam-half-sphere)
set_tests_properties(openfoam_solves_half_the_sphere_to_half_its_drag
    openfoam_solves_the_sphere_flow_example_to_its_published_drag
    openfoam_solves_the_sphere_with_wall_layers_to_its_published_drag PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 1200)
# The box solved end to end by gf-study run through the OpenFOAM toolkit,
# where OpenFOAM is installed (skipped elsewhere, as in CI): GF_FOAMRUN
# names an installed foamRun when it is not on PATH.
file(GLOB GF_FOAMRUN_FOUND /opt/openfoam*/platforms/*/bin/foamRun)
list(SORT GF_FOAMRUN_FOUND COMPARE NATURAL)
list(POP_BACK GF_FOAMRUN_FOUND GF_FOAMRUN_LAST)
add_test(NAME openfoam_solves_the_box_through_its_toolkit_to_the_hand_answer
    COMMAND test_openfoam_solid --solve $<TARGET_FILE:gf-study> ${CMAKE_CURRENT_BINARY_DIR}/openfoam-box)
set_tests_properties(openfoam_solves_the_box_through_its_toolkit_to_the_hand_answer PROPERTIES
    SKIP_RETURN_CODE 77 TIMEOUT 600)
if(GF_FOAMRUN_LAST)
    set_tests_properties(openfoam_solves_the_box_through_its_toolkit_to_the_hand_answer
        openfoam_solves_the_pipe_flow_example_to_hagen_poiseuille
        openfoam_solves_the_turbulent_pipe_example_to_prandtls_law
        openfoam_speeds_the_turbulent_pipe_up_to_its_steady_flow
        openfoam_solves_the_bent_tube_to_whites_friction
        openfoam_solves_the_sphere_flow_example_to_its_published_drag
        openfoam_solves_half_the_sphere_to_half_its_drag
        openfoam_solves_the_sphere_with_wall_layers_to_its_published_drag
        openfoam_finds_the_flow_a_pressure_drives
        openfoam_solves_the_pipe_developed_from_its_inlet
        openfoam_starts_the_pipe_from_rest_as_szymanskis_series
        openfoam_checks_the_pipe_flow_against_the_mesh PROPERTIES
        ENVIRONMENT "GF_FOAMRUN=${GF_FOAMRUN_LAST}")
    # And from a shell that has read OpenFOAM's environment already, as its
    # users' do: foamRun then runs as it is, not through its bashrc.
    get_filename_component(GF_FOAM_INSTALL "${GF_FOAMRUN_LAST}/../../../.." ABSOLUTE)
    add_test(NAME openfoam_runs_where_its_environment_is_already_read
        COMMAND bash -c "source \"$0\" ParaView_TYPE=none >/dev/null 2>&1; unset GF_FOAMRUN; exec \"$@\""
                ${GF_FOAM_INSTALL}/etc/bashrc $<TARGET_FILE:test_openfoam_solid> --solve $<TARGET_FILE:gf-study>
                ${CMAKE_CURRENT_BINARY_DIR}/openfoam-box-environment)
    set_tests_properties(openfoam_runs_where_its_environment_is_already_read PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 600)
endif()

# NEGATIVE CHECKS, 2026-12-12, OpenFOAM's solid solver: the test cases
# written first; against the code as first written, the box through the
# toolkit red, its nodes 0.00157 mm off (cells' values taken at their
# centres), then 7.5e-5 (carried by a gradient that took the boundary
# faces' values), green without them (2.3e-6; OpenFOAM's own values 8.6e-7
# from the hand answer). The stress in OpenFOAM's order of components:
# a_stress_comes_back_in_calculixs_order_of_components red (the box in
# tension alone could not tell). Symmetry patches written as "patch":
# the box through the toolkit red, foamRun saying "patch type 'patch' not
# constraint type 'symmetry'". Each restored, green. Reactions (later
# the same day): the box's case red until they were made, then red again
# with the symmetry faces' stress left out (face 1 0 N, by hand -126000);
# green with it taken as OpenFOAM's symmetry condition does
# (125999.995 N).

# The same cases checked by OpenFOAM's own checkMesh, where OpenFOAM is
# installed (skipped elsewhere, as in CI): "Mesh OK.", and gf-study's
# measures (non-orthogonality at most and on average, skewness, aspect
# ratio) the same as checkMesh's to the places gf-study gives them. First
# run 2026-12-11 on OpenFOAM 14 (the Foundation's package for Ubuntu 26.04).
foreach(kind tetrahedra dual layers core fluid ground)
    set(name box-case)
    if(kind STREQUAL "tetrahedra")
        set(args --size 5 --case)
    elseif(kind STREQUAL "dual")
        set(args --size 5 --dual)
        set(name box-dual)
    elseif(kind STREQUAL "layers")
        set(args --size 5 --layers 3,4,5,6 --first-layer 0.5 --case)
    elseif(kind STREQUAL "core")
        set(args --size 2.5 --hex-core 2.5 --case)
    elseif(kind STREQUAL "ground")
        # The box standing on the ground, layers on its five wet faces.
        set(args --size 5 --around -10,-10,0,20,30,40 --layers 1,2,3,4,5,6 --first-layer 0.5 --case)
    else()
        # The fluid around the box, wall layers on the box's six faces,
        # the mesh's own cells (tetrahedra and prisms).
        set(args --size 5 --around -10,-10,-10,20,30,40 --layers 1,2,3,4,5,6 --first-layer 0.5 --case)
    endif()
    add_test(NAME openfoams_checkmesh_passes_the_${kind}_case_and_agrees_with_its_measures
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/openfoam/run-checkmesh.sh $<TARGET_FILE:gf-study>
                ${CMAKE_CURRENT_BINARY_DIR}/checkmesh-${kind} ${name} --
                ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/step/box.step ${args})
    set_tests_properties(openfoams_checkmesh_passes_the_${kind}_case_and_agrees_with_its_measures PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 300 PASS_REGULAR_EXPRESSION "Mesh OK, and the same measures")
endforeach()
# NEGATIVE CHECKS, 2026-12-11, checkMesh itself: with the average
# non-orthogonality as the mean of the angles (as it was), the four
# checkMesh tests red (the measures differ) and
# the_average_non_orthogonality_is_checkmeshs_angle_of_the_mean_cosine
# red (22.5 against 31.40); green with the mean cosine's angle.

add_test(NAME cli_converts_a_gmsh_mesh_with_its_physical_groups
    COMMAND gf-study convert ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/gmsh/box-hex20/box.msh
            -o ${CMAKE_CURRENT_BINARY_DIR}/convert-out-msh)
set_tests_properties(cli_converts_a_gmsh_mesh_with_its_physical_groups PROPERTIES
    PASS_REGULAR_EXPRESSION "wrote [^\n]*convert-out-msh/box\\.vtkhdf \\(a mesh: 193 nodes, 24 elements, 7 sets from its physical groups\\)")
# NEGATIVE CHECKS, 2026-11-16, stress and hand-off: all cases written
# first, red against stubs (stress 13 checks; hand-off 33; the CLI with no
# convert command). Then each rule undone, the suite run, restored:
#   he8 top and bottom swapped, te10 midside nodes 5 and 6 swapped: the
#     node-placement case red;
#   principal values with yz replaced by zx: the stress test red;
#   derived stress with yy and zz, or yz and zx, swapped: survived at
#     first (the bar is uniaxial, and permuting axes keeps its invariants);
#     now the cantilever's invariant case is red for both;
#   the writer not adding the provenance itself: survived at first (the
#     converter puts it on the grids); now the writer's own case is red;
#   the converter not putting it on the grids: the provenance case red;
#   a time point per dataset: the increments and CLI tests red;
#   the .pvd timestep written as the index: the writer case red;
#   no convert command: the CLI test red.
# Opened in ParaView 6.2.0 (Flatpak pvpython), 2026-11-16: bar-increments'
# four time points (tip uz 0.025 to 0.1), the cantilever's 480 quadratic
# tetrahedra, every array by name, the provenance.

# NEGATIVE CHECKS, 2026-11-16, sets and VTKHDF: the 5 hand-off cases and
# the CLI test written first, red against stubs (no sets, "not written
# yet"). Then each rule undone, the test run, restored:
#   the writer always giving the first time point: the VTKHDF case red;
#   no provenance added by the writer: the provenance case red;
#   node sets as poly-vertices, not vertices: the VTKHDF case red;
#   a set's point data taken from the wrong points: the VTKHDF case red;
#   members missing from the results not said: that case red;
#   set ids taken as places (id - 1): survived at first (every fixture is
#     numbered 1 to n); the renumbered-bar case is now red.
# Opened in ParaView 6.2.0 (Flatpak pvpython, its VTK 9.7.1), 2026-11-16:
# bar-increments' four time points (DISP z 0.025 to 0.1), every array, the
# assembly with Model, NodeSets (NALL, FIXED, PULLED, X0, Y0), ElementSets
# (EALL). NOT seen there: the provenance. It is in the file (each block's
# FieldData, with per-step offsets; VTK 9.5 reads it back), but VTK 9.7.1's
# reader drops field data on every block of a collection, even from a file
# its own writer made (checked: a plain grid keeps it).

# NEGATIVE CHECKS, 2026-11-16, against cgx (fixtures */cgx-reference.txt,
# from cgx 2.21 by cgx-reference.py): written against the finished code,
# so first seen failing on the tolerance itself (uniaxial PS2 = 0 shown by
# cgx as 0.000001: single precision, now allowed as 4.8e-7 of the tensor's
# size). Then each rule broken, the test run, restored:
#   SYZ and SZX swapped before deriving: the cantilever red (2720 values);
#   von Mises 1e-4 relative off: every fixture red, at about 50 times the
#     tolerance;
#   PS2 and PS3 swapped: the cantilever red.

# NEGATIVE CHECKS, 2026-11-16, shells, plane elements and beams (fixtures
# shell-*, plane-cps4, beam-*, from strips.py): the reader and hand-off
# cases written first, red (types 8, 10, 12 unknown to the reader; tr3 and
# qu4 not mapped). The expanded-shell set case was green from the start (it
# records what the set code already did). Then each mapping broken, the
# test run, restored:
#   qu4 twisted, qu8 and tr6 middles turned: the strip case red; the
#     twisted qu4 only by the new corner-turn check (green without it);
#   be3 as end, middle, end: survived at first (a quadratic edge has no
#     edges, so no midpoint was checked); the edge's own midpoint check
#     added, and it is red.
# The strips also match cgx 2.21 at every node (cgx-reference.txt).

# The build stamp is taken at every build, not at configure time: files
# written by GridForge carry it as provenance.
add_test(NAME the_build_reported_is_the_source_built
    COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:gf-study> -DSRC=${CMAKE_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check-build-stamp.cmake)
# NEGATIVE CHECK, 2026-11-16, build stamp: written against the configure-
# time stamp, with an empty commit made and dropped again, building without
# reconfiguring: red ("reports build 53764798fb71-dirty, but the source
# is" the new commit). With the build-time stamp, the same: green.
# NEGATIVE CHECKS, 2026-12-12, the window's redesign (docs/window-redesign.md):
# step 1, the view's share of the window: red at 34 % before the docks
# were rearranged, the row over the view red before the step and result
# controls moved into it. Step 2, the softer selection: the palette case
# red while the selection was full ember. Step 3, the legend: test_legend
# red against a stub (every case), the walkthrough's legend case red
# before the window used it; the row squeezed by a long field name (the
# Model tab scrolled away, Step folded) red with the plate's field names
# before the colour chooser kept its width.
# Steps 4, 5 and 10, the outline, the caption and the mesh over the
# colours: test_results_file's outline case red before the frame carried
# them; test_legend's caption cases red against a stub; the walkthrough's
# results case red (the caption missing, one actor where two) before the
# window drew them.
# Step 8, two meshes told apart: test_study's case red before the rows
# were named by their steps; the walkthrough's case red with the window's
# old fill (every mesh row given the made mesh's counts: the quadratic
# row read "32934 tetrahedra, 7064 nodes", as David's screenshot showed).
# Step 9, the faces an item acts on: test_study's case red against a stub.
# The walkthrough's face check stayed green with the window's old rule
# (groups only), because a load's form already lit its faces: the window
# part is held by the walkthrough, the rule by test_study.
# Step 7, the tree as a checklist: test_study's case red before the outline
# carried a status (every row); the walkthrough's case red before the
# window put the status and its badge on the rows.
# NEGATIVE CHECK, 2026-12-13, the freeze case's second try: with the limit
# set to 50 ms both tries ran (81 and 60 ms) and the case was red.
# NEGATIVE CHECKS, 2026-12-14, the window at a laptop's size (David: FreeCAD,
# tomviz and Range FEA work small, so GridForge must): the_view_gets_most_of_
# the_window red with the left column back at 430 pixels (42 % at 1366 by
# 768, under the 45 % held); the_study_tree_names_its_items_... red with the
# value column shown and with the column at 430; the_layout_left_is_the_
# layout_found_next_time red with saving and restoring left empty.
# NEGATIVE CHECKS, 2026-12-14, the left column and the run rows (David's
# 1050 by 750 screenshot): the_study_tree_has_most_of_the_left_column red at
# the old 470 over 330 (0.61); a_tabbed_panel_is_named_once red with every
# title bar shown (Properties' contents 20 pixels down), and red at the drag
# without QMainWindow::GroupedDragging (the tab dragged away floated
# nothing); a_step_under_runs_says_its_state_by_a_badge red with the run
# rows iconless, and red at "not known" while a gf-study that cannot start
# left the rows saying "checking..." for good (QProcess never finished).
# NEGATIVE CHECK, 2026-12-14: a_step_under_runs_says_its_state_by_a_badge red
# with the run rows' names left plain (David could not find the badges).
# NEGATIVE CHECKS, 2026-12-14, David's four (the look reviewed):
# a_run_without_its_record_is_shown_but_not_called_solved red with every
# run taken as recorded ("Run 1 solved." over an amber solve), and
# test_next_step red without the Unrecorded outcome; a_step_under_runs_...
# red with Runs on Jobs' play icon; the_view_gets_most_of_the_window red
# with the increments' toolbar shown on Model; the_model_fills_the_view_
# when_opened_and_reset red at VTK's reset alone (49 % of the view), and,
# once the measure failed a box past the view's edge, red with the box
# sized but not centred (the dogbone and the buckled column, whose top
# was cut off, both crossed an edge).
# NEGATIVE CHECKS, 2026-12-14, the ports' stand-ins: fake_ccx.cpp checked
# byte for byte against the shell stand-in it replaces (log, .sta, .cvg,
# .frd, plain and FAKE_CCX_DIFFER, and -v); run-checkmesh.sh's one-line
# comparison (plain sh) red with the measures taken as differing.
# NEGATIVE CHECK, 2026-12-14, stand_in_mesher.cpp: test_mesh_run's crash
# case red with the stand-in ending normally when named "crashing".
# NEGATIVE CHECK, 2026-12-14, checkStudy on Windows: test_study_run's
# "cannot write steps/hashes.json" red on Windows CI before checkStudy
# closed the hashes it had read (Linux replaces an open file, so it is
# red only there).
# NEGATIVE CHECKS, 2026-12-14, the run row in Properties and the legend:
# a_step_is_run_again_from_its_line_under_runs red ("up to date (run 1)"
# in Properties after run 2) before refreshRuns showed the selected row
# again. The legend (David: its title centred over the bar, the legend
# centred top to bottom and to the right, its notes in the caption):
# the_legend_is_centred_on_its_bar_... red against a stub and against a
# legendPlace with its foot at 0.12 of the view and its title 20 pixels
# off the bar; the_results_are_read_off_the_windows_thread's drawn check
# red against the latter too (title 1010.5 to 1104.5, bar 1025 to 1050);
# test_legend's legendNoteLine cases did not link before it was written.
# NEGATIVE CHECK, 2026-12-14, a stopped adapter's solver: test_calculix_
# adapter's a_killed_adapter_takes_its_ccx_with_it red on Linux ("ccx
# 2761110 still running") before core/ProcessTree; on Windows its locked
# files were the walkthrough's on CI (kill() ends the adapter alone there).
# NEGATIVE CHECKS, 2026-12-14, Windows (CI, run 49367367716): the run rows
# read "up to date (run 1)\r" (three walkthrough cases) before gf-study's
# output was read in text mode; stop_ends_a_refine_... (54 s) and
# closing_the_window_during_a_solve_... (10 s) red before askToStop ended
# the process at once there, where terminate() never reaches a console
# program.
# NEGATIVE CHECK, 2026-12-14, a file replaced while it is read: on Windows
# (CI run 49383094119) a comparison could not be taken out, "cannot write
# study.json: Access is denied", before core/FileWrite tried again while a
# reader held it. test_file_write cannot be red on Linux, which replaces a
# file being read; its red is that Windows run.
# NEGATIVE CHECK, 2026-12-14, the window's panels on closing: under the
# sanitizers (check's sanitized job, run 49400241202, and tools/sanitize.sh
# here) the walkthrough's first case stopped at "downcast of address ...
# which does not point to an object of type 'MainWindow'", a panel's
# visibilityChanged reaching nameDocksOnce from QWidget's destructor;
# green once ~MainWindow disconnects the panels first.
# NEGATIVE CHECK, 2026-12-15, test_process_tree: red against stopAndWait
# returning false unasked (all three cases); its "ignores the ask" case was
# also red once against the real one, the stand-in asked before it had set
# itself to ignore it, so it now says "ready" first and the test waits.
# NEGATIVE CHECK, 2026-12-24, test_process_tree: what_a_program_started red with
# the program ended alone, as the window ended gf-study status; two such were
# found waiting, one for 100 minutes.
# Green at first without the fix: the second stand-in ended of itself,
# writing to the first one's closed pipe.
# NEGATIVE CHECK, 2026-12-15, test_results_view: red before gui/ResultsView
# existed (it did not build); its first frame case was then wrong itself
# (a displacement big enough to show the outline at true scale), mended
# before the view was written.
# NEGATIVE CHECK, 2026-12-15, test_group_form: red before gui/GroupForm
# existed (it did not build), then red in its five editing cases while the
# test's study copy lacked box.step (every edit refused by the study's
# check), green once copied as the walkthrough copies it.
# NEGATIVE CHECK, 2026-12-15, test_contact_form: red before gui/ContactForm
# existed (it did not build).
# NEGATIVE CHECK, 2026-12-15, test_compare_form: red before gui/CompareForm
# existed (it did not build).
# NEGATIVE CHECK, 2026-12-15, test_step_forms: red before gui/StepForms
# existed (it did not build).
# NEGATIVE CHECK, 2026-12-15, test_study_process: red before
# gui/StudyProcess existed (it did not build); its status case was then
# red against gf-study itself, the test expecting the input step "part"
# among the states, which gf-study status does not list: the test mended
# to what gf-study says (mesh, solve).
# NEGATIVE CHECKS, 2026-12-23, heat (study spec 4.11), each rule broken and
# put back: a temperature written as typed, not in kelvin, test_load_choice
# red; a heat step with nothing setting its temperature let through,
# test_deck_writer red; a support asked for in a heat step, test_next_step
# and the heat walkthrough red; the results left in kelvin, the heat
# walkthrough red (its range). The walkthrough was also red against the
# load form as it was: "Film" cut off at the panel's edge.
# NEGATIVE CHECK, 2026-12-23, the heat through held faces: a shared edge's
# nodes counted with both faces, and the heat's sign turned, each broken in
# calculix/HeatFlow and put back: test_calculix_adapter red in the edge
# case, then in both.
# NEGATIVE CHECKS, 2026-12-23, the fluid inside a part (mesh/FluidInside),
# each broken and put back, test_mesher red: every hole of an opening's
# face capped (the bolt holes' too); an opening whose outer border the
# fluid reaches let through; the space's volume not looked at (first green,
# until the case with no openings given was written).
# NEGATIVE CHECKS, 2026-12-23, the fluid inside picked in the window: groups
# of faces carried over unasked, test_study red; the banner still asking for
# a part's material, test_next_step red; the mesh's Properties wider than
# their panel (282 in 266, before long labels wrapped), the walkthrough red.
# NEGATIVE CHECKS, 2026-12-23, the check against the mesh from the window:
# the hot tube's 0.1 % scatter called a sharp corner's growth, seen with
# the real ccx before it was mended (test_convergence holds it). The
# fingerprint not compared: test_convergence red.
# NEGATIVE CHECK, 2026-12-26: another plan's table written over, test_sweep_run red.
# And no word on very flat elements, test_mesh_quality red.
# And the turbulence's residuals left out, and y+ past the law in places not said: test_openfoam_flow red.
# And a solid inside out not turned: test_mesher red.
# NEGATIVE CHECKS, 2026-12-26, the review before 1.0 (docs/review/2026-12-26.md),
# each fix taken out and put back, its test red: a plan's Gmsh script run
# without being allowed, a link to the study's folder taken for another
# folder, and a check written into somebody's own folder, test_sweep_run; a
# program a toolkit only requires left out of what is allowed, and a
# toolkit's contents left out of the fingerprint, test_toolkits; an order
# above 2 believed, and unequal ratios with R over 1 called diverging,
# test_convergence; a part that is not held solved, an old gravity kept beside
# a new one, and other groups' pressures dropped, test_deck_writer; a sliver
# cut k by k, cli_a_long_rod_asks_for_few_size_points; a pressure written in
# single precision, test_results_handoff; the Reynolds number by A / P,
# test_openfoam_flow; Run going on without what is typed, no run recorded
# after the mesh was made again, a load's form wiped by one more face, a
# material put on solid 1 alone, the mesh made again for a material, and Open
# in ParaView in no menu, the walkthrough; the rest of a group left without
# its material, test_study.

# The man page is what gf-study --help says (tools/make-man.py makes it).
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND AND UNIX)
    add_test(NAME the_man_page_says_what_help_says
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/make-man.py $<TARGET_FILE:gf-study> --check)
endif()

# NEGATIVE CHECKS, 2026-12-26, the same review's second group, each fix taken
# out and put back, its test red: a write judged by "not below 0",
# test_file_write; what HDF5 left open of a file cut short walked through
# (a crash), cli_says_a_full_disk_at_4_blocks and its like; labels left to
# guess whether they are HTML, the close not asked about, the first
# ParaView folder taken for the newest, the study read again over a new
# item's form, and that form not left by a click, the walkthrough; no size
# from the curve for Gmsh, test_gmsh_adapter (green at first: the thin wall
# beside the hole had made it fine; now without walls); a loose face kept,
# test_mesher; an inside face passed over, test_deck_writer; "0,5" read as two
# values, test_sweep; no word on reactions, test_results_handoff. The mesh of
# billions ran its minute out before its limit.
# NEGATIVE CHECKS, 2026-12-28, the review of what is new since 1.0
# (docs/review/2026-12-28.md), each test red on the code before its fix: a
# moving part left behind by its group's new name, test_study; a capacitance
# with a moved support, and "%1" in a material's name, test_opencfs; an inlet
# shut at the first moment, test_openfoam_flow; "start": "still" lost,
# test_sweep, and the window's panel, the walkthrough; a model's components not
# looked at, test_reduced_model; a foam's exponent by 0, test_foam_fit. The
# strain's zero, each planted in turn, test_test_curve: another test's file
# believed, one with nothing determined, another program's, the zero added,
# results.json not looked for, the study's own not used. The training's 0 / 0
# was seen by calling the old function (nan, inf), not by the whole test.
# NEGATIVE CHECKS, 2026-12-29, a camera's field beside a solve, each planted
# alone and seen red. test_field_compare: the face seen from inside, the
# force not times the model's share, the reference photograph's force
# forgotten, the grips' turn left in, a mirrored movement not turned, a
# radius closed instead of open, small strain for Green-Lagrange, landmarks
# that do not fit let by, no slack at the solve's end. test_outer_surface:
# the farther of two corners, a round edge before its corner, an ellipse
# taken for a circle (green at first: no part there had one; duct-mitre
# has). The walkthrough, red before its fix: a landmark's click while the
# results show, a kept field opened again (a crash), and a comparison run
# from the window left without its record, "not run yet" in the tree.
# NEGATIVE CHECKS, 2026-12-29, the same review's three small ones, each test
# red on the code before its fix: a step's kind that is no word, test_setup;
# an impact's first time without a force, test_impact; a strain where the
# test measured no force, test_test_curve.
# NEGATIVE CHECKS, 2026-12-31, the review before 1.1 (docs/review/2026-12-31.md),
# each test red on the code before its fix: another scan under the same name,
# test_convergence; "%1" and "%2" in a part's and a material's names,
# test_orientation (the deck) and test_mesh_to_ccx (what is said of a limit).

# Materials: how pre-processors let the user pick and assign them

Survey date: 2026-12-14, asked for by David after the Add Material form
proved hard to use. The companion of
[loads-and-supports.md](loads-and-supports.md), made the same way:
official manuals, help pages and tutorials, and for open source the code
itself. Every fact has its source in brackets, listed at the end. "Not
checked" means no official source was reached. No program was run.

All five claims hold, with two corrections. In ANSYS, Engineering Data is itself saved inside the project, and the libraries sit beside it as separate sources. In COMSOL, the library you get for free is small; the large one is a separately bought product. "Not checked" means I could not reach an official source for that point. The SolidWorks help returns "Access Denied" or a JavaScript shell to my fetches, so its facts below come from help.solidworks.com text as the search engine quoted it, not from pages I read myself.

## 1. At a glance

| Program | Library | Own library, file format | Assigned to | Nonlinear in the same place | Temperature-dependent in the GUI | Source kept |
|---|---|---|---|---|---|---|
| ANSYS Workbench | 11 sample libraries incl. GRANTA (hundreds of records) [1] | yes; export as MatML 3.1 XML [2][3] | bodies/parts, or a Material Assignment object scoped to many bodies [4] | yes, hyperelastic and plasticity models in Engineering Data [5] | yes, f(T) marked per property [5] | yes, Mechanical shows the source library [6] |
| Abaqus/CAE | .lib material libraries; shipped contents not checked [7] | yes, .lib plug-in files [7] | material, then section, then section assignment to part, region or element set [8][9] | yes, hyperelastic and hyperfoam in the material editor [10] | yes, "Use temperature-dependent data" adds a Temp column [11] | not checked |
| COMSOL | Built-in (typical values) plus about 20 domain libraries; Material Library add-on with 18,800+ materials [12][13] | yes, User-Defined Library saved as an .mph file [14] | domains (also boundaries, edges, points); later materials override earlier ones [15] | plasticity and hyperelastic are physics nodes taking values "From material" [16] | yes, properties as functions of T [17] | not found |
| SolidWorks Simulation | SOLIDWORKS materials library (size not checked) | yes, Custom Materials.sldmat [18] | bodies via Apply/Edit Material [18] | yes, plasticity and hyperelastic model types [19] | yes, Tables & Curves tab [19] | not checked |
| FreeCAD FEM | 208 .FCMat cards in the source tree, 118 of them metals [20] | yes, YAML .FCMat with UUIDs; user and custom folders [20][21] | References to solids, faces or edges [22] | separate MaterialMechanicalNonlinear object, hardening only [23] | models exist (Arrays), but the CalculiX writer uses scalars only [20][24] | yes, UUID and MaterialName stored [22] |
| PrePoMax | "several materials built in", materials.lib [25] | yes, several .lib files (JSON), or .inp import/export [25] | material in a section, section to region [25] | plasticity only (iso, kin, combined) [25] | yes, "Use temperature dependent data points" [25] | not stated |
| ElmerGUI | egmaterials.xml, 23 materials [26] | yes, extra XML files in edf-extra [27] | bodies ("Apply to bodies") [28] | not checked | not checked | name only [27] |
| Fusion Simulation | Fusion Material Library, read-only [29] | yes, via Favorites/custom library [30] | components, per study ("Study Materials") [29] | hyperelastic page exists [31] | yes, Advanced property set [32] | shows same as model or different [29] |
| Altair Inspire | small default library [33][34] | yes, My Materials, saved locally [33][34] | parts, via the Parts and Materials table or right-click [34] | not checked | not checked | not checked |
| Mecway | none ("does not include a materials database") [35] | yes, .liml files in a library folder [35] | components (element groups) [35] | yes, plastic and hyperelastic types [35] | only conductivity and specific heat [35] | not checked |
| Salome-Meca/AsterStudy | Aster Materials Catalog via INCLUDE_MATERIAU (full sheets EDF-intranet only) [36] | not checked | DEFI_MATERIAU, then AFFE_MATERIAU on TOUT or GROUP_MA [37][38] | yes, same command (e.g. ELAS_HYPER) | yes, ELAS_FO plus AFFE_VARC TEMP [37] | not checked |

## 2. Notes per program

ANSYS: Claim 1 confirmed with one nuance. Engineering Data is "a resource for material properties used in an analysis system", and it is "automatically saved when the project is saved"; libraries are "saved and used in subsequent projects and by other users" [5][3]. So it holds the project's own copy, and the libraries are separate sources. Mechanical assigns by body; by default each body gets its own matid [4]. The material view shows the library a material came from [6].

Abaqus: Claim 2 confirmed. "Most sections must refer to a material name"; a section goes to a part, a region or an element set, and the last overlapping assignment wins [8][9]. Library materials are copied into the model [7]. Sources are the official Dassault docs as hosted by Virginia Tech (2025); help.3ds.com was not reached.

COMSOL: Claim 3 holds only partly. The free Built-in library holds "examples of typical values"; the large library is a paid add-on [12][13]. Values are edited directly in the Value column [15], and a domain's material can be overridden by a later one [15]. No official page I found says the library source is recorded.

SolidWorks: Claim 3 holds in spirit (a library to pick from), but only custom-library materials can be edited [18]. Simulation materials are separate from the CAD material [18].

FreeCAD: Claim 4 confirmed from source (main branch, commit a3f9fc5). Cards are YAML with General.UUID, Inherits and per-model UUID blocks [20]. Hyperelastic models (Mooney-Rivlin, Ogden, Yeoh, Arruda-Boyce) exist as material models, but the CalculiX writer does not use them [20][24]. Libraries come from four places: built-in, workbenches, the config folder and a custom folder [21].

PrePoMax: Claim 5 confirmed, but the exchange format is not a separate one. Manual 5.2.5 says you either send the whole materials.lib file or a small .pmx model holding the material. Since 1.3.0 there are extra library files, which are unit aware, and .inp import/export, which is not unit aware [25]. The manual lists no hyperelastic model.

ElmerGUI: The library is a plain XML list of constant values. Picking a material copies its values and name into the editor; nothing else records where they came from [27].

Fusion, Inspire, Mecway, AsterStudy: Fusion applies the study material per component and marks whether it differs from the design [29]. In Inspire the system library is read-only [34]. Mecway has no database and uses .liml model files as libraries [35]. In AsterStudy, materials are commands placed from the "Material/Define a material" and "Assign a material" toolbars [39].

## 3. Sources

- [1] https://ansyshelp.ansys.com/public/views/secured/corp/v261/en/wb_eda/eda_ansys_matlib.html
- [2] https://ansyshelp.ansys.com/public/Views/Secured/corp/v251/en/wb_eda/eda_exportlib.html
- [3] https://ansyshelp.ansys.com/public/views/secured/corp/v261/en/wb_eda/eda_access.html
- [4] https://ansyshelp.ansys.com/public/views/secured/corp/v261/en/wb_sim/ds_material_assignment.html
- [5] https://ansyshelp.ansys.com/public/views/secured/corp/v261/en/wb_eda/eda_transient.html and https://ansyshelp.ansys.com/public/Views/Secured/corp/v261/en/wb_eda/eda_overview.html
- [6] https://ansyshelp.ansys.com/public/Views/Secured/corp/v242/en/wb_sim/ds_eda_mat_data_pane.html
- [7] https://docs.software.vt.edu/abaqusv2025/English/SIMACAECAERefMap/simacae-c-prplibraryoverview.htm
- [8] https://docs.software.vt.edu/abaqusv2025/English/SIMACAECAERefMap/simacae-c-prppropsection.htm
- [9] https://docs.software.vt.edu/abaqusv2025/English/SIMACAECAERefMap/simacae-t-prpassignsection.htm
- [10] https://docs.software.vt.edu/abaqusv2024/English/SIMACAECAERefMap/simacae-t-prpmechanicalelastichyperfoamdirect.htm
- [11] https://docs.software.vt.edu/abaqusv2025/English/SIMACAECAERefMap/simacae-t-prpmaterialtempdep.htm
- [12] https://doc.comsol.com/6.4/doc/com.comsol.help.comsol/comsol_ref_materials.25.03.html
- [13] https://doc.comsol.com/6.4/doc/com.comsol.help.matlib/MaterialLibraryUsersGuide.pdf
- [14] https://doc.comsol.com/6.4/doc/com.comsol.help.comsol/comsol_ref_materials.25.58.html
- [15] https://doc.comsol.com/6.4/doc/com.comsol.help.comsol/comsol_ref_materials.25.12.html
- [16] https://doc.comsol.com/6.4/doc/com.comsol.help.sme/sme_ug_membrane.11.07.html
- [17] https://doc.comsol.com/6.4/doc/com.comsol.help.comsol/comsol_ref_materials.25.04.html
- [18] https://help.solidworks.com/2024/English/SolidWorks/Cworks/r_material_editor.htm (search-quoted)
- [19] https://help.solidworks.com/2015/English/SolidWorks/cworks/HIDD_DLG_MATEDITTAB_TABLESCURVES.htm and https://help.solidworks.com/2016/english/solidworks/cworks/c_plasticity_von_mises_model.htm (search-quoted)
- [20] https://github.com/FreeCAD/FreeCAD/tree/main/src/Mod/Material/Resources
- [21] https://github.com/FreeCAD/FreeCAD/blob/main/src/Mod/Material/App/MaterialManagerLocal.cpp
- [22] https://github.com/FreeCAD/FreeCAD/blob/main/src/Mod/Fem/femobjects/material_common.py
- [23] https://github.com/FreeCAD/FreeCAD/blob/main/src/Mod/Fem/femobjects/material_mechanicalnonlinear.py
- [24] https://github.com/FreeCAD/FreeCAD/blob/main/src/Mod/Fem/femsolver/calculix/write_femelement_material.py
- [25] https://prepomax.fs.um.si/wp-content/uploads/2025/10/PrePoMax-v2.4.0-manual.pdf (sections 5.2 to 5.2.5, pp. 26 to 30)
- [26] https://github.com/ElmerCSC/elmerfem/blob/devel/ElmerGUI/Application/edf/egmaterials.xml
- [27] https://github.com/ElmerCSC/elmerfem/blob/devel/ElmerGUI/Application/src/materiallibrary.cpp
- [28] https://github.com/ElmerCSC/elmerfem/blob/devel/ElmerGUI/Application/src/mainwindow.cpp
- [29] https://help.autodesk.com/cloudhelp/ENU/Fusion-Simulate/files/GUID-0FE730BE-E39E-4190-A043-857702518429.htm
- [30] https://help.autodesk.com/cloudhelp/ENU/Fusion-Simulate/files/SIM-ADD-CUSTOM-MATERIAL-TASK.htm
- [31] https://help.autodesk.com/cloudhelp/ENU/Fusion-Simulate/files/GUID-B6C9DD0F-0CC5-43F9-BD94-49EDF335BF19.htm (not opened)
- [32] https://help.autodesk.com/cloudhelp/ENU/Fusion-Simulate/files/SIM-TEMP-DEP-MATERIALS-CONCEPT.htm
- [33] https://help.altair.com/inspire/en_us/topics/inspire/materials/materials_inspire_c.htm
- [34] https://help.altair.com/inspire/en_us/topics/inspire/materials/materials_create_inspire_t.htm and https://help.altair.com/inspire/en_us/topics/inspire/materials/materials_tool_inspire_c.htm (search-quoted)
- [35] https://mecway.com/manual.pdf (Version 37, sections 1.4 and 8.1 to 8.6)
- [36] https://docaster-en-codeaster-doc-4113bb35b8213385c636b94f1536856d7f617.gitlab.io/manuals/man_u/u4/u4.43.02/Catalogue_Mat_riaux_Aster.html
- [37] https://docaster-en-codeaster-doc-4113bb35b8213385c636b94f1536856d7f617.gitlab.io/manuals/man_u/u4/u4.43.03/Op_randes.html
- [38] https://ericca.uqtr.ca/fr14.4/man_u/u4/u4.43.01.pdf (DEFI_MATERIAU, not opened)
- [39] https://docaster-en-codeaster-doc-4113bb35b8213385c636b94f1536856d7f617.gitlab.io/manuals/man_s/sv1/sv1.01.02/Cr_ation_du_cas.html (search-quoted)

Caveat: the DocAster GitLab site looks like code_aster's own English documentation, but I did not check who owns it.

# FEMi3D — handoff notes

This project lives in `FEM3D\ThermalSolver` (called `ComputationalCore` until 2026-12-24) since 2026-12-23; the git repository is the `FEM3D` folder above it.
All paths in these notes are relative to `ThermalSolver`.

Read this first in a new session. Last updated 2026-12-09 late evening (end of the session that wrote the agent loop
`python/agent.py`, its tests, the tool-calling/RAG/fine-tuning tutorial and the future-work slide).
Earlier the same day: the JSON API, `Session`, the Python tool layer and the Windows build.

## 1. Goal and deadline
- Job-interview demo on **2026-12-14**: a modular 3D finite-element heat solver on voxel grids whose functions are
  described in a JSON schema, so a local 8–9B LLM can run a full simulation from a plain-language problem description.
- The whole architecture will be presented, so every design choice must be explainable (sections 5 and 6).
- Math booklet (theory, derivations, code excerpts, diagrams; a Claude Doc, kept in sync with the code):
  https://claude.ai/artifact/87b8HvbGN3fux6LM9cKiMS
  It now ends with a section "LLM tool interface (Session API)" with a call-path diagram.
- Tutorial for the user (a Claude Doc): "Tool calling, RAG and fine-tuning for FEM3D"
  https://claude.ai/artifact/NdPssyMx3iXrsSxwwxRSGe
  End-to-end architecture (2 processes, 1 HTTP link; diagram), who holds what state, one tool call traced through 9 hops,
  running agent.py against Jan (settings, first-run steps, troubleshooting), the MCP alternative, a 16-turn sequence
  diagram, failures per hop, RAG vs tool calling, fine-tuning step by step, evaluation, roadmap, glossary, and 13
  interview questions with answers. Edit it with the Claude Docs tools. The user edited one paragraph in
  "What tool calling is" (trimmed it); keep that.
- Future-work slide (Slides artifact, 1 slide, Space Grotesk + Inter, orange accent #C2410C on #FBFBF8):
  https://claude.ai/artifact/7L5XW7tJPWFfh5LNGoatgD — Built: tool calling / Next: measure / Future: RAG, fine-tuning,
  with the gate "fine-tune only if the eval shows repeated errors a better prompt cannot fix". Has speaker notes.

## 2. Status at a glance

| Part | State | Where |
| --- | --- | --- |
| Core solver (C++17, Eigen) | Done | `include/` (18 headers), `src/` (14 library sources + `main.cpp`, `bindings.cpp`) |
| JSON tool schema (31 tools) | Done, v0.4.0 | `schemas/api.json` |
| Mixed element types (Hex8, Prism6, Pyramid5, Tet4, Tet10) | Core done 2026-12-21, tested on Linux; **MSVC build pending** | section 5.1 |
| Meshing: LLM tools -> `Mesher` interface -> Netgen (Gmsh until 2026-12-31) | Done 2026-12-21, tested on Linux with Gmsh 5.0.0 and scripted calls; **MSVC build and a live LLM run pending** | `../Meshing/`, `python/part_tools.py`, section 6.2 |
| Material library (JSON) | Done 2026-12-21, tested on Linux; **MSVC build pending** | `materials/materials.json`, `include/material_library.h`, `src/material_library.cpp` |
| `Session` API (one method per tool) | Done | `include/session.h`, `src/session.cpp` |
| Python module `pyfem3d` | Done | `src/bindings.cpp` (pybind11 v3.0.1, vendored) |
| JSON dispatcher `ToolRunner` | Done | `python/fem3d_tools.py` |
| Example: demo plate as 15 tool calls | Done, runs clean | `examples/plate_laser.json` |
| C++ tests | 57/57 pass (34 core + 12 Session + 4 material library + 7 mesh import) | `tests/*.cpp` (gtest) |
| Python tests | 55/55 pass (51 here + 4 in `../Meshing/tests`), 2026-12-28 | `tests/python/`, `../Meshing/tests/` (pytest) |
| Linux build (g++ 11) | Passes | — |
| Windows build (MSVC 19.44, VS 2022 Community) | Passes, 0 warnings | `build_msvc.bat` |
| Booklet section on Session/API | Done | booklet link above |
| Chat loop `orchestrator.py` | Used by the workbench (through `server.py`) and from the command line | `python/orchestrator.py`, `tests/python/test_orchestrator.py` |
| Evaluation set + success rate | Not started | planned `examples/eval/` |
| Fine-tuning (optional) | Not started | — |
| Slides / demo script | Not started | — |

Reference results (plate example, `examples/plate_laser.json`): 4320 voxels, 5600 nodes, 80 steps, 267 Newton
iterations, peak 923 K at t = 2.0 s (laser stops 0.5 mm from the bolt hole), 41.5 W into the build plate at t = 2 s,
laser deposits 49.998 of 50 W, energy balance relative imbalance 1.6e-15, ~17 s on Linux.

## 3. Repository and git
- Branch **`session-api`** holds all 2026-12-09 work (6 commits on top of `40bf763 Add initial solver files`).
  **Not merged into `main` yet**: `git checkout main` then `git merge session-api` (fast-forward).
- **Not committed yet (2026-12-09 evening work):** `python/agent.py`, `tests/python/test_agent.py` (untracked) and the
  NOTES.md changes. `.gitignore` gained `runs/` (it is untracked itself). The user has not asked for a commit or the
  merge yet; ask before doing either.
- Untracked: `FEM3D Heat Conduction Booklet.html` (root). Probably a saved copy of the booklet — the user has not said
  whether to commit it; leave it alone until asked.
- `.gitignore` lists itself, so it is not tracked. It ignores `NOTES`, `__pycache__/`, `output/`, `build_msvc.log`.
- Commits are authored as the user (Ahsan Khan) with a `Co-Authored-By: Claude` trailer.

File map (new files in bold):
```
CMakeLists.txt, src/CMakeLists.txt     build rules (see 4.3)
build_msvc.bat                          ** one-click Windows build + all tests, log in build_msvc.log
cmake/mkl.cmake, find_mkl.py             ** optional Intel MKL (PARDISO solver)
schemas/api.json                        ** the tool schema the LLM sees
materials/materials.json                ** material data; add materials here (section 6.1)
../Meshing/python/meshing/part.py       ** Part: mesher-neutral geometry (named solids and cuts)
../Meshing/python/meshing/mesher.py     ** Mesher interface, MeshOptions, registry
../Meshing/python/meshing/netgen_mesher.py, netgen_worker.py   ** the Netgen backend; only the worker imports netgen
../Meshing/python/meshing/msh_convert.py   ** .msh 2.x and 4.2 -> 4.1
python/part_tools.py                    ** tools that build and mesh a part; the only link to ../Meshing
include/mesh_data.h, src/mesh_data.cpp, src/msh_reader.cpp   ** MeshData -> Mesh, .msh reader
tests/test_mesh_data.cpp, tests/python/test_meshing.py   ** 7 gtest and 10 pytest cases; a STEP file for them in tests/python/data
include/tet.h, prism6.h, pyramid5.h, face_shapes.h (+ src/*.cpp)   ** element types besides Hex8
tests/test_mixed_elements.cpp, test_meshes.h   ** 10 gtest cases; cube meshes of every type and mixed
include/material_library.h, src/material_library.cpp   ** reads and checks materials.json
tests/test_material_library.cpp         ** 4 gtest cases for the library
include/session.h, src/session.cpp      ** Session: the API behind the tools
src/bindings.cpp                        ** pybind11 module pyfem3d
python/fem3d_tools.py                   ** ToolRunner (dispatcher) + CLI
examples/plate_laser.json               ** demo as tool calls
python/orchestrator.py                  ** chat loop: model <-> ToolRunner; also a command-line program (section 7.1)
python/server.py                        ** the solver process of the workbench; its messages are listed at the top
python/debug_log.py                     ** log files, only if FEM3D_LOG_DIR is set (workbench --debug)
python/mcp_server.py                    ** optional: the same tools for other MCP clients
tests/python/test_orchestrator.py, test_server.py, test_mcp_server.py   ** no LLM needed
runs/                                   ** one JSONL log per agent run (gitignored)
tests/test_session.cpp                  ** 12 gtest cases for Session
tests/python/test_tools.py              ** 8 pytest cases for the JSON layer
src/main.cpp                            C++ demo (same plate problem), writes output/plate_####.vtu
include/*.h, src/*.cpp (others)         core solver (section 5)
tests/test_element.cpp, test_steady.cpp, test_transient.cpp, test_helpers.h   core tests
thirdparty/pybind11                     vendored; Eigen, GoogleTest and nlohmann/json come from ../vcpkg.json (elsewhere: find_package)
```

## 4. Build and run

### 4.1 Windows (the user's PC)
Double-click `build_msvc.bat` in the project folder. It:
1. finds Visual Studio 2022 with vswhere (`C:\Program Files\Microsoft Visual Studio\2022\Community`);
2. finds CMake: PATH, then Visual Studio's bundled copy, then `C:\Program Files\CMake\bin\cmake.exe` (installed
   2026-12-09, CMake 4.5.1);
3. configures the top-level project (`..\CMakeLists.txt`: solver and GUI in one solution) with the **"Visual Studio 17 2022" generator, x64** — no developer prompt / vcvars needed;
   build dir `C:\Users\ahsan\Documents\FEM3D\FEM3D-build` (next to `ThermalSolver`, ignored by git);
4. builds Release, runs ctest, then pip-installs `jsonschema pytest` and runs `pytest tests/python`.
Everything goes to `build_msvc.log` (EXIT codes: CONFIGURE_EXIT, BUILD_EXIT, CTEST_EXIT, PYTEST_EXIT).

Facts about this machine:
- **Python is not on PATH.** CMake finds `C:\Users\ahsan\AppData\Local\Python\pythoncore-3.15-64\python.exe`
  (Python 3.15.2) and builds `pyfem3d.cp315-win_amd64.pyd` in `FEM3D-build\src\Release`. The script reads that
  interpreter from the CMake cache (`_Python_EXECUTABLE`). Use that python for the agent, or rebuild with
  `-DPython_EXECUTABLE=<other python.exe>`: the .pyd only loads in the Python version it was built for.
- To run the tools by hand on Windows:
  `C:\Users\ahsan\AppData\Local\Python\pythoncore-3.15-64\python.exe python\fem3d_tools.py examples\plate_laser.json`
  (`fem3d_tools.py` finds the .pyd in `..\FEM3D-build\src\Release` by itself; `PYFEM3D_PATH` overrides.)
- Lesson from the first script: never put parentheses inside a `for /f (...)` command in a .bat without `^(` `^)`;
  cmd aborts the whole script silently.

### 4.2 Linux / any shell
```
cmake -S . -B ../build -DCMAKE_BUILD_TYPE=Release
cmake --build ../build -j
ctest --test-dir ../build
pip install jsonschema pytest
PYFEM3D_PATH=../build/src python -m pytest -q tests/python
python python/fem3d_tools.py examples/plate_laser.json
```

### 4.3 CMake rules (keep changes minimal, keep the structure)
- `src/CMakeLists.txt` globs `src/*.cpp` into static lib `fem3d`, excluding `main.cpp` and `bindings.cpp`.
- `fem3d_exe` exists when `src/main.cpp` exists; `fem3d_tests` when `tests/*.cpp` exist (all test files, gtest_main).
- `pyfem3d` is built from `src/bindings.cpp` when Python dev files are found and `thirdparty/pybind11` exists.
- `gtest_force_shared_crt ON` for MSVC; the library is position-independent for the Python module.

### 4.4 Notes for the next Claude session
- The device shell (Linux VM on the user's PC) mounts the project at `$HOME/mnt/FEM3D`; it has g++ 11 and Python 3.10
  but no CMake by default: `pip install --user cmake ninja` (binaries in `~/.local/bin`), build in `$HOME/build`.
  Its `jsonschema` is old (no Draft202012Validator); `fem3d_tools.py` falls back to Draft 7 for that reason.
- That shell cannot run MSVC. Windows builds: ask the user to double-click `build_msvc.bat`, then read `build_msvc.log`.
- Git from the device shell needs the folder's delete permission (git removes its own lock files).
- The device shell's `$HOME/build` does not survive between sessions: rebuild with
  `pip install --user cmake ninja`, `cmake -S $HOME/mnt/FEM3D -B $HOME/build -G Ninja -DCMAKE_BUILD_TYPE=Release`,
  `cmake --build $HOME/build -j --target pyfem3d` (about 2 minutes). Run it in the FOREGROUND with a long timeout:
  a `nohup ... &` job is killed when the shell call returns. Then `PYFEM3D_PATH=$HOME/build/src python3 -m pytest
  -q -p no:cacheprovider tests/python` (pytest needs `pip install --user pytest`).
- That shell cannot reach the user's localhost, so it cannot talk to Jan. Live LLM runs are done by the user on Windows;
  ask them to paste the console output or name the newest file in `runs\`, then stage it and read it.
- The booklet is a Claude Doc: edit it with the Claude Docs tools, not the artifact publish tools.

## 5. Core solver design (and why)
- **Residual form everywhere**: R(T) = K(T) T − F; the solver solves K_t ΔT = −R. Linear, Picard and Newton share one loop.
- **Picard = Newton without the d/dT terms** (`SolverOptions::method`, kernels read `q.fullTangent`).
  Linear solver `Auto`: PARDISO if built in, else LDLT for Picard (symmetric), SparseLU for Newton (non-symmetric tangent).
- **Dirichlet with rows kept** (`dirichlet.cpp`): lift known columns to the RHS, zero rows AND columns, put the
  original diagonal on the diagonal, RHS = diag × value. Size, numbering, symmetry and sparsity never change, so the
  pattern and the symbolic factorization are built once.
- **Start value satisfies the Dirichlet values**, so Newton increments are 0 at fixed nodes.
- **Reactions**: R at fixed nodes after convergence = heat flowing INTO the body there (W).
- **Swappable pieces**: `Element` interface (shape, volume/face rules, face topology), `QuadRule`, `Property`
  (Constant, Linear v0(1+β(T−Tref)), Table), `Kernel` / `BoundaryKernel` classes, each adding its own integrand × JxW.
  New physics = new kernel; new element = new `Element` subclass (raise `kMaxNen` past 10).
- **Assembler**: shape functions tabulated once per element type; scatter map element entry → sparse value index, with
  one start offset per element because element matrices differ in size.
- **Transient**: backward Euler, `CapacityKernel` (consistent default, lumped option), adaptive Δt halving on Newton
  failure, grows back after 3 easy steps.
- **Sign conventions**: FluxBC q > 0 heats the body; ConvectionBC h (T − T∞) leaves the body.
- **Surfaces (names the LLM uses)**: `VoxelGrid::buildMesh()` makes `exterior`, `xmin..zmax` (aliases `left/right`,
  `front/back`, `bottom/top`) and one set per named cut (`bolt_hole`). Unknown names throw `std::invalid_argument`
  listing all names. Voxel staircase over-estimates curved areas (bolt_hole 60 mm² vs 47 mm² for a true cylinder).

### 5.1 Mixed element types
- `Mesh` stores a type and a connectivity offset per element. Build meshes with `mesh.addElement(type, nodeIds, material)`;
  read them with `elem(e)`, `nen(e)`, `elemNodes(e)`, `types()`, `typeIndex(e)`. There is no `mesh.type` any more.
- Neighbours must share whole faces with the same nodes: pyramids between hexahedra and tetrahedra; all linear or all
  quadratic. `Mesh::exteriorFaces()` finds the outer faces and throws if neighbours do not match. Call it after building
  or reading a mesh; the assembler does not check (a mismatch would silently act as an insulated crack).
- Rules: Tet4 uses 4 points (capacity needs degree 2), Tet10 14 points, Prism6 6, Pyramid5 12.
- Tet10 with lumped capacity is rejected in `Problem::validate`: row sums are negative at the corners.
- Node order is VTK's. Gmsh's Tet10 has its last two nodes swapped.

### 5.2 PARDISO (Intel MKL, optional)
- `LinearSolverType::Pardiso` (tool name `pardiso`) = PARDISO LDLT for Picard, LU for Newton, through Eigen's wrapper.
  `auto` uses it when the build has it, so nobody has to choose it.
- `cmake/mkl.cmake` looks for MKL: `-DFEM3D_MKL_ROOT`, `MKLROOT` (oneAPI), `pip install mkl-static`, which
  `build_msvc.bat` runs, then the standard folder of oneAPI (used on this PC since 2026-12-28: oneAPI 2025.3). Not found = the build works without it; `-DFEM3D_USE_MKL=OFF` skips it.
- MKL is linked statically; only `libiomp5md.dll` is copied next to the programs and `pyfem3d.pyd`, and into the zip with
  the licence texts. The binaries get large (about 180 MB on Linux, `pyfem3d.pyd` 82 MB on Windows).
- PARDISO replaces zero pivots instead of failing, so a model without a temperature reference could give a wrong answer
  silently; `PardisoSolver::compute` checks the pivot count and throws the usual "singular" message.
- Time per Newton iteration, Tet10 cube, 2 cores: 22.5k nodes SparseLU 7.5 s, BiCGSTAB 2.0 s, PARDISO 0.22 s;
  50k nodes 0.7 s; 117k nodes 3.5 s and 1.4 GB. `generate_mesh` allows 200000 nodes with PARDISO, 60000 without.
- Laser plate with a hole, Gmsh mesh of 32,523 nodes, 5 time steps, 20 logical cores (2026-12-28): SparseLU 57.7 s, BiCGSTAB 33.5 s,
  PARDISO 4.0 s, same maximum temperature. All 80 steps with PARDISO: 59 s.
- `MKL_NUM_THREADS` limits the threads. Another solver (e.g. NVIDIA cuDSS) = one more `LinearSolver` subclass, an enum
  value and an optional CMake file like `mkl.cmake`. Eigen matrices are column-major; cuDSS wants CSR, so convert.

## 6. LLM API design (Session, schema, dispatcher)
- **Why Session exists**: JSON has only numbers/strings/arrays/enums, but the core takes `std::function`s,
  `shared_ptr` kernels, Eigen vectors and several objects wired in order; and the LLM issues one call at a time, so
  something must hold state between calls. Session = that stateful, flat layer.
- **One method per tool, same names and argument names** → `getattr(session, name)(**arguments)` from Python.
- **SI units only** (m, K, s, W). User chose this; the schema's `conventions` block tells the model to convert
  (3 mm = 0.003, 20 °C = 293.15 K).
- **Typed results + exceptions** (user's choice): structs whose fields become JSON keys; `std::invalid_argument`
  with a fix-it message for bad input, `std::runtime_error` for solver failure. pybind maps them to
  ValueError / RuntimeError; the dispatcher turns everything into `{"ok": false, "error": ...}` and never raises.
- **Warnings** in results for plausible-but-suspicious input: T < 150 K ("kelvin?"), part > 5 m ("metres?"),
  size not a multiple of voxel_size, beam radius < 2 voxels, laser power mostly off the part (< 50 % lands).
- **Specs, not solver objects**: Session stores cuts (in the grid), materials (+ regions), user surfaces, boundary
  conditions, sources; `buildProblem()` rebuilds `Problem` before each solve. Calls can come in any order; geometry may
  change after conditions are added (user surfaces are re-selected on the new mesh).
- **Any model change discards results**; `define_surface` does not (it cannot change the solution), so new surfaces can
  be defined after solving and queried.
- **Material id 0 = "no material"** placeholder (dummy properties); solving refuses while any voxel has it.
- **Power instead of densities**: flux power P → q = P / A_surface; volume source power → P / V_region;
  moving Gaussian Q = Q0 exp(−2ρ²/R²) over `depth`, Q0 = 2P/(πR²·depth); `discrete_power` = what the mesh receives.
- **Heat flow per surface**: natural BCs integrated over shared faces; fixed temperatures use reactions, each node owned
  by the last condition fixing it, scaled by the area share for partial overlaps. Insulated sides read 0.
- **Energy balance** closes to Newton tolerance (not just discretization error): Σ_a N_a = 1 makes diffusion drop out of
  Σ R_i; storage uses the same integrand as CapacityKernel.
- **Transient storage**: every step tracked for max T and its time; every `save_every` step + t = 0 + last step stored
  with T, T_old and reactions, so queries and the balance work at any saved time (nearest saved step).
- **Dispatcher (`ToolRunner`)**: rejects unknown functions/arguments (lists the allowed ones), validates with
  jsonschema, accepts arguments as a JSON string, rounds floats to 6 digits and drops empty fields to save context.
  `tools()` turns `surface` / `from_surface` arguments into an enum of the current surface names; `system_prompt()`
  builds the units/conventions/workflow block; `log` keeps every call + reply (transcripts, training data).
- Schema caveat: `add_heat_flux` and `add_volume_heat_source` use `oneOf` (flux XOR power). If a chat template or
  server rejects `oneOf`, strip it in `tools()` — Session checks it anyway.

The 31 tools: create_voxel_grid, create_part, add_box, add_cylinder, add_sphere, import_cad, subtract_box,
subtract_cylinder, subtract_sphere, generate_mesh, load_mesh, list_materials, assign_material,
set_material, set_material_table,
describe_model, define_surface, fix_temperature, add_heat_flux, add_convection, set_initial_temperature,
remove_condition, add_volume_heat_source, add_moving_heat_source, set_solver_options, solve_steady, solve_transient,
query_temperature, query_heat_flow, query_energy_balance, export_vtk.

### 6.1 Material library (`materials/materials.json`)
- **Add a material = add one entry to the file**, then restart the agent. No code change, no rebuild. `name` and
  `conductivity` are required; `density` and `specific_heat` are needed for transient runs; `aliases`, `description`
  and `source` are optional. Names and aliases use a-z, 0-9 and _ and must be unique across the file.
- `conductivity` and `specific_heat` each take one of three forms (the `Property` classes of `material.h`):
  - constant: `14.9`
  - linear: `{"value": 14, "temperature_coefficient": 0.0012, "reference_temperature": 293.15}`
  - table: `{"temperatures": [300, 400], "values": [14.9, 16.6]}` (linear between points, constant beyond the ends)
- SI units and kelvin only. The loader rejects unknown fields, bad values and duplicate names, and the message names the
  material and field. A bad file stops `ToolRunner` at start-up instead of confusing the model later.
- Parsed in C++ (not Python), so C++ programs can use the same file: `Session::load_material_library(path)`.
- `ToolRunner(materials_path=...)` picks another file; `tools()` makes the library names an enum for `assign_material`.
- `set_material` / `set_material_table` stay for property values the user gives. The prompt forbids invented values.
- New property (e.g. emissivity, Young's modulus): add it to `Material`, and to `parseMaterial` with its field name.

### 6.2 Meshing (`../Meshing/python/meshing/`, `python/part_tools.py`)
Path of a mesh: tools (`create_part`, `add_*`, `subtract_*`, `generate_mesh`) -> `PartTools` keeps a `Part` ->
`Mesher.generate(part, options, output)` writes a `.msh` file -> `pyfem3d.read_msh` -> `MeshData` -> `Session.set_mesh` -> `importMesh` (C++) -> `Mesh`.
- **The file is the only interface** (since 2026-12-24): ASCII `.msh` 4.1, nodes always in m, one physical volume per solid.
  Meshing does not import `pyfem3d`; the elements, the reader and the mesh checks belong to the solver. Voxel grids do
  not use Meshing: `VoxelGrid` (C++) builds them in memory.
- The names of cuts are not in the file. `PartTools` passes the shapes beside it, so another solver that wants the names
  needs them written as physical surfaces first.
- **Replacing Netgen**: write a `Mesher` subclass that writes such a file (rules in `mesher.py`), `register_mesher("name", factory)`, and use `ToolRunner(mesher="name")`. Tools, schema, prompt and C++
  stay the same. `BrickMesher` in `tests/python/test_meshing.py` is a complete example in about 30 lines.
- What a backend does NOT do: name the surfaces of cuts, find the exterior, drop unused nodes, check elements. C++ does
  it for every mesher. Cut surfaces are found from the shape (`ShapeSurface`), so their names never depend on the mesher.
- **Netgen runs in its own process** (`netgen_worker.py`), in mm (scaled to m when it writes the mesh), with a 300 s limit; a crash becomes an error message.
  If Netgen fails, or the volume differs from the CAD file, it is started again with smaller sizes. The worker writes format 4.1 itself: Netgen's own export has no names.
  It reorders the nodes (Netgen's tetrahedra are oriented the other way) and straightens quadratic elements that a curved surface folds.
  `load_mesh` converts ASCII 2.x and 4.2 with `msh_convert.py`; binary files and other formats are not read. Netgen is LGPL 2.1.
- Order matters as in CAD: a later solid takes the overlap; a cut affects only the solids before it. Touching solids share
  nodes (perfect contact).
- Changing the part throws the mesh away until `generate_mesh`; materials, conditions, surfaces and sources carry over.
- `subtract_*` go to the part while one is open, else to the voxel grid (`ToolRunner.handler`).
- Limit 200000 nodes per mesh with PARDISO, 60000 without; without it, meshes above 20000 suggest `bicgstab`.
- `solid` argument on the material tools and `add_volume_heat_source`: restricts them to one solid; enum of names at run time.
- Renamed: `voxels_assigned` -> `elements_assigned`; `describe_model` returns `elements` instead of `voxels`.
- Prompt + 31 tools ~ 6.7k tokens (was ~5.1k with 22 tools).
- Laser plate at t = 2 s, peak: voxels 0.5 mm 923 K, 0.25 mm 897 K; Gmsh Tet10 0.5 mm along the path 895 K, 0.35 mm 886 K.
  So the voxel reference value is about 4 % high (mesh error), not a target for the Gmsh model.
- Not built: blind holes from `subtract_cylinder` (it always goes through), fillets, contact resistance.

## 7. What needs to be done next (in order)

### 7.1 Agent loop — `python/agent.py` (written and tested 2026-12-09)
- **Changed 2026-12-28:** `agent.py` became `orchestrator.py`. It streams, can be stopped, and is the only chat loop (the C++ one
  in AppCore is gone). `--no-oneof` is gone (`oneOf` is always removed); `--no-think` now sets `enable_thinking=false`. The text
  below describes the first version.
- Decided: runtime **Jan** (installed on the user's PC; local API server, OpenAI format, default
  `--base-url http://localhost:1337/v1`). Model: the Qwen ~9B the user has loaded in Jan (he called it "Qwen3.8-9B";
  get the exact id with `--list-models`). GPU assumed RTX 5070 12 GB (he did not confirm).
- Built: stdlib-only OpenAI client (`urllib`, no extra package); tools rebuilt every turn so surface enums follow the
  geometry; `<think>` text kept in the log but not in history; fallback parser for calls left in text
  (`<tool_call>`, fenced JSON, bare JSON); `--no-oneof`, `--no-think`, `--max-turns` (30), `--temperature` (0.2),
  `--max-tokens` (4096), `--replay CALLS.json` (scripted stand-in model), `--list-models`; env vars
  `FEM3D_BASE_URL`, `FEM3D_API_KEY`, `FEM3D_MODEL`; one JSONL log per run in `runs/` (events: start, model, tool,
  final). Exit code 0 only when the model gave a text answer.
- Verified: 14/14 pytest (8 tools + 6 agent); `--replay examples/plate_laser.json` reproduces section 2's numbers
  (15 calls, 0 errors, 16 turns, peak 923.158 K at t = 2 s, 41.5 W into the bottom, imbalance 1.6e-15).
- Context: system prompt + 22 tools ~ 5.1k tokens before any history; a full plate run reaches ~10k. Jan's model
  context size must be >= 32k.
- **Next: the user's first live run.** Checklist given to him (also in the tutorial, "Running it"):
  1. Jan: load the Qwen model, context >= 32768, tool calling on if shown; Local API Server: set a key, start it.
  2. `curl http://localhost:1337/v1/models -H "Authorization: Bearer <key>"` to check the connection.
  3. `C:\Users\ahsan\AppData\Local\Python\pythoncore-3.15-64\python.exe python\agent.py --list-models --api-key <key>`
  4. Same python, `python\agent.py --api-key <key> --model <id> "A 20 x 10 x 3 mm steel plate ..."` (the full plate
     prompt is in the tutorial and in this chat's history; it matches examples/plate_laser.json).
  Then read the run log and fix prompt / tool descriptions from what the model got wrong.
- If Jan rejects `oneOf` in schemas: `--no-oneof`. If the model reasons too long: `--no-think`.

### 7.2 Evaluation set and success rate
- `examples/eval/*.json`: ~20–30 plain-language problems, each with a reference call list (like plate_laser.json)
  and checks (e.g. max temperature within 2 %, heat flow within 2 %, correct surfaces used).
- Cover: steady conduction bars/slabs (hand solutions), convection, flux by power, multi-material, holes and named
  surfaces, define_surface patches, transient heating, moving laser, unit traps (mm, °C).
- `python/evaluate.py`: run every problem through the agent, compare with the reference, report success rate,
  invalid-call rate, retries per problem, wall time. This number goes on a slide.
- Improve the system prompt / tool descriptions based on the failures before considering fine-tuning.

- Plan agreed in chat: `python/generate_data.py` with 10–15 templates (random values -> problem text + reference
  call list + check, e.g. bar heat flow vs kA dT/L within 2 %). The same templates produce the eval set AND any
  training data, so this work is useful even if fine-tuning never happens. The user was offered this as the next
  piece of code after the live run.

### 7.3 Optional: synthetic data + QLoRA fine-tune
- Generate instruction → call-sequence pairs, execute each with ToolRunner, keep only those that run and pass checks;
  fine-tune the 8B model with QLoRA; compare success rate before/after. Only if 7.1–7.2 leave time.
- Full step-by-step plan (data format, error-recovery and self-distillation examples, Unsloth script, settings
  table, 12 GB GPU caveat / cloud GPU option, GGUF export to Jan, before/after table) is in the tutorial doc.
  The Unsloth code there is untested: check current Unsloth docs before running it.

### 7.4 Demo and slides (by 2026-12-13)
- Architecture slide: reuse the booklet's call-path diagram (LLM → ToolRunner → pyfem3d → Session → core).
- Live demo: one plain-language prompt → tool calls streaming → result + ParaView picture of the .vtu/.pvd output.
- Future-work slide already exists (link in section 1); add it to the main deck.
- Slides: residual-form Newton, Dirichlet with rows kept, kernel design, Session/spec design, error messages as a
  self-correction channel, verification (tests table), success rate.
- Rehearse with the exact model and machine used on the day.

### 7.4b Optional: MCP server so Jan's chat window can drive the solver
- **Built since then:** `python/mcp_server.py`, without an SDK. Not tested with Jan. The text below is the old plan.
- Not built. Discussed: no ready-made MCP server fits (FEMi3D's tools are custom; generic code-execution servers would
  bypass the validated schema). Plan: `python/mcp_server.py`, ~50 lines with the official MCP Python SDK
  (`pip install mcp`; check the installed version — SDK v2 reportedly removed `mcp.server.fastmcp`), using the
  low-level server API: list_tools -> `runner.tools()` schemas, call_tool -> `runner.call()`. Jan launches it over
  stdio (Settings -> MCP Servers; may need experimental features on). Raise Jan's MCP tool-call timeout from the
  30 s default to ~120 s. Keep agent.py as the main demo and eval tool; MCP is a second demo. User was offered this;
  he has not said yes yet.

### 7.5 Small open items
- Merge `session-api` into `main` (when the user agrees).
- Decide whether to commit `FEM3D Heat Conduction Booklet.html`.
- Optionally put Python on PATH on the Windows PC (or always use the pythoncore-3.15 path above).
- Keep the booklet in sync: when code changes, update the matching "In the code" excerpt.

## 8. Known limitations (say them before the interviewer does)
- Voxel staircase: curved surfaces have too much area and a jagged normal; converge by refining voxel_size.
- Netgen meshes are tetrahedra only; mixed meshes come in through `load_mesh`.
- Single thread, direct solvers by default; fine up to a few hundred thousand voxels. Limit 2 million voxels.
- No radiation, no time-varying boundary values, no contact resistance; the moving source is one straight line.
- `query_temperature(at_point)` uses a linear search over elements (fine for queries, not for millions of points).
- Transient results keep all saved snapshots in memory; `.vtu` output is ASCII (large files for big models).

## 9. Working conventions
- Headers `.h` in `include/`, sources `.cpp` in `src/`, namespace `fem3d`, C++17; tests in `tests/` (gtest),
  helpers in `tests/test_helpers.h`; Python in `python/`, its tests in `tests/python/`.
- Keep CMake changes minimal; build outputs go outside the source folder.
- New tool = add it to `schemas/api.json`, add the same-named method to `Session`, bind it in `bindings.cpp` with the
  schema's argument names, add a test; `test_every_schema_function_exists_in_the_module` catches a missing binding.
- When code changes, update the matching "In the code" excerpt in the booklet.

## 10. Working with the user on the LLM side
- Ahsan is an expert in FEM/CFD and C++, but new to LLM tooling. He asked for hand-holding and plain explanations:
  what tool calling is, how the schema reaches the model, whether this is RAG, what fine-tuning is, and who connects
  to whom. Misunderstandings he had (now explained in the tutorial): thought the model must be trained on api.json;
  thought this was RAG; thought Jan's chat session sends requests to agent.py (it is the reverse: agent.py is the
  client, Jan the server, and Jan's chat window is not involved); thought the API key gives access to the model.
- He wants to answer interview questions on the whole architecture end to end. Keep the tutorial in sync when code
  changes, and explain new pieces in the same concrete style (what runs where, what is sent, in what form).


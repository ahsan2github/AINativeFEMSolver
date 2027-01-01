# FEMi3D: map for Claude

Heat-conduction FEM solver with a Qt workbench and a local-LLM assistant. Use this map to open only the files a task needs.
Do not read the whole codebase. More detail, only if needed: `Notes.md` (status, commands, facts about this PC),
`ThermalSolver/NOTES.md` (solver design), `FEM3D Architecture.html` (long explanation for the user; search it, do not load it whole).

## Parts and how they connect
- `QtGui/` (Qt, QML) -> `AppCore/` (plain C++17) and `PartViewer/` (OCCT). One process, MSVC.
- AppCore (`SolverClient`) -> `ThermalSolver/python/server.py`: JSON lines over stdio -> `ToolRunner` -> `pyfem3d` (pybind11) -> `Session` -> solver.
  The chat loop (`Orchestrator`) runs in that same Python process and calls `ToolRunner` directly.
- `ThermalSolver/python/part_tools.py` -> `Meshing/` (Python, no solver code) -> Netgen process. Geometry comes only from imported CAD files (`import_cad` + `generate_mesh`) or pre-built mesh files (`load_mesh`). The result is a `.msh` file in m, which the C++ `readMsh()` reads.
- AppCore starts `llama-server.exe`; the Orchestrator talks to it (OpenAI-style HTTP). The LLM never talks to the solver directly.
- If the solver process ends, `SolverClient` starts it again and replays the calls that made the model.
- `mcp_server.py` is a separate, optional entry for other MCP clients. The workbench does not use it.
- Forms and chat both end in `ToolRunner.call()`. `ThermalSolver/schemas/api.json` defines all tools; forms are generated from it.
- Enforced by the ctest `layering`: Qt only in QtGui, OCCT only in PartViewer, AppCore reaches the solver only through its process,
  Meshing does not import the solver.

## Where to look
| Task | Files |
| --- | --- |
| Object wiring, startup | `QtGui/src/main.cpp` |
| Layout, colours | `QtGui/qml/Main.qml`, `Theme.qml`; new QML files go in `qml/CMakeLists.txt` |
| Logo, icons (title bar, taskbar, tray) | `QtGui/icons/make_icons.py` draws them; tray icon in `Main.qml` |
| Menus, buttons | `AppCore/src/commands.cpp` |
| Forms, result rows | `AppCore/src/form.cpp` |
| Chat loop, prompt | `ThermalSolver/python/orchestrator.py` (also a command-line program) |
| Messages between workbench and solver | `ThermalSolver/python/server.py` (listed at the top) |
| Debug log (only with `femi3d_workbench.exe --debug`) | `QtGui/src/platform/debuglog.cpp`, `ThermalSolver/python/debug_log.py` |
| LLM process | `AppCore/src/llama_server.cpp` |
| Solver connection, restart, model state | `AppCore/src/solver_client.cpp` |
| 3D view | `QtGui/src/view/partviewitem.cpp`, `PartViewer/src/part_viewer.cpp` |
| Tool checks, dispatch | `ThermalSolver/python/fem3d_tools.py`, `part_tools.py` |
| Meshing a part | `Meshing/python/meshing/`: `mesher.py` (interface, file rules), `netgen_mesher.py`, `netgen_worker.py`, `part.py`; `msh_convert.py` (older `.msh` versions) |
| Reading and checking a mesh | `ThermalSolver/src/msh_reader.cpp`, `mesh_data.cpp` |
| Model API, conditions, results | `ThermalSolver/include/session.h` first, then the one function in `src/session.cpp` (about 1300 lines) |
| Physics | `heat_kernels`, `boundary_kernels`, `assembler`, `heat_solver` in `ThermalSolver/include` and `src` |
| Materials | `ThermalSolver/materials/materials.json` |

## Rules that are easy to miss
- The program is called FEMi3D (FEM3D until 2026-12-31). Internal names stay: `FEM3D-build`, `FEM3D_*`, `pyfem3d`, namespace `fem3d`, `FEM3D.Workbench`.
- SI units (m, K, s, W) everywhere, except geometry files for display and inside the Netgen worker (mm).
- New tool: same name and argument names in `api.json`, `Session` (or `PartTools`), `bindings.cpp`; a button in `commands.cpp`;
  `READ_ONLY` in `fem3d_tools.py` if it only reads; `_SURFACE_ARGS` in `fem3d_tools.py` if it takes a surface; a test.
- New boundary condition: also add a case in `Session::heatFlows()`, which treats anything not fixed or flux as convection.
- AppCore is single-threaded and must never block; use callbacks. Decisions belong there, not in QML.
- Do not build inside `QtGui/` (reason in `Notes.md`, section 4).
- Ask before committing.
- `Notes.md`, `how-to-build.md`, `FEM3D Architecture.html` and `FEM3D Design Patterns.html` are the user's own local files: keep them up to date,
  but never add them to git (they are in `.gitignore`).

## Build and test (run only what the change affects)
- Everything in one solution, `FEM3D-build\FEMi3D.sln`, from the top-level `CMakeLists.txt`: commands in `how-to-build.md`.
  `FEM3D-build` may be empty; keep `vcpkg_installed` (OCCT, slow to build) when cleaning it.
- C++ libraries: `vcpkg.json` in the root (Eigen, GoogleTest, nlohmann/json, OCCT), installed by CMake through `cmake/vcpkg.cmake`.
  Not in it: Qt (`C:\Qt`), pybind11 (`ThermalSolver/thirdparty`), Python packages (pip).
- GUI, AppCore, PartViewer alone: `QtGui\build_gui.bat` (builds and tests, output in `FEM3D-build\gui_msvc`)
- Solver C++ and all else: `cmake --build FEM3D-build --config Release --parallel` (only the solver: `--target pyfem3d fem3d_tests`), then `ctest --test-dir FEM3D-build -C Release`
- Release (zip, sources, checksums in `release/`): `packaging/make_release.py`; a pushed tag `v<version>` publishes it on GitHub. Parts: `cmake/package.cmake`, `packaging/make_python.py`, `packaging/hide_home.py`, sources for the LGPL: `packaging/get_sources.py`, tested by `packaging/test_zip.py`;
  commands in `how-to-build.md`. The app finds its files with
  `findProjectRoot()` in `solver_service.cpp` (the folder above the program that has the solver); no path is compiled in.
- Python: in `ThermalSolver`, `python -m pytest -q -p no:cacheprovider tests/python ../Meshing/tests` with
  `C:\Users\ahsan\AppData\Local\Python\pythoncore-3.15-64\python.exe`
- GitHub: `.github/workflows/build.yml` builds and tests on `windows-2022`, with cached OCCT ("GitHub" in `how-to-build.md`).
- Close the workbench before building: a running program locks its files.

When a change makes this map or the architecture page wrong, update them in the same task.

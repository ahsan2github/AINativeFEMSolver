# FEMi3D — agent instructions

Heat-conduction FEM solver with a Qt/QML workbench, a local-LLM assistant, OCCT 3D viewing, and Python meshing via Netgen. One MSVC CMake solution.

## Build & test commands (run from `FEM3D\`)

Close the workbench first — a running program locks its files.

**Configure (first time compiles OCCT; slow):**
```
cmake -S . -B FEM3D-build -G "Visual Studio 17 2022" -A x64 -DPython_EXECUTABLE=C:/Users/ahsan/AppData/Local/Python/pythoncore-3.15-64/python.exe
```

**Build:**
```
cmake --build FEM3D-build --config Release --parallel
```

**C++ + GUI tests:**
```
ctest --test-dir FEM3D-build -C Release --output-on-failure
```
Use Release only: Debug tests are too slow (one solver test took 5 min).

**Python tests (55), from `ThermalSolver\`:**
```
python -m pytest -q -p no:cacheprovider tests/python ../Meshing/tests
```
Python must be 3.15 at the path above; the solver module only loads in 3.15.

**GUI alone, Ninja (no solver):** `QtGui\build_gui.bat` (builds + tests, output in `FEM3D-build\gui_msvc`). Chat test with a real model: `QtGui\test_chat.bat model.gguf [prompt.txt expected-number]`.

**Solver demo only:** `ThermalSolver\build_msvc.bat` (also downloads ~260 MB Intel MKL for PARDISO).

## Repo structure & entrypoints

- `ThermalSolver/` — C++ solver, pybind11 module `pyfem3d`, solver process of the workbench (`python/server.py`) with the chat loop (`python/orchestrator.py`), optional MCP server for other clients (`python/mcp_server.py`), schemas (`schemas/api.json` defines every tool), materials (`materials/materials.json`).
- `AppCore/` — plain C++17, no Qt: LLM process (`src/llama_server.cpp` starts `llama-server.exe`), menus (`src/commands.cpp`), forms (`src/form.cpp`), solver connection, restart after a crash, model state (`src/solver_client.cpp`).
- `QtGui/` — Qt/QML workbench only (`qml/Main.qml`, `Theme.qml`; new QML files go in `qml/CMakeLists.txt`), 3D view (`src/view/partviewitem.cpp`). Startup: `src/main.cpp`.
- `PartViewer/` — OCCT behind one class, no Qt (`src/part_viewer.cpp`).
- `Meshing/` — Python only, no solver code; produces `.msh` read by C++ `readMsh()`.

**New `.cpp` in `ThermalSolver`** is found automatically. **New `.cpp` in AppCore / PartViewer / QtGui** must be added to that part's `CMakeLists.txt`.

## C++ conventions

- Headers: `#pragma once`; local includes first (quoted), then standard library (angle brackets).
- Namespaces: `fem3d` (ThermalSolver), `workbench` (AppCore). File-local helpers in an anonymous `namespace { ... }  // namespace`.
- **Every member variable is named `m_variableName`** (`m_problem`, `m_imported`): private and public, in classes and in structs. Camel case after `m_`; a physical symbol keeps its capital (`m_T`, `m_Told`). No trailing or leading underscore. Exceptions: static constants (`kMaxTurns`) and enum values. Local variables and parameters never start with `m_`.
- Variable names are never a single character except a loop variable (`i`, `j`, `k`, `it`). Use self-documenting names like `rowIndex`, `nodeIdx`, `displacement`, `residual`.
- Type aliases `Real` (floating point) and `Index` are used throughout; document physical units in comments (SI: m, K, s, W).
- Error handling: throw `std::invalid_argument` for bad input at API boundaries, `std::runtime_error` for solver failures. Never silently return defaults.
- Result structs are read-only attribute bags (public fields, no getters); `FIELD(Struct, m_heatFlow, heat_flow)` in `bindings.cpp` gives each field its name in Python and JSON, which has no `m_`.
- `enum class` for type-safe enums; `std::optional` for optional parameters; `std::function` callbacks for solver step hooks (`onStep`).
- `pybind11` bindings in `ThermalSolver/src/bindings.cpp`: method and argument names must match `schemas/api.json` 1:1. `std::invalid_argument` maps to Python `ValueError`; `std::runtime_error` maps to `RuntimeError`.
- Comments explain *why* (mathematical/design rationale), not what the syntax already says.

## Rules that are easy to miss

- **MSVC only** for the common solution. Debug builds link the Release C++ runtime and Release Qt/libs (no mixing two runtimes).
- **Do not build inside `QtGui\`.** It carries a Windows "Low" integrity label; programs built there cannot save settings and `llama-server` hangs. Build folder lives at `FEM3D-build\` (git-ignored). When cleaning `FEM3D-build`, keep `vcpkg_installed\` (OCCT is slow to rebuild).
- **Qt** is at `C:\Qt\6.12.1\msvc2022_64`, not in vcpkg. `pybind11` is in `ThermalSolver\thirdparty`. Python packages come from `pip` (`requirements.txt`). `llama-server.exe` comes with LM Studio.
- **Layering (enforced by ctest `layering`):** Qt only in `QtGui`; OCCT only in `PartViewer`; AppCore and ThermalSolver include no Qt and do not know each other; AppCore reaches the solver only through its process (`AppCore/include/workbench/ports.h`); Meshing does not import the solver. AppCore is single-threaded and must never block — use callbacks; decisions belong in AppCore, not QML.
- **One solver process, one model.** `server.py` lists its messages at the top. `ToolRunner.tools()` adds the current surface/solid/material names as enums; one tool runs at a time; cancel and progress go through `ToolRunner`. After a crash `SolverClient` starts the process again and replays the calls that made the model.
- **Adding a tool:** same name + argument names in `api.json`, `Session`/`PartTools`, `bindings.cpp`; a button in `commands.cpp`; `READ_ONLY` in `fem3d_tools.py` if read-only; `_SURFACE_ARGS` in `fem3d_tools.py` if it takes a surface; plus a test.
- **Adding a boundary condition:** add a case in `Session::heatFlows()` (anything not fixed or flux is treated as convection).
- **Logging is for debugging only:** off unless the workbench starts with `--debug`. Python logs to `logging.getLogger("fem3d")`, Qt code to a `fem3d.*` logging category. Never log chat text or API keys.
- **Units:** SI (m, K, s, W) everywhere, except geometry files for display and inside the Netgen worker (mm).
- **Do not commit without asking.** Branch is `rename-thermal-solver` (made from `feature/bottom-chat-layout` → `feature/qt-workbench` → `main`).
- `FEM3D Architecture.html` and `FEM3D Design Patterns.html` are local user files: keep up to date, never add to git (in `.gitignore`).

## CI

`.github/workflows/build.yml` builds + tests on `windows-2022` for pushes to `main`, PRs, and manual dispatch. OCCT (~220 MB) is cached; tests use Qt's software OpenGL (`opengl32sw.dll` copied next to the exe), so "MSAA textures are not supported" messages are expected. Debug, MKL, and real-model chat are not tested there.

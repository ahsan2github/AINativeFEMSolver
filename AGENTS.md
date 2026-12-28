# Programming & Architecture Rules

## 1. Core Languages & Standards
- **C++**: Default to modern **C++17** (or C++20 when explicitly requested). Use strict const-correctness, RAII, smart pointers (`std::unique_ptr`, `std::shared_ptr`), and standard library algorithms over raw loops where clarity improves.
- **Python**: Target Python 3.10+. Include type hints (`typing`), docstrings for public functions/classes, and follow PEP 8.
- **Warnings & Safety**: Code must compile cleanly under `-Wall -Wextra -Wpedantic` (GCC/Clang) or `/W4` (MSVC) with zero implicit narrowing conversions or unused parameters.

## 2. Numerical & Scientific Computing
- **Eigen3**: Prefer Eigen matrix/vector expressions over manual loops to preserve SIMD vectorization. Never use `auto` with Eigen expression templates unless intentionally capturing a lazy expression; evaluate explicitly with `.eval()` or assign to a concrete Eigen type (e.g., `Eigen::VectorXd`) to avoid dangling references.
- **Floating Point**: Never compare floating-point numbers with `==` or `!=`. Use relative/absolute tolerances (e.g., `isApprox()` in Eigen or `EXPECT_NEAR` in GoogleTest).
- **Units & Indices**: Document physical units (default to SI) in variable names or comments. Use `std::size_t` or `Eigen::Index` consistently to avoid signed/unsigned mismatch warnings.

## 3. Build System & Testing
- **CMake**: Use modern target-based CMake (`target_link_libraries`, `target_include_directories`, `target_compile_features`). Avoid global `include_directories()` or `add_compile_options()`.
- **GoogleTest**: Pair any new algorithm, solver, or data structure with unit tests covering edge cases, boundary conditions, and analytical/known benchmarks.

## 4. Code Structure & Output Format
- **Descriptive Naming**: Do not use single-character variable names (e.g., use `rowIndex`, `colIndex`, `nodeIdx`, `displacement`, `residual` instead of `i`, `j`, `n`, `u`, `r`). Even in loop counters and math translations, prioritize self-documenting names. Every member variable, private or public, in classes and in structs, is named `m_variableName` (e.g., `m_stiffnessMatrix`, `m_tolerance`), without a leading or trailing underscore; physical symbols keep their capital (`m_T`). Exceptions: static constants (`kMaxTurns`) and enum values. Names in Python and JSON have no `m_`.
- **Complete & Compilable**: Always provide full, self-contained, runnable code snippets rather than high-level pseudocode or `// ... rest of code` placeholders.
- **First-Principles Clarity**: Briefly explain the mathematical formulation, memory layout, or algorithmic complexity ($O(\cdot)$) before presenting the implementation when building solvers or data structures.
- **No Unrequested Changes**: When modifying existing code, preserve existing architecture, naming conventions, and comments. Only change what is required for the task.
- **Error Handling**: Validate inputs at API boundaries (e.g., matrix dimensions, null pointers, file I/O) and fail loudly with descriptive error messages or exceptions rather than silently returning defaults.

## 5. Git & Documentation
- Keep functions small, cohesive, and single-purpose.
- Write concise inline comments explaining *why* (mathematical/design rationale), not *what* the syntax already says.
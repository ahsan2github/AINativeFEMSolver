"""Pick a heat-transfer case, send it to the local LLM in Jan, and let it solve it with the FEM3D tools.

Run from anywhere (with the Python the .pyd was built for):
    C:\\Users\\ahsan\\AppData\\Local\\Python\\pythoncore-3.15-64\\python.exe python\\run_cases.py          # menu
    ...python.exe python\\run_cases.py 1              # case by number
    ...python.exe python\\run_cases.py bar_fixed_ends  # case by name
    ...python.exe python\\run_cases.py --list         # list the cases

Each simple case has a hand solution, printed after the run so you can check the model's numbers.
After the run the script exports the results itself to OUTPUT_BASE/output/<case name>/<case name>.pvd.
The hand solution is NOT sent to the model. To add a case, add an entry to CASES.
"""
import datetime as dt
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from agent import Agent, ChatClient, RUNS_DIR  # noqa: E402
from fem3d_tools import ROOT  # noqa: E402

# ---- settings -------------------------------------------------------------------------
BASE_URL = "http://localhost:1337/v1"            # Jan's local API server
MODEL = "Qwen3_8-9B-Q6_K"                         # id from GET /v1/models
API_KEY = os.environ.get("JAN_API_KEY")          # None is fine while Jan has no key set
TEMPERATURE = 0.2
MAX_TOKENS = 8192                                 # per reply, thinking included
MAX_TURNS = 30
NO_THINK = False                                  # True appends /no_think (shorter Qwen3 replies)
NO_ONEOF = False                                  # True if Jan rejects 'oneOf' in the tool schemas
OUTPUT_BASE = Path(r"C:\Users\ahsan\Desktop")  # results go to OUTPUT_BASE/output/<case name>/
# ----------------------------------------------------------------------------------------

# Common bar: 100 x 10 x 10 mm aluminium, k = 200 W/(m K), A = 1e-4 m^2, L = 0.1 m
# -> conduction resistance R = L/(kA) = 5 K/W.
CASES = {
    "bar_fixed_ends": {
        "title": "Bar, both ends at fixed temperatures, sides insulated (steady)",
        "problem": (
            "An aluminium bar is 100 mm long (along x) with a 10 x 10 mm square cross-section. "
            "Thermal conductivity 200 W/(m K). Use a 5 mm voxel size. "
            "The end at x = 0 is held at 100 degC and the end at x = 100 mm at 20 degC; "
            "all four side faces are insulated. Find the steady-state temperature at the middle of the bar "
            "(x = 50 mm, y = 5 mm, z = 5 mm) and the heat flow through the hot end."),
        "reference": (
            "Linear profile. T(50 mm) = 60 degC = 333.15 K.\n"
            "Q = k A dT / L = 200 * 1e-4 * 80 / 0.1 = 16 W into the hot end (+16 W), -16 W at the cold end."),
    },
    "bar_convection_end": {
        "title": "Bar, one end fixed, other end cooled by convection (steady)",
        "problem": (
            "An aluminium bar is 100 mm long (along x) with a 10 x 10 mm square cross-section. "
            "Thermal conductivity 200 W/(m K). Use a 5 mm voxel size. "
            "The end at x = 0 is held at 100 degC. The end at x = 100 mm is cooled by air at 20 degC with "
            "h = 50 W/(m^2 K). The side faces are insulated. Find the steady-state temperature of the cooled "
            "end and the heat flow through the bar."),
        "reference": (
            "Series resistances: R_cond = 5 K/W, R_conv = 1/(hA) = 1/(50 * 1e-4) = 200 K/W.\n"
            "Q = 80 / 205 = 0.3902 W.  T_end = 20 + 0.3902 * 200 = 98.05 degC = 371.20 K."),
    },
    "bar_heat_flux_end": {
        "title": "Bar, one end fixed, 10 W heat input at the other end (steady)",
        "problem": (
            "An aluminium bar is 100 mm long (along x) with a 10 x 10 mm square cross-section. "
            "Thermal conductivity 200 W/(m K). Use a 5 mm voxel size. "
            "The end at x = 0 is held at 20 degC. A heater puts 10 W uniformly into the end at x = 100 mm. "
            "The side faces are insulated. Find the steady-state temperature of the heated end."),
        "reference": (
            "dT = Q R = 10 * 5 = 50 K.  T_heated = 70 degC = 343.15 K.  Heat flow at the fixed end = -10 W."),
    },
    "composite_bar": {
        "title": "Two-material bar: aluminium half + steel half (steady)",
        "problem": (
            "A bar 100 mm long (along x) with a 10 x 10 mm square cross-section is made of two materials: "
            "aluminium (k = 200 W/(m K)) from x = 0 to 50 mm and steel (k = 50 W/(m K)) from x = 50 to 100 mm. "
            "Use a 5 mm voxel size. The end at x = 0 is held at 100 degC and the end at x = 100 mm at 20 degC; "
            "the side faces are insulated. Find the steady-state temperature at the joint (x = 50 mm, "
            "y = 5 mm, z = 5 mm) and the heat flow through the bar."),
        "reference": (
            "R_al = 0.05/(200 * 1e-4) = 2.5 K/W, R_steel = 0.05/(50 * 1e-4) = 10 K/W.\n"
            "Q = 80 / 12.5 = 6.4 W.  T_joint = 100 - 6.4 * 2.5 = 84 degC = 357.15 K."),
    },
    "slab_heat_generation": {
        "title": "Slab with uniform internal heating, both faces fixed (steady)",
        "problem": (
            "A 10 x 10 x 10 mm block of material with conductivity 20 W/(m K) generates heat uniformly at "
            "1e8 W/m^3. The faces at x = 0 and x = 10 mm are held at 20 degC; the other four faces are "
            "insulated. Use a 0.5 mm voxel size. Find the steady-state maximum temperature and the heat flow "
            "through each of the two fixed faces."),
        "reference": (
            "T_max = T0 + q L^2 / (8 k) = 20 + 1e8 * 0.01^2 / 160 = 82.5 degC = 355.65 K (at x = 5 mm).\n"
            "Total generated = 1e8 * 1e-6 = 100 W, so -50 W through each fixed face."),
    },
    "block_heating_transient": {
        "title": "Insulated block heated by an internal 1 W source (transient)",
        "problem": (
            "A 10 x 10 x 10 mm aluminium block (k = 200 W/(m K), density 2700 kg/m^3, specific heat "
            "900 J/(kg K)) is perfectly insulated on all faces and starts at 20 degC. A 1 W heat source is "
            "spread uniformly through the whole block. Use a 1 mm voxel size. Simulate 10 s with a 0.5 s "
            "time step and find the mean temperature of the block at t = 10 s."),
        "reference": (
            "No losses, so dT/dt = P / (rho c V) = 1 / (2700 * 900 * 1e-6) = 0.4115 K/s.\n"
            "T(10 s) = 20 + 4.115 = 24.115 degC = 297.27 K (uniform)."),
    },
    "pipe_wall_gmsh": {
        "title": "Pipe wall, meshed with Gmsh, hot inside and cold outside (steady)",
        "problem": (
            "A steel pipe piece is 20 mm long (along z) with an outer radius of 10 mm and a bore of 5 mm radius "
            "through its whole length; its axis is the z axis. Conductivity 15 W/(m K). Mesh it with an element "
            "size of 2.5 mm. The bore wall is held at 400 K and the outer curved wall at 300 K; the two ends are "
            "insulated. Find the steady-state heat flow through the bore wall."),
        "reference": (
            "Q = 2 pi k L dT / ln(r2/r1) = 2 pi * 15 * 0.02 * 100 / ln 2 = 271.9 W into the bore wall."),
    },
    "plate_laser": {
        "title": "Steel plate with bolt hole, moving laser (transient, the full demo)",
        "problem": (
            "A 20 x 10 x 3 mm steel plate has a through bolt hole of radius 2.5 mm whose axis is vertical "
            "(along the 3 mm thickness) and passes through x = 17 mm, y = 5 mm. Use a 0.5 mm voxel size. "
            "Steel: conductivity 14 W/(m K), density 7900 kg/m^3, specific heat 480 J/(kg K); conductivity "
            "rises 0.12 % per K and specific heat 0.04 % per K, both relative to 20 degC. "
            "The bottom face is held at 20 degC. The top face loses heat by convection with h = 20 W/(m^2 K) "
            "to 20 degC air, and the bolt hole wall with h = 10 W/(m^2 K) to 20 degC air. "
            "A 50 W laser with a 1 mm beam radius, absorbed in the top 0.5 mm, starts on the top face at "
            "x = 2 mm, y = 5 mm and moves in +x at 6 mm/s, switching off at t = 2 s. "
            "The plate starts at 20 degC. Simulate 4 s with a 0.05 s time step, saving every 4th step. "
            "Report: the peak temperature at t = 2 s; the highest temperature the bolt hole wall reaches over "
            "the whole run; the heat flow through the bottom face at t = 2 s; and the energy balance at "
            "t = 2 s."),
        "reference": (
            "From examples/plate_laser.json: peak 923.158 K at t = 2 s; bolt hole max 891.077 K at t = 2 s;\n"
            "bottom heat flow -41.511 W at t = 2 s; generated 42.37 W, stored 0.688 W, imbalance ~1e-13."),
    },
}


def list_cases() -> None:
    for i, (name, case) in enumerate(CASES.items(), 1):
        print(f"  {i}. {name:24s} {case['title']}")


def pick_case(arg: str | None) -> str:
    names = list(CASES)
    if arg is None:
        print("Cases:")
        list_cases()
        arg = input("Pick a case (number or name): ").strip()
    if arg.isdigit() and 1 <= int(arg) <= len(names):
        return names[int(arg) - 1]
    if arg in CASES:
        return arg
    raise SystemExit(f"unknown case '{arg}'. Run with --list to see the cases.")


def main(argv: list[str]) -> int:
    if argv and argv[0] in ("--list", "-l"):
        list_cases()
        return 0
    name = pick_case(argv[0] if argv else None)
    case = CASES[name]
    os.chdir(ROOT)                                # relative paths the model might use land in FEM3D
    case_dir = OUTPUT_BASE / "output" / name
    problem = case["problem"]
    print(f"\n=== {name}: {case['title']}\n\nProblem:\n{problem}\n")

    client = ChatClient(BASE_URL, MODEL, API_KEY, TEMPERATURE, MAX_TOKENS)
    stamp = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    log_path = RUNS_DIR / f"{stamp}-{name}-{MODEL}.jsonl"

    agent = Agent(client, max_turns=MAX_TURNS, no_oneof=NO_ONEOF, no_think=NO_THINK, log_path=log_path)
    result = agent.run(problem)

    # Export here rather than asking the model, so every case lands in its own folder.
    case_dir.mkdir(parents=True, exist_ok=True)
    reply = agent.runner.call("export_vtk", {"path": str(case_dir / name)})
    if reply["ok"]:
        print(f"\nVTK: {case_dir / name}.pvd  ({len(reply['result']['files']) - 1} .vtu files)")
    else:
        print(f"\nVTK export skipped: {reply['error']}")

    print("\n--- Hand solution (for checking; not shown to the model) ---")
    print(case["reference"])
    print(f"\nstop reason: {result['stop']}")
    print(f"log: {log_path}")
    return 0 if result["stop"] == "answer" else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

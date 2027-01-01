"""Pick a heat-transfer case, send it to the local LLM in Jan, and let it solve it with the FEMi3D tools.

Run from anywhere (with the Python the .pyd was built for):
    C:\\Users\\ahsan\\AppData\\Local\\Python\\pythoncore-3.15-64\\python.exe python\\run_cases.py          # menu
    ...python.exe python\\run_cases.py 1              # case by number
    ...python.exe python\\run_cases.py bracket_steady # case by name
    ...python.exe python\\run_cases.py --list         # list the cases

After the run the script exports the results itself to OUTPUT_BASE/output/<case name>/<case name>.pvd.
To add a case, add an entry to CASES.
"""
import datetime as dt
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from orchestrator import RUNS_DIR, ChatClient, run_problem  # noqa: E402
from fem3d_tools import ROOT, ToolRunner  # noqa: E402

# ---- settings -------------------------------------------------------------------------
BASE_URL = "http://localhost:1337/v1"            # Jan's local API server
MODEL = "Qwen3_8-9B-Q6_K"                         # id from GET /v1/models
API_KEY = os.environ.get("JAN_API_KEY")          # None is fine while Jan has no key set
TEMPERATURE = 0.2
MAX_TOKENS = 8192                                 # per reply, thinking included
MAX_TURNS = 30
THINKING = True                                   # False: shorter replies
OUTPUT_BASE = Path(r"C:\Users\ahsan\Desktop")  # results go to OUTPUT_BASE/output/<case name>/
# ----------------------------------------------------------------------------------------

CASES = {
    "bracket_steady": {
        "title": "Imported CAD bracket, 10 W into top, cooled at bottom and exterior (steady)",
        "problem": (
            "Import the CAD file tests/python/data/welded-bracket.step and mesh it with an element size of 6 mm. "
            "Assign aluminium from the material library. Hold the bottom face at 20 degC, apply 10 W of heat "
            "uniformly on the top face, and add convection with h = 15 W/(m^2 K) to 20 degC air on the exterior. "
            "Run a steady-state solve and report the maximum temperature, the heat flow through the bottom face, "
            "and the energy balance."),
        "reference": "Energy balance relative imbalance < 1e-9; generated = 0, net boundary heat flow = 0.",
    },
    "bracket_pin_hole": {
        "title": "Imported CAD bracket, 10 W into pin hole wall, bottom fixed at 300 K (steady)",
        "problem": (
            "Import the CAD file tests/python/data/welded-bracket.step and mesh it with an element size of 6 mm. "
            "Use a metal with thermal conductivity 200 W/(m K). Apply 10 W uniformly into the pin hole wall "
            "(the cylindrical face centered near x = 0, y = 0, z = 60 mm) and hold the bottom face (zmin) at 300 K; "
            "all other faces are insulated. Find the steady-state maximum temperature and the heat flow through zmin."),
        "reference": "Heat flow through zmin = -10 W; energy balance relative imbalance < 1e-9.",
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
    os.chdir(ROOT)                                # relative paths the model might use land in FEMi3D
    case_dir = OUTPUT_BASE / "output" / name
    problem = case["problem"]
    print(f"\n=== {name}: {case['title']}\n\nProblem:\n{problem}\n")

    client = ChatClient(BASE_URL, MODEL, API_KEY, TEMPERATURE, MAX_TOKENS, THINKING)
    stamp = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    log_path = RUNS_DIR / f"{stamp}-{name}-{MODEL}.jsonl"

    runner = ToolRunner()
    result = run_problem(client, problem, log_path, MAX_TURNS, runner=runner)

    # Export here rather than asking the model, so every case lands in its own folder.
    case_dir.mkdir(parents=True, exist_ok=True)
    reply = runner.call("export_vtk", {"path": str(case_dir / name)})
    if reply["ok"]:
        print(f"\nVTK: {case_dir / name}.pvd  ({len(reply['result']['files']) - 1} .vtu files)")
    else:
        print(f"\nVTK export skipped: {reply['error']}")

    print("\n--- Reference (for checking; not shown to the model) ---")
    print(case["reference"])
    print(f"log: {log_path}")
    return 0 if result["answer"] and not result["error"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

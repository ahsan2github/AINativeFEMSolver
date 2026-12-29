"""Logging of the solver process: off by default, and useful after a crash."""
import json
import os
import subprocess
import sys
from pathlib import Path

PYTHON = Path(__file__).resolve().parents[2] / "python"


def run(code_or_script, folder, text=""):
    environment = {key: value for key, value in os.environ.items() if key != "FEM3D_LOG_DIR"}
    if folder:
        environment["FEM3D_LOG_DIR"] = str(folder)
    return subprocess.run([sys.executable, *code_or_script], input=text, capture_output=True, encoding="utf-8", env=environment,
                          cwd=PYTHON, timeout=60)


def lines(*messages):
    return "".join(json.dumps(message) + "\n" for message in messages)


def test_nothing_is_written_by_default(tmp_path):
    result = run(["server.py"], None, lines({"type": "nonsense"}))
    assert result.returncode == 0 and "unknown message type 'nonsense'" in result.stderr       # problems still reach stderr
    assert "start, Python" not in result.stderr
    assert run(["-c", "import debug_log, logging; debug_log.start(); print(logging.getLogger('fem3d').handlers)"], None).stdout == "[]\n"


def test_the_log_has_the_calls_but_no_secrets(tmp_path):
    chat = {"type": "chat", "chat": 1, "text": "private words", "endpoint": {"base_url": "http://127.0.0.1:1", "api_key": "secret-key"}}
    # The end of the input ends the process, so the call goes through ToolRunner here.
    code = "import debug_log; debug_log.start(); from fem3d_tools import ToolRunner; ToolRunner().call('solve_steady', {})"
    assert run(["-c", code], tmp_path / "logs").returncode == 0
    run(["-c", "import sys, json, debug_log, server; from orchestrator import ChatClient; debug_log.start(); "
               "s = server.Server(server.ToolRunner(), None, sys.stdout); m = json.loads(sys.stdin.readline()); "
               "s._run_chat(m, ChatClient(**m['endpoint']))"], tmp_path / "logs", lines(chat))
    log = (tmp_path / "logs" / "solver.log").read_text(encoding="utf-8")
    assert "solve_steady {}" in log and "solve_steady: " in log and " after 0." in log
    assert "a message of 13 characters" in log and "no connection" in log
    assert "private words" not in log and "secret-key" not in log


def test_a_crash_in_c_code_leaves_a_trace(tmp_path):
    result = run(["-c", "import debug_log, faulthandler; debug_log.start(); faulthandler._sigsegv()"], tmp_path)
    assert result.returncode != 0
    assert "most recent call first" in (tmp_path / "solver_crash.log").read_text(encoding="utf-8")

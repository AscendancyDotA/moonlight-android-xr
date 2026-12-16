"""A long lived job runner for the iw3 venv: imports torch once (E: is so slow that every new torch process spends
minutes faulting in its DLLs) and then runs queued scripts in-process, one at a time.

  /e/dev/iw3py.sh tools/round12/jobd.py <jobs dir>
A job is <jobs dir>/<name>.json {"script": path, "argv": [...]}; its output goes to <name>.log and <name>.done is
written at the end (with the exception text if it failed). <jobs dir>/STOP ends the runner.
"""
import contextlib
import json
import os
import runpy
import sys
import time
import traceback

sys.path.insert(0, ".")
import numpy  # noqa: E402,F401
import torch  # noqa: E402,F401

jobs = sys.argv[1]
os.makedirs(jobs, exist_ok=True)
print("ready", flush=True)
while not os.path.exists(os.path.join(jobs, "STOP")):
    todo = sorted(f for f in os.listdir(jobs) if f.endswith(".json")
                  and not os.path.exists(os.path.join(jobs, f[:-5] + ".done")))
    if not todo:
        time.sleep(5)
        continue
    name = todo[0][:-5]
    job = json.load(open(os.path.join(jobs, todo[0])))
    t0 = time.time()
    err = ""
    with open(os.path.join(jobs, name + ".log"), "w", buffering=1) as log, \
            contextlib.redirect_stdout(log), contextlib.redirect_stderr(log):
        old = sys.argv
        sys.argv = [job["script"]] + job.get("argv", [])
        try:
            runpy.run_path(job["script"], run_name="__main__")
        except SystemExit as e:
            err = "" if not e.code else "exit %r" % e.code
        except BaseException:  # noqa: BLE001
            err = traceback.format_exc()
        finally:
            sys.argv = old
    with open(os.path.join(jobs, name + ".done"), "w") as f:
        f.write("%.0f s\n%s" % (time.time() - t0, err))
    print(name, "%.0f s" % (time.time() - t0), "FAILED" if err else "ok", flush=True)
    torch.cuda.empty_cache()

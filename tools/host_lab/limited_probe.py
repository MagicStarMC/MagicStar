"""Start one lab client with a Windows job limit. Never place BDS in this job."""
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import subprocess
import sys


class Limits(c.Structure):
    _fields_ = [
        ("process_time", c.c_longlong), ("job_time", c.c_longlong), ("flags", w.DWORD),
        ("minimum", c.c_size_t), ("maximum", c.c_size_t), ("active", w.DWORD),
        ("affinity", c.c_size_t), ("priority", w.DWORD), ("scheduling", w.DWORD)
    ]


class Extended(c.Structure):
    _fields_ = [
        ("basic", Limits), ("io", c.c_ulonglong * 6), ("process_memory", c.c_size_t),
        ("job_memory", c.c_size_t), ("peak_process", c.c_size_t), ("peak_job", c.c_size_t)
    ]


def limit_process():
    kernel = c.WinDLL("kernel32", use_last_error=True)
    kernel.CreateJobObjectW.argtypes = [c.c_void_p, w.LPCWSTR]
    kernel.CreateJobObjectW.restype = w.HANDLE
    kernel.GetCurrentProcess.restype = w.HANDLE
    kernel.SetInformationJobObject.argtypes = [w.HANDLE, c.c_int, c.c_void_p, w.DWORD]
    kernel.QueryInformationJobObject.argtypes = [w.HANDLE, c.c_int, c.c_void_p, w.DWORD, c.c_void_p]
    kernel.AssignProcessToJobObject.argtypes = [w.HANDLE, w.HANDLE]
    job = kernel.CreateJobObjectW(None, None)
    settings = Extended()
    settings.basic.flags = 0x100  # JOB_OBJECT_LIMIT_PROCESS_MEMORY
    settings.process_memory = 192 * 1024 * 1024
    if (not job or not kernel.SetInformationJobObject(job, 9, c.byref(settings), c.sizeof(settings))
            or not kernel.AssignProcessToJobObject(job, kernel.GetCurrentProcess())):
        raise c.WinError(c.get_last_error())
    check = Extended()
    if (not kernel.QueryInformationJobObject(job, 9, c.byref(check), c.sizeof(check), None)
            or check.process_memory != settings.process_memory or not check.basic.flags & settings.basic.flags):
        raise RuntimeError("client memory limit unavailable")
    return job


if __name__ == "__main__":
    if len(sys.argv) != 5 or not Path(sys.argv[1]).is_file() or not sys.argv[3].startswith("127.0.0.1:"):
        raise SystemExit("expected PROBE OUTPUT LOOPBACK:PORT SCENARIO")
    job = limit_process()
    env = dict(os.environ, GOMEMLIMIT="64MiB", GOMAXPROCS="1", GOTRACEBACK="none")
    sys.exit(subprocess.call(sys.argv[1:], env=env, stdin=subprocess.DEVNULL, stdout=sys.stdout,
                             stderr=sys.stderr, creationflags=subprocess.CREATE_NO_WINDOW))

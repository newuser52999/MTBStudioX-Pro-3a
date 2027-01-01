"""Private model process lifetime, no model weights or inference provider changes.
Windows: a gated helper cannot start the model before the host owns its job.
The job is unnamed, non-inheritable, and kills its members on host exit.
"""
import os
import subprocess
import sys
import threading
import time
from pathlib import Path


class WindowsJob:
    def __init__(self):
        import ctypes as c
        from ctypes import wintypes as w
        self.c = c
        self.lock = threading.Lock()
        self.k = c.WinDLL("kernel32", use_last_error=True)
        def bind(name, args, ret):
            fn = getattr(self.k, name)
            fn.argtypes, fn.restype = args, ret
            return fn
        self.create = bind("CreateJobObjectW", [c.c_void_p, w.LPCWSTR], w.HANDLE)
        self.set_info = bind("SetInformationJobObject", [w.HANDLE, c.c_int, c.c_void_p, w.DWORD], w.BOOL)
        self.assign = bind("AssignProcessToJobObject", [w.HANDLE, w.HANDLE], w.BOOL)
        self.kill = bind("TerminateJobObject", [w.HANDLE, w.UINT], w.BOOL)
        self.query = bind("QueryInformationJobObject", [w.HANDLE, c.c_int, c.c_void_p, w.DWORD, c.c_void_p], w.BOOL)
        self.release = bind("CloseHandle", [w.HANDLE], w.BOOL)
        class Basic(c.Structure):
            _fields_ = [("per_process", c.c_longlong), ("per_job", c.c_longlong),
                        ("flags", w.DWORD), ("min_ws", c.c_size_t), ("max_ws", c.c_size_t),
                        ("active_limit", w.DWORD), ("affinity", c.c_size_t),
                        ("priority", w.DWORD), ("scheduling", w.DWORD)]
        class Extended(c.Structure):
            _fields_ = [("basic", Basic), ("io", c.c_ulonglong * 6),
                        ("process_limit", c.c_size_t), ("job_limit", c.c_size_t),
                        ("peak_process", c.c_size_t), ("peak_job", c.c_size_t)]
        class Accounting(c.Structure):
            _fields_ = [("times", c.c_longlong * 4), ("page_faults", w.DWORD),
                        ("total", w.DWORD), ("active", w.DWORD), ("terminated", w.DWORD)]
        self.Accounting = Accounting
        self.handle = self.create(None, None)
        if not self.handle:
            raise c.WinError(c.get_last_error())
        x = Extended()
        x.basic.flags = 0x2000 # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        if not self.set_info(self.handle, 9, c.byref(x), c.sizeof(x)):
            err = c.get_last_error()
            self.release(self.handle)
            self.handle = None
            raise c.WinError(err)

    def attach(self, proc):
        # Popen's Windows native process handle identifies this exact process.
        # The gate is still waiting; no model child has started.
        if not self.assign(self.handle, int(proc._handle)):
            raise self.c.WinError(self.c.get_last_error())

    def terminate(self):
        with self.lock:
            if self.handle and not self.kill(self.handle, 1):
                raise self.c.WinError(self.c.get_last_error())

    def drain(self, timeout=5.0):
        with self.lock:
            if not self.handle:
                return
            if not self.kill(self.handle, 1):
                raise self.c.WinError(self.c.get_last_error())
            deadline = time.monotonic() + timeout
            while True:
                counts = self.Accounting()
                if not self.query(self.handle, 1, self.c.byref(counts), self.c.sizeof(counts), None):
                    raise self.c.WinError(self.c.get_last_error())
                if counts.active == 0:
                    break
                if time.monotonic() >= deadline:
                    raise TimeoutError("Windows model job not empty")
                time.sleep(.02)
            if not self.release(self.handle):
                raise self.c.WinError(self.c.get_last_error())
            self.handle = None

    def abandon_empty(self):
        # Only for failure before launch permission is delivered.
        with self.lock:
            if self.handle:
                if not self.release(self.handle):
                    raise self.c.WinError(self.c.get_last_error())
                self.handle = None


class LaunchCleanupError(RuntimeError):
    def __init__(self, proc, job):
        super().__init__("Model launch cleanup not confirmed; replacement blocked")
        self.proc, self.job = proc, job


def launch(args, env, diagnostics=False):
    stderr = None if diagnostics else subprocess.DEVNULL
    if os.name != "nt":
        return subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                stderr=stderr, env=env), None
    job = WindowsJob()
    proc = None
    attached = False
    try:
        gate = Path(__file__).resolve()
        proc = subprocess.Popen([sys.executable, "-I", "-B", str(gate), "--gate",
                                 *map(os.fspath, args)], stdin=subprocess.PIPE,
                                stdout=subprocess.DEVNULL, stderr=stderr, env=env,
                                creationflags=subprocess.CREATE_NO_WINDOW)
        job.attach(proc)
        attached = True
        proc.stdin.write(b"START\n")
        proc.stdin.flush()
        proc.stdin.close()
        return proc, job
    except BaseException:
        # Never release the model gate for an unassigned process. Retain
        # cleanup ownership if Windows cannot confirm termination.
        try:
            if proc is not None and proc.stdin is not None:
                try: proc.stdin.close()
                except OSError: pass
            if attached:
                job.drain()
            else:
                if proc is not None and proc.poll() is None:
                    proc.terminate()
                    proc.wait(timeout=5)
                job.abandon_empty()
            if proc is not None:
                proc.wait(timeout=5)
        except Exception as cleanup:
            raise LaunchCleanupError(proc, job) from cleanup
        raise


def _gate(args):
    # Only launched by the local model owner. EOF or any other token exits.
    if sys.stdin.buffer.readline(16) != b"START\n" or not args:
        return 125
    proc = subprocess.Popen(args, stdin=subprocess.DEVNULL,
                            creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
    return proc.wait()


if __name__ == "__main__":
    if len(sys.argv) < 3 or sys.argv[1] != "--gate":
        raise SystemExit(125)
    raise SystemExit(_gate(sys.argv[2:]))

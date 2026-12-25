"""Runs a test script on a Windows desktop of its own, which is never shown.

A script calls hidden.run_hidden() first thing. It then starts again on the hidden desktop, with every program
it starts, and the visible copy only waits. Nothing it opens can be seen, come to the front, take the focus
or meet the real mouse and keyboard. If the desktop can't be made, the script stops: it never runs in view.
(The clipboard is shared between desktops, so tests must not use it.)
"""
import ctypes
import os
import subprocess
import sys
from ctypes import wintypes

FLAG = "FIBSMASTER_HIDDEN_DESKTOP"


class STARTUPINFO(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("lpReserved", wintypes.LPWSTR), ("lpDesktop", wintypes.LPWSTR), ("lpTitle", wintypes.LPWSTR)] + \
               [(n, wintypes.DWORD) for n in ("dwX", "dwY", "dwXSize", "dwYSize", "dwXCountChars", "dwYCountChars", "dwFillAttribute", "dwFlags")] + \
               [("wShowWindow", wintypes.WORD), ("cbReserved2", wintypes.WORD), ("lpReserved2", ctypes.c_void_p),
                ("hStdInput", wintypes.HANDLE), ("hStdOutput", wintypes.HANDLE), ("hStdError", wintypes.HANDLE)]


class PROCESS_INFORMATION(ctypes.Structure):
    _fields_ = [("hProcess", wintypes.HANDLE), ("hThread", wintypes.HANDLE), ("dwProcessId", wintypes.DWORD), ("dwThreadId", wintypes.DWORD)]


def desktop_name():
    """The desktop this thread is on ("Default" is the one people see)."""
    u, k = ctypes.windll.user32, ctypes.windll.kernel32
    u.GetThreadDesktop.restype = wintypes.HANDLE
    u.GetUserObjectInformationW.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p]
    name = ctypes.create_unicode_buffer(256)
    u.GetUserObjectInformationW(u.GetThreadDesktop(k.GetCurrentThreadId()), 2, name, 512, None)
    return name.value


def run_hidden():
    if os.environ.get(FLAG):
        if desktop_name() == "Default":
            sys.exit("hidden.py: this is the visible desktop. Stopped.")
        return
    u = ctypes.WinDLL("user32", use_last_error=True)
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    u.CreateDesktopW.restype = wintypes.HANDLE
    u.CreateDesktopW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
    k.GetStdHandle.restype = wintypes.HANDLE
    k.CreateProcessW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.BOOL, wintypes.DWORD,
                                 ctypes.c_void_p, wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p]
    name = "FIBSMasterTest%d" % os.getpid()
    if not u.CreateDesktopW(name, None, None, 0, 0x10000000, None):
        sys.exit("hidden.py: no hidden desktop (error %d). Stopped, so that nothing opens in view." % ctypes.get_last_error())
    sys.stdout.flush()
    si, pi = STARTUPINFO(), PROCESS_INFORMATION()
    si.cb, si.lpDesktop, si.dwFlags = ctypes.sizeof(si), "WinSta0\\" + name, 0x100
    for field, n in (("hStdInput", -10), ("hStdOutput", -11), ("hStdError", -12)):
        h = k.GetStdHandle(n)
        k.SetHandleInformation(wintypes.HANDLE(h), 1, 1)
        setattr(si, field, h)
    os.environ[FLAG] = name
    cmd = ctypes.create_unicode_buffer(subprocess.list2cmdline([sys.executable, "-u", os.path.abspath(sys.argv[0])] + sys.argv[1:]))
    if not k.CreateProcessW(sys.executable, cmd, None, None, True, 0x08000000, None, None, ctypes.byref(si), ctypes.byref(pi)):
        sys.exit("hidden.py: couldn't start (error %d)." % ctypes.get_last_error())
    k.WaitForSingleObject(pi.hProcess, 0xFFFFFFFF)
    code = wintypes.DWORD()
    k.GetExitCodeProcess(pi.hProcess, ctypes.byref(code))
    os._exit(code.value)

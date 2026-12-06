"""Ask a process's top-level window to close, the way a user's close button does.

Windows: post WM_CLOSE to the visible top-level windows of the process (what Process.CloseMainWindow
does). X11 (Linux, also XWayland/WSLg and Xvfb): send the ICCCM WM_DELETE_WINDOW client message to the
windows whose _NET_WM_PID is the process. GLFW (used by raylib) turns either into WindowShouldClose().
This is a normal close request, not a kill: the application decides how to shut down.
"""
from __future__ import annotations

import ctypes
import ctypes.util
import sys


def _close_windows(pid: int) -> int:
    from ctypes import wintypes
    user32 = ctypes.WinDLL("user32", use_last_error=True)
    WM_CLOSE = 0x0010
    found = []
    proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def callback(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True
    user32.EnumWindows(proc(callback), 0)
    for hwnd in found:
        user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
    return len(found)


class _XClientMessage(ctypes.Structure):
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("send_event", ctypes.c_int),
                ("display", ctypes.c_void_p), ("window", ctypes.c_ulong), ("message_type", ctypes.c_ulong),
                ("format", ctypes.c_int), ("data", ctypes.c_long * 5)]


class _XEvent(ctypes.Union):
    _fields_ = [("xclient", _XClientMessage), ("pad", ctypes.c_long * 24)]


def _close_x11(pid: int) -> int:
    path = ctypes.util.find_library("X11") or "libX11.so.6"
    x = ctypes.CDLL(path)
    x.XOpenDisplay.restype = ctypes.c_void_p
    x.XOpenDisplay.argtypes = [ctypes.c_char_p]
    x.XDefaultRootWindow.restype = ctypes.c_ulong
    x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
    x.XInternAtom.restype = ctypes.c_ulong
    x.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
    x.XQueryTree.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
                             ctypes.POINTER(ctypes.POINTER(ctypes.c_ulong)), ctypes.POINTER(ctypes.c_uint)]
    x.XGetWindowProperty.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_long, ctypes.c_long,
                                     ctypes.c_int, ctypes.c_ulong, ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_int),
                                     ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_ulong),
                                     ctypes.POINTER(ctypes.c_void_p)]
    x.XSendEvent.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_long, ctypes.POINTER(_XEvent)]
    x.XFree.argtypes = [ctypes.c_void_p]
    x.XFlush.argtypes = [ctypes.c_void_p]
    x.XCloseDisplay.argtypes = [ctypes.c_void_p]
    display = x.XOpenDisplay(None)
    if not display:
        raise RuntimeError("Cannot open the X display (is DISPLAY set?)")
    try:
        net_wm_pid = x.XInternAtom(display, b"_NET_WM_PID", 1)
        protocols = x.XInternAtom(display, b"WM_PROTOCOLS", 0)
        delete = x.XInternAtom(display, b"WM_DELETE_WINDOW", 0)
        XA_CARDINAL = 6
        targets = []

        def window_pid(w):
            actual_type = ctypes.c_ulong(); actual_format = ctypes.c_int(); nitems = ctypes.c_ulong()
            after = ctypes.c_ulong(); prop = ctypes.c_void_p()
            if not net_wm_pid:
                return None
            status = x.XGetWindowProperty(display, w, net_wm_pid, 0, 1, 0, XA_CARDINAL, ctypes.byref(actual_type),
                                          ctypes.byref(actual_format), ctypes.byref(nitems), ctypes.byref(after),
                                          ctypes.byref(prop))
            if status != 0 or not prop.value:
                return None
            value = ctypes.cast(prop, ctypes.POINTER(ctypes.c_ulong))[0] if nitems.value else None
            x.XFree(prop)
            return value

        def walk(w, depth=0):
            if depth > 6:
                return
            if window_pid(w) == pid:
                targets.append(w)
            root = ctypes.c_ulong(); parent = ctypes.c_ulong()
            children = ctypes.POINTER(ctypes.c_ulong)(); count = ctypes.c_uint()
            if x.XQueryTree(display, w, ctypes.byref(root), ctypes.byref(parent), ctypes.byref(children), ctypes.byref(count)):
                kids = [children[i] for i in range(count.value)]
                if children:
                    x.XFree(children)
                for child in kids:
                    walk(child, depth + 1)
        walk(x.XDefaultRootWindow(display))
        for w in targets:
            event = _XEvent()
            event.xclient.type = 33                       # ClientMessage
            event.xclient.window = w
            event.xclient.message_type = protocols
            event.xclient.format = 32
            event.xclient.data[0] = delete
            event.xclient.data[1] = 0                     # CurrentTime
            x.XSendEvent(display, w, 0, 0, ctypes.byref(event))
        x.XFlush(display)
        return len(targets)
    finally:
        x.XCloseDisplay(display)


def request_close(pid: int) -> int:
    """Send a close request to every top-level window of ``pid``; returns how many were found."""
    return _close_windows(pid) if sys.platform == "win32" else _close_x11(pid)


if __name__ == "__main__":
    print(request_close(int(sys.argv[1])))

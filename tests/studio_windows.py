"""Exercise ATE Studio through the installed NativeGui automation endpoint."""

import argparse
import ctypes
import json
import os
import subprocess
import time
from pathlib import Path

import win32con
import win32gui
import win32process
from native_gui_automation import Client
from PIL import Image

ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))


def exercise(exe, devtools, out, dark, restart):
    out.mkdir(exist_ok=True, parents=True)
    root = out / "测试工程"
    endpoint = f"ate-{os.getpid()}-{time.time_ns()}"
    args = [exe, "--project", root, "--automation", endpoint]
    if dark:
        args.append("--dark")
    with (out / "studio.log").open("ab") as log:
        p = subprocess.Popen(args, stdout=log, stderr=log)
    client = None
    try:
        deadline = time.monotonic() + 12
        while client is None:
            assert p.poll() is None, p.returncode
            try:
                client = Client.connect(endpoint, devtools=devtools)
            except (RuntimeError, ConnectionError, OSError):
                if time.monotonic() > deadline:
                    raise
                time.sleep(0.1)
        (w,) = client.windows()

        def shot(name):
            w.layout_stable()
            meta, pixels = w.capture()
            Image.frombytes("RGBA", (meta["width"], meta["height"]), pixels).save(
                out / (name + ".png")
            )

        def item(name):
            return w.find_one(automation_id=name)

        def invoke(name):
            item(name).invoke()
            w.layout_stable()

        def wait(name, value):
            w.locator(automation_id=name).wait(
                lambda n: value in n["value"] and n["visible"], timeout=10
            )

        if restart:
            wait("Status", "已恢复")
            wait("Load", "1.5 A")
            invoke("bench")
            wait("ModeB", "读取超时")
            invoke("records")
            wait("History", "超时")
            shot("reopened")
        else:
            shot("flow")
            matches = []

            def collect(hwnd, _):
                if (
                    win32process.GetWindowThreadProcessId(hwnd)[1] == p.pid
                    and win32gui.GetWindowText(hwnd) == "Simple ATE Studio"
                ):
                    matches.append(hwnd)

            win32gui.EnumWindows(collect, None)
            (hwnd,) = matches
            scale = ctypes.windll.user32.GetDpiForWindow(hwnd) / 96
            left, top, right, bottom = win32gui.GetWindowRect(hwnd)
            flags = (
                win32con.SWP_NOACTIVATE | win32con.SWP_NOZORDER | win32con.SWP_NOMOVE
            )
            win32gui.SetWindowPos(
                hwnd, 0, 0, 0, round(940 * scale), round(620 * scale), flags
            )
            time.sleep(0.25)
            shot("narrow")
            win32gui.SetWindowPos(hwnd, 0, 0, 0, right - left, bottom - top, flags)
            time.sleep(0.25)
            invoke("records")
            wait("History", "暂无")
            invoke("sequence")
            wait("Load", "2.0 A")
            item("LessLoad").click()
            wait("Load", "1.5 A")
            invoke("Run")
            wait("Status", "请先保存")
            invoke("Undo")
            wait("Load", "2.0 A")
            invoke("Redo")
            wait("Load", "1.5 A")
            invoke("Close")
            wait("Question", "测试流程")
            shot("prompt")
            invoke("Cancel")
            wait("Load", "1.5 A")
            invoke("Close")
            invoke("SaveClose")
            wait("Status", "已关闭")
            invoke("sequence")
            wait("Load", "1.5 A")
            invoke("bench")
            invoke("B2")
            wait("ModeB", "读取超时")
            shot("bench")
            item("B2").focus()
            item("B2").key(83, 2)
            wait("Status", "台架已保存")
            invoke("Run")
            wait("History", "超时")
            wait("History", "11.85 V")
            wait("History", "完成 1/2")
            shot("results")
            invoke("Debug")
            wait("Status", "带载测量前")
            wait("Status", "已暂停")
            wait("Status", "1.5 A")
            shot("paused")
            invoke("Step")
            wait("Status", "带载测量后")
            invoke("Continue")
            wait("Status", "执行已结束")
            invoke("Debug")
            wait("Status", "已暂停")
            invoke("Stop")
            wait("History", "已取消")
            invoke("sequence")
            invoke("Split")
            wait("Status", "已向下拆分")
            shot("split")

            def tab(key):
                return w.find_one(name="Dock tab " + key, visible=True).info["bounds"]

            sx, sy, sw, sh = tab("sequence")
            tx, ty, tw, th = tab("records")
            assert sy > ty + th
            x = sx + sw / 2
            y = sy + sh / 2
            for msg, px, py in [
                (win32con.WM_MOUSEMOVE, x, y),
                (win32con.WM_LBUTTONDOWN, x, y),
                (win32con.WM_MOUSEMOVE, x + 20, y),
                (win32con.WM_MOUSEMOVE, tx + tw - 2, ty + th / 2),
                (win32con.WM_LBUTTONUP, tx + tw - 2, ty + th / 2),
            ]:
                win32gui.PostMessage(
                    hwnd,
                    msg,
                    int(msg != win32con.WM_LBUTTONUP),
                    round(px * scale) | (round(py * scale) << 16),
                )
                time.sleep(0.2)
                if msg == win32con.WM_MOUSEMOVE and py == ty + th / 2:
                    shot("drop")
            shot("merged")
            assert tab("sequence")[1] == tab("bench")[1]
            wait("Load", "1.5 A")
            invoke("MoreLoad")
            w.manage("window_close")
            wait("Question", "退出")
            invoke("Cancel")
            wait("Load", "2.0 A")
            w.manage("window_close")
            wait("Question", "退出")
            item("Discard").invoke()
        if restart:
            w.manage("window_close")
        client.close()
        client = None
        assert p.wait(10) == 0
        assert json.loads((root / "sequence.json").read_bytes())["load_mA"] == 1500
        assert (root / "workspace.json").is_file()
        print(
            "dark" if dark else "light",
            "restore" if restart else "edit, debug, run, stop and exit",
            "passed",
            flush=True,
        )
    except Exception:
        if client and p.poll() is None:
            shot("failure")
        raise
    finally:
        if client:
            client.close()
        if p.poll() is None:
            p.terminate()
            p.wait(10)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("tools", type=Path)
    parser.add_argument("output", type=Path)
    a = parser.parse_args()
    run_dir = a.output.resolve() / f"run-{time.time_ns()}"
    print(run_dir, flush=True)
    for theme in ("light", "dark"):
        for restart in (False, True):
            exercise(
                a.exe.resolve(),
                a.tools.resolve(),
                run_dir / theme,
                theme == "dark",
                restart,
            )

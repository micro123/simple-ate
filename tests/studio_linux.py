"""Exercise the installed SDK on a private X11 display; capture only ATE frames."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

from native_gui_automation import Client
from PIL import Image


def exercise(args, env, out, dark, restart):
    out.mkdir(parents=True, exist_ok=True)
    project = out / "测试工程"
    endpoint = f"ate{os.getpid():x}{time.time_ns() % 1000000:x}"
    command = [str(args.exe), "--project", str(project), "--automation", endpoint]
    if dark:
        command.append("--dark")
    with (out / "studio.log").open("ab") as log:
        process = subprocess.Popen(command, env=env, stdout=log, stderr=log)
    client = None
    try:
        deadline = time.monotonic() + 20
        while client is None:
            assert process.poll() is None, f"Studio exited: {process.returncode}"
            try:
                client = Client.connect(endpoint, devtools=args.devtools)
            except (RuntimeError, ConnectionError, OSError):
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.1)
        (window,) = client.windows()

        def item(identity):
            return window.find_one(automation_id=identity)

        def invoke(identity):
            item(identity).invoke()
            window.layout_stable()

        def wait(identity, value):
            window.locator(automation_id=identity).wait(
                lambda n: value in n["value"] and n["visible"], timeout=15
            )

        def capture(name):
            window.layout_stable()
            meta, pixels = window.capture()
            Image.frombytes("RGBA", (meta["width"], meta["height"]), pixels).save(
                out / f"{name}.png"
            )
            (out / f"{name}.json").write_text(
                json.dumps(window.snapshot(), ensure_ascii=False, indent=2)
            )

        def verify_split():
            sequence = window.find_one(name="Dock tab sequence", visible=True).info[
                "bounds"
            ]
            records = window.find_one(name="Dock tab records", visible=True).info[
                "bounds"
            ]
            assert sequence[1] > records[1] + records[3], (sequence, records)

        if restart:
            wait("Status", "已恢复")
            verify_split()
            item("Load").scroll_into_view()
            wait("Load", "1.5 A")
            invoke("bench")
            item("ModeB").scroll_into_view()
            wait("ModeB", "读取超时")
            invoke("records")
            wait("History", "超时")
            capture("reopened")
            window.manage("window_close")
        else:
            capture("flow")
            xid = subprocess.check_output(
                [
                    "xdotool",
                    "search",
                    "--pid",
                    str(process.pid),
                    "--name",
                    "Simple ATE Studio",
                ],
                env=env,
                text=True,
                timeout=5,
            ).splitlines()[0]
            subprocess.run(
                ["xdotool", "windowsize", "--sync", xid, "940", "620"],
                env=env,
                check=True,
                timeout=5,
            )
            capture("narrow")
            subprocess.run(
                ["xdotool", "windowsize", "--sync", xid, "1180", "780"],
                env=env,
                check=True,
                timeout=5,
            )
            invoke("Run")
            wait("History", "11.80 V")
            wait("History", "11.30 V")
            capture("normal-and-fail")
            invoke("sequence")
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
            capture("prompt")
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
            capture("bench")
            item("B2").focus()
            item("B2").key(83, 2)
            wait("Status", "台架已保存")
            invoke("Run")
            wait("History", "超时")
            wait("History", "11.85 V")
            wait("History", "完成 1/2")
            capture("results")
            invoke("Debug")
            wait("Status", "带载测量前")
            wait("Status", "已暂停")
            capture("paused")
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
            verify_split()
            capture("split")
            item("MoreLoad").scroll_into_view()
            window.layout_stable()
            invoke("MoreLoad")
            window.manage("window_close")
            wait("Question", "退出")
            invoke("Cancel")
            wait("Load", "2.0 A")
            window.manage("window_close")
            wait("Question", "退出")
            item("Discard").invoke()
        client.close()
        client = None
        assert process.wait(timeout=10) == 0
        assert json.loads((project / "sequence.json").read_text())["load_mA"] == 1500
        assert (project / "workspace.json").is_file()
        print(
            "dark" if dark else "light",
            "restore" if restart else "edit/run/debug/stop",
            "PASS",
            flush=True,
        )
    finally:
        if client:
            client.close()
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=10)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("devtools", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.exe, args.devtools = args.exe.resolve(), args.devtools.resolve()
    output = args.output.resolve() / f"run-{time.time_ns()}"
    output.mkdir(parents=True)
    env = dict(os.environ)
    for key in (
        "DISPLAY",
        "WAYLAND_DISPLAY",
        "WAYLAND_SOCKET",
        "SWAYSOCK",
        "I3SOCK",
        "NIRI_SOCKET",
        "DBUS_SESSION_BUS_ADDRESS",
    ):
        env.pop(key, None)
    with tempfile.TemporaryDirectory(prefix="at-") as private:
        runtime = Path(private)
        for name in ("CONFIG", "CACHE", "STATE", "DATA"):
            directory = runtime / name.lower()
            directory.mkdir()
            env[f"XDG_{name}_HOME"] = str(directory)
        env.update(
            XDG_RUNTIME_DIR=private,
            LIBSIMPLE_PLATFORM_BACKEND="x11",
            XDG_SESSION_TYPE="x11",
            LC_ALL="C.UTF-8",
        )
        with (output / "display.log").open("w") as log, (runtime / "display").open(
            "w+"
        ) as number:
            display = subprocess.Popen(
                [
                    "Xvfb",
                    "-displayfd",
                    str(number.fileno()),
                    "-screen",
                    "0",
                    "1440x1000x24",
                    "-nolisten",
                    "tcp",
                ],
                pass_fds=(number.fileno(),),
                stdout=log,
                stderr=log,
            )
            try:
                deadline = time.monotonic() + 10
                while not (runtime / "display").read_text().strip():
                    assert display.poll() is None
                    if time.monotonic() >= deadline:
                        raise TimeoutError("Private X11 display did not start")
                    time.sleep(0.05)
                env["DISPLAY"] = ":" + (runtime / "display").read_text().strip()
                # Devtools inherits this isolated session too.
                os.environ.clear()
                os.environ.update(env)
                for theme in ("light", "dark"):
                    for restart in (False, True):
                        exercise(args, env, output / theme, theme == "dark", restart)
                (output / "result.json").write_text(
                    json.dumps(
                        {
                            "passed": True,
                            "platform": "Linux X11 private Xvfb",
                            "themes": ["light", "dark"],
                        },
                        indent=2,
                    )
                )
                print(output, flush=True)
            finally:
                display.terminate()
                display.wait(timeout=5)


if __name__ == "__main__":
    main()

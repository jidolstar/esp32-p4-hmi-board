"""Shared Windows batch menus for selectable profiles."""

from __future__ import annotations

import argparse
import re
import sys
from collections.abc import Callable, Sequence


BOARD_7 = "jc1060p470c"
BOARD_10 = "jc8012p4a1"
BOARDS = (("7-inch JC1060P470C", BOARD_7), ("10.1-inch JC8012P4A1", BOARD_10))
WINDOWS_DISPLAYS = (("7-inch JC1060P470C (1024x600)", BOARD_7),
                    ("10.1-inch JC8012P4A1 (1280x800)", BOARD_10))


def com_port(value: str) -> str:
    if not re.fullmatch(r"COM[0-9]+", value, re.IGNORECASE):
        raise argparse.ArgumentTypeError("enter a COM port such as COM13")
    return value.upper()


def configure_launcher(parser: argparse.ArgumentParser, profile: str, label: str) -> None:
    parser.set_defaults(launcher_profile=profile, launcher_label=label)
    actions = parser.add_subparsers(dest="action", required=True)
    for action in ("build", "prepare"):
        entry = actions.add_parser(action, help=f"{action} Windows and HMI targets")
        entry.add_argument("--host", choices=("windows", "hmi", "all"))
        entry.add_argument("--board", choices=(BOARD_7, BOARD_10, "all"),
                           help="select an HMI board or both HMI boards")
    run = actions.add_parser("run", help="run the Windows simulator or the HMI app")
    run.add_argument("--host", choices=("windows", "hmi"), required=True)
    run.add_argument("--board", choices=(BOARD_7, BOARD_10))
    run.add_argument("--port", type=com_port, help="serial port connected to the HMI")
    fonts = actions.add_parser("fonts", help=f"generate the {label} fonts")
    fonts.add_argument("--check", action="store_true", help="verify the generated fonts")


def read_selection(prompt: str) -> str:
    try:
        return input(prompt).strip()
    except (EOFError, KeyboardInterrupt):
        print()
        return ""


def choose(label: str, options: Sequence[tuple[str, str]]) -> str | None:
    print(label)
    for number, (description, _) in enumerate(options, 1):
        print(f"  {number}. {description}")
    print("  Q. Quit")
    while True:
        answer = read_selection("Select an option: ").upper()
        if answer in ("", "Q"):
            return None
        for number, (_, value) in enumerate(options, 1):
            if answer == str(number):
                return value
        print("Enter a number from the menu or Q to quit.")


def available_ports() -> list[str]:
    if sys.platform != "win32":
        return []
    import winreg

    try:
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DEVICEMAP\SERIALCOMM") as key:
            return sorted({winreg.EnumValue(key, index)[1]
                           for index in range(winreg.QueryInfoKey(key)[1])})
    except OSError:
        return []


def prompt_port() -> str | None:
    ports = available_ports()
    print(f"Available COM ports: {', '.join(ports) if ports else '(none detected)'}")
    while True:
        value = read_selection("Enter the board's COM port, or press Enter to quit: ")
        if not value:
            return None
        try:
            return com_port(value)
        except argparse.ArgumentTypeError as error:
            print(error)


def print_example(filename: str, options: list[str], project_commands: Sequence[list[str]]) -> None:
    print("\nNext time, run from the repository root to skip the menu:")
    print(f"  .\\{filename} {' '.join(options)}")
    if len(project_commands) == 1:
        print("Or run the equivalent project command:")
    else:
        print("Or run these equivalent project commands in order:")
    for project_command in project_commands:
        print(f"  .\\tools\\project.bat {' '.join(project_command)}")
    print(flush=True)


def build_or_prepare(args: argparse.Namespace, project: Callable[[list[str]], int]) -> int:
    host, board = args.host, args.board
    profile = ["--profile", args.launcher_profile]
    if board and host and host != "hmi":
        print("error: --board is only accepted with --host hmi", file=sys.stderr)
        return 2
    interactive = not board and host in (None, "hmi")
    if not host and not board:
        target = choose(f"{args.launcher_label} {args.action}", (
            ("Windows", "windows"), *BOARDS, ("Windows and both HMI boards", "all"),
        ))
        if target is None:
            return 0
        if target in ("windows", "all"):
            host = target
        else:
            host, board = "hmi", target
    elif host == "hmi" and not board:
        board = choose(f"{args.launcher_label} HMI {args.action}", (*BOARDS, ("Both HMI boards", "all")))
        if board is None:
            return 0
    host = host or "hmi"
    options = ["--host", host]
    if board:
        options += ["--board", board]
    commands = []
    if host in ("windows", "all"):
        commands.append([args.action, "--host", "windows", *profile])
    if host in ("hmi", "all"):
        boards = (BOARD_7, BOARD_10) if host == "all" or board == "all" else (board,)
        commands.extend([args.action, "--host", "hmi", *profile, "--board", item] for item in boards)
    if interactive:
        print_example(f"{args.command}_{args.action}.bat", options, commands)

    for command in commands:
        result = project(command)
        if result:
            return result
        if args.action == "build" and command[2] == "hmi":
            print(f"Firmware: .pio/build/hmi/hmi-{command[-1]}-{args.launcher_profile}/firmware.bin")
    return 0


def launch_profile(args: argparse.Namespace, project: Callable[[list[str]], int]) -> int:
    if args.action in ("build", "prepare"):
        return build_or_prepare(args, project)
    if args.host == "windows" and args.port:
        print("error: --port is only accepted when running on HMI", file=sys.stderr)
        return 2

    targets = WINDOWS_DISPLAYS if args.host == "windows" else BOARDS
    board = args.board or choose(f"{args.launcher_label} run on {args.host}", targets)
    if board is None:
        return 0
    options = ["--board", board]
    if args.host == "hmi":
        print(f"Board: {board}")
        port = args.port or prompt_port()
        if port is None:
            return 0
        options += ["--port", port]
    project_command = ["run", "--host", args.host, "--profile", args.launcher_profile, *options]
    if not args.board or (args.host == "hmi" and not args.port):
        print_example(f"{args.command}_run_{args.host}.bat", options, [project_command])
    return project(project_command)


# Keep the entry point used by the existing Samples launcher diagnostics.
launch_samples = launch_profile

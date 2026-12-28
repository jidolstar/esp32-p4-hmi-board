#!/usr/bin/env python3
"""HMI starter profile CLI."""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

from hmi_project.commands import (
    build_profile,
    check_isolation,
    check_profile,
    doctor,
    list_profiles,
    prepare,
    run_windows_profile,
    upload_profile,
)
from hmi_project.release import SERVERS, run_release
from hmi_project.generate import GenerationError
from hmi_project.manifest import ManifestError, load_registry
from hmi_project.samples_launcher import configure_launcher, launch_profile
from hmi_project.windows_tools import WindowsToolError


def repository_root() -> Path:
    return Path(__file__).resolve().parent.parent


def make_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Validate and inspect HMI build profiles.")
    subparsers = parser.add_subparsers(dest="command", required=True)
    subparsers.add_parser("list", help="validate and list registered profiles")
    configure_launcher(subparsers.add_parser("samples", help="open the sample-suite launch menus"),
                       "sample-suite", "Sample-suite")
    configure_launcher(subparsers.add_parser("go", help="open the GO launch menus"), "go", "GO")

    doctor_parser = subparsers.add_parser(
        "doctor", help="run read-only manifest and host tool checks"
    )
    doctor_parser.add_argument("--host", required=True, choices=("windows", "hmi"))
    doctor_parser.add_argument("--profile", required=True)

    prepare_parser = subparsers.add_parser(
        "prepare", help="generate deterministic build inputs for one host/profile"
    )
    prepare_parser.add_argument("--host", required=True, choices=("windows", "hmi"))
    prepare_parser.add_argument("--profile", required=True)
    prepare_parser.add_argument("--board", help="select HMI board ID")

    check_parser = subparsers.add_parser("check", help="validate generated inputs")
    check_parser.add_argument("--scope", choices=("isolation",))
    check_parser.add_argument("--host", choices=("windows", "hmi"))
    check_parser.add_argument("--profile")

    build_parser = subparsers.add_parser(
        "build", help="prepare and build one host/profile"
    )
    build_parser.add_argument("--host", required=True, choices=("windows", "hmi"))
    build_parser.add_argument("--profile", required=True)
    build_parser.add_argument("--board", help="select HMI board ID")
    build_parser.add_argument("--version", help="override the product version of a versioned profile")
    release_parser = subparsers.add_parser("go-release", help="connect to GO admin, build both HMI images and optionally publish")
    mode = release_parser.add_mutually_exclusive_group()
    mode.add_argument("--version", help="build locally only with this explicit version")
    mode.add_argument("--local", action="store_true", help="build locally with the profile version")
    release_parser.add_argument("--package", type=Path, help="upload a previously built GO package directory without rebuilding")
    mode.add_argument("--server", choices=SERVERS, help="interactive release server (default: production)")

    run_parser = subparsers.add_parser("run", help="build and run a Windows or HMI profile")
    run_parser.add_argument("--host", required=True, choices=("windows", "hmi"))
    run_parser.add_argument("--profile", required=True)
    run_parser.add_argument("--board", choices=("jc1060p470c", "jc8012p4a1"),
                            help="Windows display or HMI board (default: jc8012p4a1)")
    run_parser.add_argument("--port", help="serial port required when running on HMI")
    return parser


def main(argv: list[str] | None = None) -> int:
    args = make_parser().parse_args(argv)
    try:
        if hasattr(args, "launcher_profile"):
            if args.action == "fonts":
                root = repository_root()
                command = [str(root / f"{args.command}_generate_fonts.bat")]
                if args.check:
                    command.append("--check")
                return subprocess.run(command, cwd=root, check=False).returncode
            return launch_profile(args, main)
        root = repository_root()
        registry = load_registry(root)
        if args.command in ("prepare", "build") and args.host == "windows" and args.board is not None:
            make_parser().error("use 'run --host windows --board' to select a Windows display")
        if args.command == "list":
            return list_profiles(registry)
        if args.command == "doctor":
            return doctor(root, registry.get(args.profile), args.host)
        if args.command == "prepare":
            return prepare(root, registry, args.host, args.profile, args.board)
        if args.command == "check":
            if args.scope == "isolation" and args.host is None and args.profile is None:
                return check_isolation(root, registry)
            if args.scope is None and args.host is not None and args.profile is not None:
                return check_profile(root, registry, args.host, args.profile)
            make_parser().error(
                "check requires either --scope isolation or both --host and --profile"
            )
        if args.command == "build":
            return build_profile(root, registry, args.host, args.profile, board_id=args.board,
                                 version_override=args.version)
        if args.command == "go-release":
            if args.package is not None and (args.local or args.version is not None):
                make_parser().error("--package cannot be combined with --local or --version")
            return run_release(root, registry, args)
        if args.command == "run":
            if args.host == "hmi":
                if not args.port:
                    make_parser().error("run --host hmi requires --port")
                return upload_profile(root, registry, args.profile, args.port, args.board)
            if args.port is not None:
                make_parser().error("--port is only accepted with run --host hmi")
            return run_windows_profile(root, registry, args.profile, args.board)
    except (ManifestError, GenerationError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    except WindowsToolError as error:
        print(f"error: {error}", file=sys.stderr)
        return 3
    raise AssertionError(f"unhandled command: {args.command}")


if __name__ == "__main__":
    raise SystemExit(main())

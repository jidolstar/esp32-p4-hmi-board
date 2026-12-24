"""Read-only P1 command implementations."""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
import uuid
from pathlib import Path

from .generate import (
    GenerationError, check_generated_isolation, platformio_environment_name, prepare_profile,
    profile_release_version, release_identity,
)
from .manifest import ManifestError, Profile, ProfileRegistry
from .windows_tools import (
    compiler_available,
    platformio_environment,
    uses_bundled_gcc,
    windows_environment,
)


def list_profiles(registry: ProfileRegistry) -> int:
    print("ID           KIND         HOSTS        DEFAULT  DESCRIPTION")
    for profile in registry.profiles:
        hosts = ",".join(profile.enabled_hosts)
        marker = "yes" if profile.id == registry.default_profile else "-"
        print(
            f"{profile.id:<12} {profile.kind:<12} {hosts:<12} "
            f"{marker:<8} {profile.description}"
        )
    return 0


def _platformio_command() -> str | None:
    for command in ("pio", "platformio"):
        found = shutil.which(command)
        if found:
            return found
    user_profile = Path.home()
    for name in ("pio.exe", "platformio.exe", "pio", "platformio"):
        candidate = user_profile / ".platformio" / "penv" / "Scripts" / name
        if candidate.is_file():
            return str(candidate)
    return None


def _run(
    command: list[str],
    *,
    working_directory: Path,
    environment: dict[str, str] | None = None,
) -> int:
    if environment is not None:
        # CreateProcess searches the parent PATH, even when env supplies a new one.
        executable = shutil.which(command[0], path=environment.get("PATH", ""))
        if executable is None:
            print(
                f"error: {command[0]} is unavailable. Run the Windows launcher to prepare build tools.",
                file=sys.stderr,
            )
            return 3
        command = [executable, *command[1:]]
    try:
        completed = subprocess.run(command, cwd=working_directory, env=environment, check=False)
    except OSError as error:
        if environment is None:
            raise
        if getattr(error, "winerror", None) == 4551:
            print(f"error: Windows App Control blocked {command[0]} (WinError 4551).", file=sys.stderr)
        else:
            print(f"error: Could not start {command[0]}: {error}", file=sys.stderr)
        return 4
    return completed.returncode


def doctor(repository_root: Path, profile: Profile, host: str) -> int:
    if host not in profile.enabled_hosts:
        raise ManifestError(
            "unsupported-profile-host",
            f"{profile.manifest_path}.hosts.{host}",
            f"profile '{profile.id}' does not enable host '{host}'",
        )

    checks: list[tuple[str, bool, str]] = [
        ("Python 3.11+", sys.version_info >= (3, 11), f"{sys.version_info.major}.{sys.version_info.minor}"),
        ("profile manifest", True, profile.manifest_path.name),
    ]
    if host == "windows":
        environment = windows_environment(repository_root)
        path = environment.get("PATH", "")
        checks.extend(
            [
                ("CMake", shutil.which("cmake", path=path) is not None, "command"),
                ("CTest", shutil.which("ctest", path=path) is not None, "command"),
                ("Ninja", shutil.which("ninja", path=path) is not None, "command"),
                ("Git", shutil.which("git", path=path) is not None, "command"),
                ("C/C++ compiler", compiler_available(environment), "CC/CXX or toolchain on PATH"),
            ]
        )
    elif host == "hmi":
        path = platformio_environment(repository_root).get("PATH", "")
        checks.extend(
            [
                ("PlatformIO", _platformio_command() is not None, "command"),
                ("Git", shutil.which("git", path=path) is not None, "PATH or project cache"),
            ]
        )

    print(f"Doctor: profile={profile.id} host={host}")
    failed = False
    for name, passed, detail in checks:
        status = "ok" if passed else "missing"
        print(f"  [{status}] {name}: {detail}")
        failed = failed or not passed
    if failed:
        print("Result: failed (install or expose the missing tool, then run doctor again)")
        return 3
    print("Result: ready")
    return 0


def prepare(
    repository_root: Path,
    registry: ProfileRegistry,
    host: str,
    profile_id: str,
    board_id: str | None = None,
) -> int:
    target = prepare_profile(repository_root, registry, host, profile_id, board_id=board_id)
    relative_target = target.relative_to(repository_root).as_posix()
    print(f"Prepared: {host}/{profile_id}")
    print(f"Output: {relative_target}")
    return 0


def check_isolation(repository_root: Path, registry: ProfileRegistry) -> int:
    checked = check_generated_isolation(repository_root, registry)
    print("Isolation: ready")
    if checked:
        print(f"Checked: {', '.join(checked)}")
    else:
        print("Checked: no generated profile inputs")
    return 0


def build_profile(
    repository_root: Path,
    registry: ProfileRegistry,
    host: str,
    profile_id: str,
    *,
    board_id: str | None = None,
    download_windows_tools: bool = False,
    version_override: str | None = None,
) -> int:
    profile = registry.get(profile_id)
    if host not in profile.enabled_hosts:
        raise ManifestError(
            "unsupported-profile-host",
            f"{profile.manifest_path}.hosts.{host}",
            f"profile '{profile.id}' does not enable host '{host}'",
        )
    generated = prepare_profile(repository_root, registry, host, profile_id, board_id=board_id,
                                version_override=version_override)

    if host == "windows":
        environment = windows_environment(repository_root, download=download_windows_tools)
        build_directory = repository_root / "build" / f"windows-{profile.id}"
        configure_command = [
            "cmake",
            "-S",
            str(repository_root),
            "-B",
            str(build_directory),
            "-G",
            "Ninja",
            "-DBUILD_TESTING=ON",
            f"-DHMI_GENERATED_DIR={generated}",
        ]
        if uses_bundled_gcc(repository_root, environment):
            # SDL auto-detects WinLibs' optional ccache, which can fail on Windows.
            configure_command.append("-DSDL_CCACHE=OFF")
        if _run(configure_command, working_directory=repository_root, environment=environment) != 0:
            return 4
        return _run(
            ["cmake", "--build", str(build_directory)],
            working_directory=repository_root,
            environment=environment,
        )

    return _run_hmi_profile(repository_root, profile.id, profile.select_hmi_board(board_id))


def build_go_release(repository_root: Path, registry: ProfileRegistry, requested_version: str | None) -> int:
    profile = registry.get("go")
    version = profile_release_version(profile, requested_version)
    if version is None or tuple(map(int, version.split("."))) < (1, 0, 0):
        raise GenerationError("invalid-go-release-version", "GO releases start at 1.0.0")
    release_root = repository_root / "build" / "go-releases"
    release_root.mkdir(parents=True, exist_ok=True)
    target = release_root / f"go-{version}-{uuid.uuid4().hex[:8]}"
    artifacts = []
    with tempfile.TemporaryDirectory(prefix=".go-release-", dir=release_root) as temporary:
        package = Path(temporary) / target.name
        package.mkdir()
        for board in profile.hmi_boards:
            print(f".\\tools\\project.bat build --host hmi --profile go --board {board} --version {version}", flush=True)
            result = build_profile(repository_root, registry, "hmi", profile.id, board_id=board,
                                   version_override=version)
            if result != 0:
                return result
            binary = repository_root / ".pio" / "build" / "hmi" / platformio_environment_name(board, profile.id) / "firmware.bin"
            image = binary.read_bytes()
            marker = release_identity(profile.id, version, board).encode("ascii")
            if not image or image[0] != 0xE9 or len(image) > 6_553_600 or marker not in image:
                raise GenerationError("invalid-release-image", f"unexpected ESP32-P4 app image for {board}")
            filename = f"go-{board}-{version}.bin"
            (package / filename).write_bytes(image)
            artifacts.append({"board": board, "file": filename, "size": len(image),
                              "sha256": hashlib.sha256(image).hexdigest()})
        (package / "release.json").write_text(
            json.dumps({"profile": profile.id, "version": version, "artifacts": artifacts}, indent=2) + "\n",
            encoding="utf-8",
        )
        package.rename(target)
    print(f"Release {version}: {target.relative_to(repository_root)}")
    for artifact in artifacts:
        print(f"  {artifact['file']}")
    print("Admin: https://ewave-go-admin.appabest.com/hmi-firmware")
    print(f"Select both apps in Release registration and use product version {version}.")
    return 0


def upload_profile(
    repository_root: Path, registry: ProfileRegistry, profile_id: str, port: str,
    board_id: str | None = None,
) -> int:
    board_id = registry.get(profile_id).select_hmi_board(board_id)
    prepare_profile(repository_root, registry, "hmi", profile_id, board_id=board_id)
    return _run_hmi_profile(
        repository_root, profile_id, board_id, "-t", "upload", "--upload-port", port
    )


def _run_hmi_profile(
    repository_root: Path, profile_id: str, board_id: str, *arguments: str
) -> int:
    platformio = _platformio_command()
    if platformio is None:
        print("error: PlatformIO command is not available", file=sys.stderr)
        return 3
    environment = platformio_environment(repository_root, download=True)
    return _run(
        [
            platformio,
            "run",
            "-d",
            str(repository_root),
            "-e",
            platformio_environment_name(board_id, profile_id),
            *arguments,
        ],
        working_directory=repository_root,
        environment=environment,
    )


def check_profile(
    repository_root: Path,
    registry: ProfileRegistry,
    host: str,
    profile_id: str,
) -> int:
    profile = registry.get(profile_id)
    if host != "windows":
        raise ManifestError(
            "unsupported-check-host",
            "--host",
            "profile test execution is currently available only for windows",
        )
    build_directory = repository_root / "build" / f"windows-{profile.id}"
    if not (build_directory / "CTestTestfile.cmake").is_file():
        build_result = build_profile(repository_root, registry, host, profile_id)
        if build_result != 0:
            return build_result
    tests = profile.data["verification"]["tests"]
    if not tests:
        print(f"Check: profile={profile.id} host={host} (no tests declared)")
        return 0
    expression = "^(" + "|".join(tests) + ")$"
    return _run(
        [
            "ctest",
            "--test-dir",
            str(build_directory),
            "--tests-regex",
            expression,
            "--output-on-failure",
        ],
        working_directory=repository_root,
        environment=windows_environment(repository_root),
    )


def run_windows_profile(
    repository_root: Path,
    registry: ProfileRegistry,
    profile_id: str,
    board_id: str | None = None,
) -> int:
    build_result = build_profile(
        repository_root, registry, "windows", profile_id, download_windows_tools=True
    )
    if build_result != 0:
        return build_result
    executable_id = profile_id.replace("-", "_")
    executable = (
        repository_root
        / "build"
        / f"windows-{profile_id}"
        / "hosts"
        / "windows"
        / f"hmi_{executable_id}_windows.exe"
    )
    if not executable.is_file():
        print(f"error: Windows executable is missing: {executable.name}", file=sys.stderr)
        return 4
    command = [str(executable)]
    if board_id is not None:
        command.extend(("--board", board_id))
    return _run(
        command,
        working_directory=repository_root,
        environment=windows_environment(repository_root),
    )

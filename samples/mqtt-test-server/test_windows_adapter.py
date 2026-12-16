import argparse
import os
from pathlib import Path
from queue import Empty, Queue
import subprocess
from threading import Thread


def main():
    folder = Path(__file__).resolve().parent
    root = folder.parents[1]
    parser = argparse.ArgumentParser(description="Test the Windows C++ MQTT adapter against a broker")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", default=os.getenv("MQTT_HOST_PORT", "18883"))
    parser.add_argument("--device", default=os.getenv("MQTT_DEVICE_ID", "device-01"))
    parser.add_argument("--external", action="store_true", help="Use a running broker without restarting it")
    parser.add_argument("--exe", type=Path, default=root / "build" / "windows-sample-suite"
                        / "selected-profile-tests" / "hmi_windows_mqtt_broker_test.exe")
    args = parser.parse_args()
    if not args.exe.is_file():
        parser.error("Build the Windows sample-suite profile first, or supply --exe")

    environment = os.environ.copy()
    cache = next((parent / "CMakeCache.txt" for parent in args.exe.resolve().parents
                  if (parent / "CMakeCache.txt").is_file()), None)
    if cache:
        for line in cache.read_text(encoding="utf-8").splitlines():
            if line.startswith("CMAKE_CXX_COMPILER:FILEPATH="):
                # MinGW runtime DLLs must come from the compiler that built the test.
                binaries = Path(line.split("=", 1)[1]).parent
                environment["PATH"] = str(binaries) + os.pathsep + environment.get("PATH", "")
                break

    def compose(*command):
        subprocess.run(["docker", "compose", "-f", str(folder / "docker-compose.yml"), *command],
                       check=True, timeout=120)

    if args.external:
        subprocess.run([str(args.exe.resolve()), args.host, args.port, args.device, "--exchange"],
                       env=environment, check=True, timeout=60)
        return

    compose("up", "--detach", "--build", "--wait", "--wait-timeout", "90", "broker", "device")
    process = subprocess.Popen([str(args.exe.resolve()), args.host, args.port, args.device, "--restart"],
                               env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    output = Queue()

    def forward_output():
        for line in process.stdout:
            print(line, end="", flush=True)
            output.put(line)
        output.put(None)

    def wait_for(marker):
        try:
            while (line := output.get(timeout=25)) is not None:
                if line.startswith(marker):
                    return
        except Empty:
            pass
        raise RuntimeError(f"C++ test did not report: {marker}")

    reader = Thread(target=forward_output, daemon=True)
    reader.start()
    broker_stopped = False
    try:
        wait_for("PASS C++ subscribe/publish")
        compose("stop", "broker")
        broker_stopped = True
        wait_for("PASS C++ detected disconnect")
        compose("up", "--detach", "--wait", "--wait-timeout", "30", "--no-deps", "broker")
        broker_stopped = False
        wait_for("PASS same C++ client reconnected")
        if process.wait(timeout=5) != 0:
            raise RuntimeError("C++ MQTT test failed")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=5)
        reader.join(timeout=5)
        process.stdout.close()
        if broker_stopped:
            compose("up", "--detach", "--wait", "--wait-timeout", "30", "--no-deps", "broker")


if __name__ == "__main__":
    main()

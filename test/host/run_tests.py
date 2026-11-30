#!/usr/bin/env python3
"""Build/run all Field Node host tests; artifacts stay in a temporary directory."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="smart-drop-field-tests-") as temporary:
    for source in sorted((root / "test/host").glob("*_test.cpp")):
        executable = Path(temporary) / source.stem
        command = ["g++", "-std=c++11", "-Wall", "-Wextra", "-Werror",
                   "-I" + str(root / "include"), str(source), "-o", str(executable)]
        if source.stem == "charging_monitor_test":
            command += ["-DSMART_DROP_HOST_TEST", "-DSMART_DROP_CHARGING_TEST_BUILD"]
        subprocess.run(command, check=True)
        subprocess.run([str(executable)], check=True)
    # A host TEST source must fail closed in normal builds and device builds,
    # even when somebody supplies the host-test defines to an Arduino build.
    probe = Path(temporary) / "guard.cpp"
    probe.write_text('#include "chargingTestSource.h"\nint main() {}\n')
    for flags in ([], ["-DSMART_DROP_HOST_TEST"],
                  ["-DSMART_DROP_HOST_TEST", "-DSMART_DROP_CHARGING_TEST_BUILD", "-DARDUINO=1"]):
        result = subprocess.run(["g++", "-std=c++11", "-I" + str(root / "include"),
                                 *flags, "-fsyntax-only", str(probe)], capture_output=True, text=True)
        assert result.returncode != 0 and "#error" in result.stderr, result.stderr
    # No TEST injection entry point exists in an ordinary production translation unit.
    probe.write_text('#include "chargingMonitor.h"\nint main() { charging::Monitor m; m.inject({}, 0); }\n')
    result = subprocess.run(["g++", "-std=c++11", "-I" + str(root / "include"),
                             "-fsyntax-only", str(probe)], capture_output=True, text=True)
    assert result.returncode != 0 and "inject" in result.stderr, result.stderr
print("All Field Node host tests and TEST isolation checks passed")

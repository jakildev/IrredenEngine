import os
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
RUN_DESCRIPTOR = REPO_ROOT / "cmake" / "run_args_descriptor.cmake"
IR_FUNCTIONS = REPO_ROOT / "cmake" / "ir_functions.cmake"
# Read by scripts/lint_creation_manifests.py --build-dir.
DESCRIPTOR_TARGETS_NAME = "irargs_descriptor_targets.txt"

DESCRIPTOR = (
    '{"format":"irargs","version":1,"description":"semi;colon",'
    '"options":[],"positionals":[]}'
)

STUB_SOURCE = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

static void record(const char *event, const char *identifier) {
    const char *path = getenv("IR_STUB_LOG");
    if (path == NULL) {
        return;
    }
    FILE *file = fopen(path, "a");
    if (file == NULL) {
        exit(9);
    }
    fprintf(file, "%s %s\n", event, identifier);
    fclose(file);
}

int main(void) {
    const char *mode = getenv("IR_STUB_MODE");
    const char *identifier = getenv("IR_STUB_ID");
    if (mode == NULL) {
        return 8;
    }
    if (identifier != NULL) {
        record("enter", identifier);
#ifdef _WIN32
        Sleep(250);
#else
        usleep(250000);
#endif
        record("exit", identifier);
    }
    if (strcmp(mode, "valid") == 0) {
        puts("Starting creation");
        puts("{\"format\":\"irargs\",\"version\":1,\"description\":\"semi;colon\",\"options\":[],\"positionals\":[]}");
    } else if (strcmp(mode, "invalid") == 0) {
        puts("not a descriptor");
    } else if (strcmp(mode, "logs") == 0) {
        puts("log line only");
    } else if (strcmp(mode, "fail") == 0) {
        return 7;
    }
    return 0;
}
'''


class RunArgsDescriptorTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.fixture_directory = tempfile.TemporaryDirectory()
        fixture = Path(cls.fixture_directory.name)
        (fixture / "stub.c").write_text(STUB_SOURCE)
        (fixture / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.20)\n"
            "project(run_args_descriptor_stub C)\n"
            "add_executable(args_stub stub.c)\n"
        )
        cls.build = fixture / "build"
        subprocess.run(
            ["cmake", "-S", str(fixture), "-B", str(cls.build)],
            check=True,
            capture_output=True,
            text=True,
        )
        subprocess.run(
            ["cmake", "--build", str(cls.build), "--target", "args_stub"],
            check=True,
            capture_output=True,
            text=True,
        )
        cls.stub = cls.build / ("args_stub.exe" if os.name == "nt" else "args_stub")

    @classmethod
    def tearDownClass(cls) -> None:
        cls.fixture_directory.cleanup()

    def setUp(self) -> None:
        temporary_directory = tempfile.TemporaryDirectory()
        self.addCleanup(temporary_directory.cleanup)
        self.root = Path(temporary_directory.name)

    def command(self, output: Path) -> list[str]:
        return [
            "cmake",
            f"-DEXE={self.stub}",
            f"-DOUT={output}",
            "-P",
            str(RUN_DESCRIPTOR),
        ]

    def environment(
        self,
        mode: str,
        *,
        log: Path | None = None,
        identifier: str = "probe",
    ) -> dict[str, str]:
        environment = os.environ.copy()
        environment["IR_STUB_MODE"] = mode
        if log is not None:
            environment["IR_STUB_LOG"] = str(log)
            environment["IR_STUB_ID"] = identifier
        return environment

    def run_descriptor(self, output: Path, mode: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            self.command(output),
            env=self.environment(mode),
            capture_output=True,
            text=True,
        )

    def test_keeps_last_non_empty_line_and_validates_format(self) -> None:
        output = self.root / "valid.irargs.json"
        result = self.run_descriptor(output, "valid")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(output.read_text(), f"{DESCRIPTOR}\n")

    def test_invalid_empty_and_failed_runs_remove_stale_outputs(self) -> None:
        failures = []
        for mode in ("invalid", "logs", "empty", "fail"):
            output = self.root / f"{mode}.irargs.json"
            temporary = Path(f"{output}.tmp")
            output.write_text("stale")
            temporary.write_text("partial")
            result = self.run_descriptor(output, mode)
            if (
                result.returncode != 0
                or "Warning" not in result.stderr
                or output.exists()
                or temporary.exists()
            ):
                failures.append(
                    (mode, result.returncode, result.stderr, output.exists(), temporary.exists())
                )
        self.assertEqual(failures, [])

    def test_same_runtime_directory_steps_do_not_overlap(self) -> None:
        log = self.root / "events.log"
        first = subprocess.Popen(
            self.command(self.root / "first.irargs.json"),
            env=self.environment("valid", log=log, identifier="first"),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        second = subprocess.Popen(
            self.command(self.root / "second.irargs.json"),
            env=self.environment("valid", log=log, identifier="second"),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        first_stdout, first_stderr = first.communicate()
        second_stdout, second_stderr = second.communicate()
        self.assertEqual(first.returncode, 0, first_stdout + first_stderr)
        self.assertEqual(second.returncode, 0, second_stdout + second_stderr)
        events = log.read_text().splitlines()
        self.assertEqual(len(events), 4)
        self.assertEqual(events[0].replace("enter", "exit"), events[1])
        self.assertEqual(events[2].replace("enter", "exit"), events[3])


class ArgsDescriptorTargetListTest(unittest.TestCase):
    def setUp(self) -> None:
        temporary_directory = tempfile.TemporaryDirectory()
        self.addCleanup(temporary_directory.cleanup)
        self.source = Path(temporary_directory.name) / "source"
        self.build = Path(temporary_directory.name) / "build"
        (self.source / "nested").mkdir(parents=True)
        (self.source / "main.c").write_text("int main(void) { return 0; }\n")
        (self.source / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.28)\n"
            "project(args_descriptor_targets C)\n"
            f'include("{IR_FUNCTIONS.as_posix()}")\n'
            "add_subdirectory(nested)\n"
        )

    def configure(self, *described: str) -> None:
        calls = "".join(f"irreden_args_descriptor({name})\n" for name in described)
        (self.source / "nested" / "CMakeLists.txt").write_text(
            "foreach(name IN ITEMS IRZeta IRAlpha IRSilent)\n"
            "    add_executable(${name} ../main.c)\n"
            "endforeach()\n" + calls
        )
        subprocess.run(
            ["cmake", "-S", str(self.source), "-B", str(self.build)],
            check=True,
            capture_output=True,
            text=True,
        )

    def test_configure_lists_each_calling_target_and_drops_a_removed_call(self) -> None:
        self.configure("IRZeta", "IRAlpha")
        recorded = self.build / DESCRIPTOR_TARGETS_NAME
        self.assertEqual(recorded.read_text(), "IRAlpha\nIRZeta\n")

        self.configure("IRAlpha")
        self.assertEqual(recorded.read_text(), "IRAlpha\n")

        self.configure()
        self.assertEqual(recorded.read_text().split(), [])


if __name__ == "__main__":
    unittest.main()

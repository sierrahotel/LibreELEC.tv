#!/usr/bin/env python3
"""Compile real ISA playlist code and optionally demonstrate the original failure."""
import argparse
import pathlib
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=pathlib.Path,
                        help="ISA source with the LibreELEC patch series applied")
    parser.add_argument("--kodi-include", required=True, type=pathlib.Path,
                        help="Kodi SDK include directory containing kodi/tools/StringUtils.h")
    parser.add_argument("--compare-ref", help="Git ref in the ISA checkout before the new fix")
    parser.add_argument("--sanitize", action="store_true", help="Enable AddressSanitizer and UBSan")
    args = parser.parse_args()
    source = args.source.resolve()
    sdk = args.kodi_include.resolve()
    test = pathlib.Path(__file__).with_name("test-period.cpp")
    if not (sdk / "kodi/tools/StringUtils.h").is_file():
        parser.error("--kodi-include must contain kodi/tools/StringUtils.h")

    with tempfile.TemporaryDirectory(prefix="isa-period-regression-") as directory:
        output = pathlib.Path(directory)
        command = ["g++", "-std=c++17", "-DINPUTSTREAM_TEST_BUILD",
                   "-I" + str(source / "src"), "-I" + str(source / "src/common"),
                   "-I" + str(sdk), "-ffunction-sections", "-fdata-sections",
                   "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-ignored-qualifiers",
                   "-Wl,--gc-sections"]
        if args.sanitize:
            command += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g"]

        def build_and_run(period, name):
            binary = output / name
            subprocess.run(command + [str(period),
                           str(source / "src/common/CommonSegAttribs.cpp"),
                           str(source / "src/common/CommonAttribs.cpp"),
                           str(test), "-o", str(binary)], check=True)
            return subprocess.run([str(binary)], text=True, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT)

        if args.compare_ref:
            original = subprocess.run(["git", "-C", str(source), "show",
                                       args.compare_ref + ":src/common/Period.cpp"],
                                      check=True, stdout=subprocess.PIPE).stdout
            baseline = output / "Period-baseline.cpp"
            baseline.write_bytes(original)
            result = build_and_run(baseline, "baseline")
            print("Original code:", flush=True)
            print(result.stdout, end="", flush=True)
            if result.returncode != 1 or "FAIL " not in result.stdout:
                raise SystemExit("Original code must reproduce a regression assertion failure")

        result = build_and_run(source / "src/common/Period.cpp", "patched")
        print("Patched code:", flush=True)
        print(result.stdout, end="", flush=True)
        if result.returncode:
            raise SystemExit(result.returncode)


if __name__ == "__main__":
    main()

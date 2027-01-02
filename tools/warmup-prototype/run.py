#!/usr/bin/env python3
"""Compile the native client and run the paired broker prototype's real tests."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--broker-root", type=Path, required=True)
    p.add_argument("--sanitize", action="store_true")
    p.add_argument("--kodi-source", type=Path,
                   help="compile/test the exact BrokerWarmup.cpp in this Kodi source tree")
    a = p.parse_args()
    root = a.broker_root.resolve()
    if not (root / "prototypes/warmup/test_transport.py").is_file():
        p.error("paired broker prototype not found")
    flags = shlex.split(subprocess.check_output(["pkg-config", "--cflags", "--libs", "libcurl"], text=True))
    with tempfile.TemporaryDirectory(prefix="warmup-native-") as temporary:
        binary = Path(temporary) / "client"
        cmd = ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O1", "-g"]
        if a.sanitize:
            cmd += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        subprocess.run(cmd + [str(Path(__file__).with_name("client.cpp")), "-o", str(binary)] + flags, check=True)
        env = dict(os.environ, WARMUP_NATIVE_CLIENT=str(binary))
        subprocess.run([sys.executable, "-m", "unittest", "-v",
                        "prototypes.warmup.test_policy", "prototypes.warmup.test_transport",
                        "tests.test_warmup_integration"],
                       cwd=root, env=env, check=True)
        extracted = Path(temporary) / "patch-source"
        extracted.mkdir()
        patch = Path(__file__).resolve().parents[2] / "packages/mediacenter/kodi/patches/kodi-900.12-broker-warmup.patch"
        subprocess.run(["git", "apply", "--include=xbmc/filesystem/BrokerWarmup.cpp",
                        "--include=xbmc/filesystem/BrokerWarmup.h", str(patch)], cwd=extracted, check=True)
        integration = patch.with_name("kodi-900.13-provider-warmup.patch")
        if integration.exists():
            subprocess.run(["git", "apply", "--include=xbmc/filesystem/BrokerWarmup.cpp",
                            "--include=xbmc/filesystem/BrokerWarmup.h", str(integration)], cwd=extracted, check=True)
        origins = patch.with_name("kodi-900.14-origin-warmup.patch")
        if origins.exists():
            subprocess.run(["git", "apply", "--include=xbmc/filesystem/BrokerWarmup.cpp",
                            "--include=xbmc/filesystem/BrokerWarmup.h", str(origins)], cwd=extracted, check=True)
        diagnostics = patch.with_name("kodi-900.15-warmup-diagnostics.patch")
        if diagnostics.exists():
            subprocess.run(["git", "apply", "--include=xbmc/filesystem/BrokerWarmup.cpp",
                            "--include=xbmc/filesystem/BrokerWarmup.h", str(diagnostics)], cwd=extracted, check=True)
        replacement = patch.with_name("kodi-900.16-warmup-replacement.patch")
        if replacement.exists():
            subprocess.run(["git", "apply", "--include=xbmc/filesystem/BrokerWarmup.cpp",
                            "--include=xbmc/filesystem/BrokerWarmup.h", str(replacement)], cwd=extracted, check=True)
        helper = extracted / "xbmc/filesystem"
        if a.kodi_source:
            for name in ("BrokerWarmup.cpp", "BrokerWarmup.h"):
                if (helper / name).read_bytes() != (a.kodi_source / "xbmc/filesystem" / name).read_bytes():
                    p.error("Kodi helper differs from committed patch: " + name)
        subprocess.run(cmd + ["-I", str(helper), str(Path(__file__).with_name("integrated-client.cpp")),
                             str(helper / "BrokerWarmup.cpp"), "-o", str(binary)] + flags, check=True)
        subprocess.run([sys.executable, "-m", "unittest", "-v", "tests.test_warmup_integration"],
                       cwd=root, env=dict(env, WARMUP_EXACT_HELPER="1"), check=True)


if __name__ == "__main__":
    main()

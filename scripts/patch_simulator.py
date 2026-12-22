"""Bring the pinned desktop simulator up to date with this firmware."""

Import("env")  # noqa: F821
import os
import subprocess
import sys

PROJECT_DIR = env["PROJECT_DIR"]  # noqa: F821
PATCH_DIR = os.path.join(PROJECT_DIR, "scripts", "simulator_patches")
SIMULATOR_DIR = os.path.join(PROJECT_DIR, ".pio", "libdeps", env["PIOENV"], "simulator")  # noqa: F821


def git_apply(*args):
    return subprocess.run(["git", "apply", *args], cwd=SIMULATOR_DIR, capture_output=True, text=True)


def apply_patch(path):
    if git_apply("--check", "--reverse", path).returncode == 0:
        return
    result = git_apply(path)
    if result.returncode != 0:
        sys.stderr.write("Simulator patch %s does not apply:\n%s\n" % (os.path.basename(path), result.stderr))
        raise SystemExit(1)
    print("Applied simulator patch: %s" % os.path.basename(path))


for name in sorted(os.listdir(PATCH_DIR)):
    if name.endswith(".patch"):
        apply_patch(os.path.join(PATCH_DIR, name))

env.Append(CFLAGS=["-std=gnu17"])  # noqa: F821

if sys.platform.startswith("linux"):
    env.Append(LIBS=["ssl", "crypto"])  # noqa: F821

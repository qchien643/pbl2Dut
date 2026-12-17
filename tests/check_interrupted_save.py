"""Kill the real writer at signalled checkpoints; never edit the project's datasets."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time


EXECUTABLE = str(Path(sys.argv[1]).resolve())
FILES = ("films.txt", "auditoriums.txt", "seats.txt", "screenings.txt", "tickets.txt")


def run(mode, directory, success=True):
    result = subprocess.run([EXECUTABLE, mode, str(directory)], capture_output=True, timeout=20)
    assert (result.returncode == 0) == success, result.stderr.decode(errors="replace")


def snapshot(directory):
    return {name: (directory / name).read_bytes() for name in FILES}


def interrupt(mode, directory, phase, index):
    checkpoint = directory / "checkpoint"
    checkpoint.unlink(missing_ok=True)
    child = subprocess.Popen([EXECUTABLE, mode, str(directory), phase, str(index)],
                             stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                             stderr=subprocess.PIPE)
    try:
        deadline = time.monotonic() + 15
        while not checkpoint.exists():
            assert child.poll() is None, child.stderr.read().decode(errors="replace")
            assert time.monotonic() < deadline, "Checkpoint was not reached"
            time.sleep(0.01)  # Poll an explicit signal, not an assumed save duration.
        child.kill()
        child.wait(timeout=5)
    finally:
        if child.poll() is None:
            child.kill()
            child.wait(timeout=5)
        child.stdin.close()
        child.stderr.close()


with tempfile.TemporaryDirectory(prefix="pbl2-interrupted-") as temporary:
    root = Path(temporary)
    seed = root / "seed"
    seed.mkdir()
    run("--prepare", seed)
    before = snapshot(seed)
    for phase, index in [("install", n) for n in range(5)] + [("archive", 0)]:
        directory = root / f"{phase}-{index}"
        shutil.copytree(seed, directory)
        interrupt("--save", directory, phase, index)
        assert (directory / ".cms-save" / "backup-ready").read_text() == "pbl2-backup-v1\n"
        run("--recover", directory)
        assert snapshot(directory) == before
        assert not (directory / ".cms-save").exists()
        run("--verify", directory)

    for phase, index in [("recover", n) for n in range(5)] + [("recovery-archive", 0)]:
        directory = root / f"restore-{phase}-{index}"
        shutil.copytree(seed, directory)
        interrupt("--save", directory, "archive", 0)
        interrupt("--recover", directory, phase, index)
        assert snapshot(directory / ".cms-save" / "old") == before
        run("--recover", directory)
        assert snapshot(directory) == before

    for problem in ("marker", "version", "missing", "malformed", "fk", "symlink", "destination"):
        directory = root / problem
        shutil.copytree(seed, directory)
        interrupt("--save", directory, "install", 2)
        stage = directory / ".cms-save"
        if problem == "marker":
            (stage / "backup-ready").unlink()
        elif problem == "version":
            (stage / "backup-ready").write_text("wrong-version\n")
        elif problem == "missing":
            (stage / "old" / "tickets.txt").unlink()
        elif problem == "malformed":
            (stage / "old" / "films.txt").write_text("broken\n")
        elif problem == "fk":
            path = stage / "old" / "tickets.txt"
            path.write_text(path.read_text().replace("1|1|1|", "1|999|1|"))
        else:
            path = stage / "old" / "films.txt" if problem == "symlink" else directory / "films.txt"
            copy = directory / "unrelated.txt"
            shutil.copyfile(path, copy)
            path.unlink()
            try:
                path.symlink_to(copy)
            except OSError:
                continue  # Windows without symlink privilege: other cases still run.
        unchanged = snapshot(directory)
        run("--recover", directory, success=False)
        assert snapshot(directory) == unchanged
        assert stage.exists()

print("Interrupted save/recovery: 6 save and 6 recovery checkpoints; invalid backups rejected")

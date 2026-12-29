"""Pack the built Linux and Windows simulators without local runtime files."""
from pathlib import Path
import subprocess
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SIM = ROOT / "Simulator"


def tracked(folder):
    paths = subprocess.check_output(
        ["git", "ls-files", "-z", "--", folder], cwd=ROOT, text=True
    )
    for name in paths.split("\0"):
        if name and Path(name).name.lower() not in {"settings.json", "imgui.ini"}:
            yield ROOT / name


def package():
    shared = {}
    for folder in ("models", "tracks", "licente"):
        for path in tracked("Simulator/" + folder):
            shared[path.relative_to(SIM).as_posix()] = path
    for shader in tracked("shaders"):
        shared[shader.relative_to(ROOT).as_posix()] = shader
    for required in ("tracks/circuits.json", "shaders/scene.frag", "models/f1_circuit/track.obj"):
        if required not in shared:
            raise RuntimeError(f"Missing release asset {required}")

    linux = {**shared, "opengl_app": SIM / "opengl_app", "PORNIRE.txt": SIM / "PORNIRE.txt"}
    for path in tracked("Simulator/lib"):
        linux[path.relative_to(SIM).as_posix()] = path
    # Validate both builds before opening either existing release for writing.
    for path in [*linux.values(), ROOT / "opengl_app.exe"]:
        if not path.is_file() or path.is_symlink():
            raise FileNotFoundError(f"Expected regular release file {path}")
    with tarfile.open(ROOT / "Simulator-Linux-x86_64.tar.gz", "w:gz") as archive:
        for name, path in linux.items():
            archive.add(path, "Simulator/" + name, recursive=False)

    guide = (SIM / "PORNIRE.txt").read_text(encoding="utf-8")
    guide = guide.replace("Linux x86-64", "Windows x64").replace("dosarul Simulator", "dosarul F1 Simulator")
    guide = guide.replace("opengl_app sau rulează ./opengl_app", "opengl_app.exe")
    with zipfile.ZipFile(ROOT / "Simulator-Windows-x64.zip", "w", zipfile.ZIP_DEFLATED) as archive:
        for name, path in shared.items():
            archive.write(path, "F1 Simulator/" + name)
        archive.write(ROOT / "opengl_app.exe", "F1 Simulator/opengl_app.exe")
        archive.writestr("F1 Simulator/PORNIRE.txt", guide.replace("\n", "\r\n"))


if __name__ == "__main__":
    package()

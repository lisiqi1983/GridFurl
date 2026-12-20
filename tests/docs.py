"""Check local Markdown links, release references and the published examples."""
import re
import shlex
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
REPO = "https://github.com/lisiqi1983/GridFurl"


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def check_links(path):
    # Our documents use inline links and simple heading anchors.
    body = re.sub(r"```.*?```", "", read(path), flags=re.S)
    for link in re.findall(r"\]\(([^)\s]+)\)", body):
        url = urlsplit(link)
        if url.scheme:
            continue
        target = (path.parent / unquote(url.path)).resolve() if url.path else path
        if not target.is_relative_to(ROOT) or not target.is_file():
            raise ValueError(f"{path.name} has a missing target {link}")
        if url.fragment:
            headings = re.findall(r"^#+ (.+)$", read(target), flags=re.M)
            anchors = {re.sub(r"[^\w -]", "", h.lower()).replace(" ", "-") for h in headings}
            if unquote(url.fragment) not in anchors:
                raise ValueError(f"{path.name} has a missing anchor {link}")


def check_version(exe):
    version = re.search(r'GF_VERSION_STRING "([^"]+)"', read("include/gridfurl.h"))[1]
    if f"GridFurl {version} " not in subprocess.check_output([exe, "--version"], text=True):
        raise ValueError("CLI version differs from the header")
    assert f"project(GridFurl VERSION {version} " in read("CMakeLists.txt")
    assert f"\nversion: {version}\n" in read("CITATION.cff")
    assert f"## [{version}] - " in read("CHANGELOG.md")
    prefix = f"{REPO}/releases/download/v{version}/"
    package = f"GridFurl-{version}"
    assets = {package + ext for ext in (
        ".html", "-windows-x64.zip", "-linux-x64.tar.gz", "-linux-arm64.tar.gz",
        "-web.zip", "-src.zip")}
    for name in ("README.md", "README.zh-CN.md"):
        links = set(re.findall(re.escape(prefix) + r"([^\s)]+)", read(name)))
        if links != assets | {"SHA256SUMS.txt"}:
            raise ValueError(f"Check release links in {name}: {links}")


def examples(path, language):
    return re.findall(rf"```{language}\n(.*?)```", read(path), flags=re.S)


def run_examples(exe):
    setup = f"import sys\nsys.path.insert(0, {str(ROOT / 'python')!r})\n"
    for stem in ("README", "docs/usage"):
        blocks = examples(stem + ".md", "python")
        assert blocks and blocks == examples(stem + ".zh-CN.md", "python")
        for code in blocks:
            with TemporaryDirectory() as work:
                subprocess.run([sys.executable, "-B", "-c", setup + code], cwd=work, check=True)

    def commands(path):
        block, = (b for b in examples(path, "sh") if "wave.f32" in b)
        return [shlex.split(s) for s in block.replace("out/native/gridfurl ", "gridfurl ").splitlines()]

    steps = commands("docs/usage.md")
    assert steps == commands("docs/usage.zh-CN.md")
    binaries = {"gridfurl": exe, "python": sys.executable}
    with TemporaryDirectory() as work:
        for tool, *args in steps:
            subprocess.run([binaries[tool], *args], cwd=work, check=True, stdout=subprocess.DEVNULL)
        assert (Path(work) / "first-tile.f32").stat().st_size == 32 * 32 * 4
        assert (Path(work) / "restored.f32").stat().st_size == 64 * 64 * 4


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    for folder in (ROOT, ROOT / "docs", ROOT / ".github"):
        for filename in folder.glob("*.md"):
            check_links(filename)
    check_version(binary)
    run_examples(binary)
    print("Documentation links, package names and bilingual examples passed")

Import("env")
import hashlib, os

# Applies the patches listed below to libraries that PlatformIO downloaded as lib_deps.
# A patch is applied once per download; a patch that does not fit stops the build.
PATCHES = [
    ("PsychicHttp", "psychichttp-receive-errors.patch"),
]

def find_patch(name):
    project_dir = env.subst("$PROJECT_DIR")
    for base in (project_dir, os.path.join(project_dir, "..")):
        path = os.path.join(base, "resources", name)
        if os.path.isfile(path):
            return path
    raise FileNotFoundError(name)

def parse(text):
    files = []
    hunk = None
    for line in text.split("\n"):
        if line.startswith("+++ "):
            files.append((line[4:].split("\t")[0].split("/", 1)[1], []))
        elif line.startswith("@@"):
            hunk = []
            files[-1][1].append(hunk)
        elif hunk is not None and line[:1] in (" ", "-", "+"):
            hunk.append((line[0], line[1:]))
        elif not line.startswith("\\"):
            hunk = None
    return files

def find(lines, block, start):
    for i in range(start, len(lines) - len(block) + 1):
        if lines[i:i + len(block)] == block:
            return i
    return -1

def apply(lib_dir, patch_path):
    with open(patch_path, "r", newline="") as f:
        text = f.read().replace("\r\n", "\n")
    marker = os.path.join(lib_dir, ".nuki_hub_patch_" + os.path.basename(patch_path))
    digest = hashlib.sha256(text.encode()).hexdigest()
    if os.path.isfile(marker) and open(marker).read() == digest:
        return
    for rel, hunks in parse(text):
        path = os.path.join(lib_dir, rel)
        with open(path, "r", newline="") as f:
            content = f.read()
        eol = "\r\n" if "\r\n" in content else "\n"
        lines = content.replace("\r\n", "\n").split("\n")
        pos = 0
        for hunk in hunks:
            old = [l for t, l in hunk if t != "+"]
            new = [l for t, l in hunk if t != "-"]
            at = find(lines, old, pos)
            if at < 0:
                if find(lines, new, pos) >= 0:
                    pos = find(lines, new, pos) + len(new)
                    continue
                print("Patch %s does not fit %s" % (os.path.basename(patch_path), path))
                env.Exit(1)
            lines[at:at + len(old)] = new
            pos = at + len(new)
        with open(path, "w", newline="") as f:
            f.write(eol.join(lines))
    with open(marker, "w") as f:
        f.write(digest)
    print("Applied %s to %s" % (os.path.basename(patch_path), lib_dir))

libdeps = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"))
for library, patch in PATCHES:
    lib_dir = os.path.join(libdeps, library)
    if not os.path.isdir(lib_dir):
        print("Library %s is not installed in %s" % (library, libdeps))
        env.Exit(1)
    apply(lib_dir, find_patch(patch))

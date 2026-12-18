"""Copies the libraries of a program that are not part of macOS into a folder of the app.

The script follows the libraries of the libraries. It changes each reference to a copied library
to @rpath/<name>, and adds the rpath @executable_path/../Frameworks to the program. Libraries in
/System and /usr/lib are part of macOS and stay where they are.

Usage: python3 bundle-libs.py <program> <frameworks folder>
"""

import os
import shutil
import subprocess
import sys


def references(path):
    """The libraries that path links to, as otool -L gives them, without the ID of path."""
    output = subprocess.run(["otool", "-L", path], check=True, capture_output=True, text=True).stdout
    own = subprocess.run(["otool", "-D", path], check=True, capture_output=True, text=True).stdout
    own_id = own.splitlines()[1].strip() if len(own.splitlines()) > 1 else None
    result = []
    for line in output.splitlines()[1:]:
        line = line.strip()
        if line and line.split(" (")[0] != own_id:
            result.append(line.split(" (")[0])
    return result


def rpaths(path):
    output = subprocess.run(["otool", "-l", path], check=True, capture_output=True, text=True).stdout
    result = []
    lines = output.splitlines()
    for index, line in enumerate(lines):
        if line.strip() == "cmd LC_RPATH":
            for following in lines[index + 1:index + 4]:
                following = following.strip()
                if following.startswith("path "):
                    result.append(following.split(" ")[1])
    return result


def is_system(reference):
    return reference.startswith("/System/") or reference.startswith("/usr/lib/")


def resolve(reference, source, original):
    """The file of a reference in source. original is the path of source before the copy."""
    folder = os.path.dirname(original)
    if reference.startswith("@loader_path/"):
        return os.path.realpath(os.path.join(folder, reference[len("@loader_path/"):]))
    if reference.startswith("@rpath/"):
        name = reference[len("@rpath/"):]
        for rpath in rpaths(source):
            rpath = rpath.replace("@loader_path", folder)
            candidate = os.path.join(rpath, name)
            if os.path.exists(candidate):
                return os.path.realpath(candidate)
        # Homebrew and the libraries of build-deps are in the same folder as the library.
        candidate = os.path.join(folder, name)
        if os.path.exists(candidate):
            return os.path.realpath(candidate)
        raise SystemExit(f"Cannot find {reference} of {original}")
    return os.path.realpath(reference)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 1
    program, frameworks = sys.argv[1], sys.argv[2]
    os.makedirs(frameworks, exist_ok=True)

    # Each file to do: (path in the app, path of the original).
    queue = [(program, os.path.realpath(program))]
    copied = {}  # original path -> name in the frameworks folder
    while queue:
        path, original = queue.pop()
        changes = []
        for reference in references(path):
            if is_system(reference):
                continue
            source = resolve(reference, path, original)
            name = os.path.basename(reference)
            if source not in copied:
                copied[source] = name
                target = os.path.join(frameworks, name)
                shutil.copyfile(source, target)
                os.chmod(target, 0o755)
                subprocess.run(["install_name_tool", "-id", f"@rpath/{name}", target], check=True,
                               capture_output=True)
                queue.append((target, source))
            changes += ["-change", reference, f"@rpath/{copied[source]}"]
        if changes:
            subprocess.run(["install_name_tool", *changes, path], check=True, capture_output=True)
        # Remove the rpaths of the build. The program gets one rpath to the frameworks folder.
        for rpath in rpaths(path):
            subprocess.run(["install_name_tool", "-delete_rpath", rpath, path], check=True, capture_output=True)
        if path == program:
            subprocess.run(["install_name_tool", "-add_rpath", "@executable_path/../Frameworks", path],
                           check=True, capture_output=True)
        else:
            subprocess.run(["install_name_tool", "-add_rpath", "@loader_path", path], check=True,
                           capture_output=True)

    print(f"Libraries: {len(copied)} in {frameworks}")
    for source, name in sorted(copied.items(), key=lambda item: item[1]):
        print(f"  {name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

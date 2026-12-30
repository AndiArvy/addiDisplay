#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 AndiArvy
# SPDX-License-Identifier: GPL-3.0-only

"""Collect distro-matched runtime libraries, Qt plugins and their package notices."""

from pathlib import Path
import re
import shutil
import subprocess
import sys


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def bundle(root):
    lib = Path("/usr/lib/x86_64-linux-gnu")
    qt = Path(output("qmake", "-query", "QT_INSTALL_PLUGINS"))
    deps = root / "lib"
    notices = root / "licenses"
    notices.mkdir()
    libraries = set()
    # The desktop provides the kernel, glibc, GPU drivers and the running PipeWire
    # service. Do not replace the host's loader, NSS modules or device drivers.
    system = re.compile(r"lib(c|dl|m|mvec|pthread|resolv|rt|util|anl)\.so\.")
    files = set()

    def copy(path, destination):
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, destination)
        files.add(path)

    def include(path, destination=None):
        if destination:
            copy(path, destination)
        for line in output("ldd", path).splitlines():
            if "not found" in line:
                raise RuntimeError(line)
            if " => /" not in line:
                continue
            name, source = line.split(" => ", 1)
            name = name.strip()
            if name in libraries or system.match(name):
                continue
            libraries.add(name)
            copy(Path(source.split()[0]), deps / name)

    include(root / "bin/addiDisplay-linux")
    for plugin in ("platforms/libqxcb.so", "platforms/libqoffscreen.so", "platforms/libqwayland-generic.so"):
        include(qt / plugin, root / "plugins" / plugin)
    for group in ("xcbglintegrations", "wayland-shell-integration", "wayland-decoration-client",
                  "wayland-graphics-integration-client", "platforminputcontexts"):
        for plugin in sorted((qt / group).glob("*.so")):
            include(plugin, root / "plugins" / group / plugin.name)
    (root / "bin/qt.conf").write_text("[Paths]\nPrefix=..\nPlugins=plugins\n")
    include(lib / "gio/modules/libgiognutls.so", root / "gio/libgiognutls.so")
    for name in ("libgstapp.so", "libgstpipewire.so", "libgstcoreelements.so"):
        include(lib / "gstreamer-1.0" / name, root / "gstreamer" / name)
    scanner = next(lib.glob("gstreamer*/gstreamer-1.0/gst-plugin-scanner"))
    include(scanner, root / "bin/gst-plugin-scanner")

    # Account for both split and merged /usr installations.
    owners = {}
    for line in output("dpkg-query", "-W", "-f=${binary:Package}\t${Version}\t${source:Package}\t${source:Version}\\n").splitlines():
        package = line.split("\t")[0]
        listing = Path("/var/lib/dpkg/info") / (package + ".list")
        if listing.exists():
            for filename in listing.read_text().splitlines():
                if ".so" in filename or filename.endswith("gst-plugin-scanner"):
                    owners[filename.removeprefix("/usr")] = (package, line)
    manifest = set()
    for path in sorted(files):
        key = str(path).removeprefix("/usr")
        package, detail = owners.get(key) or owners[str(path.resolve()).removeprefix("/usr")]
        manifest.add(detail)
        name = package.split(":")[0]
        shutil.copyfile(Path("/usr/share/doc") / name / "copyright", notices / (name + ".txt"))
    shutil.copytree("/usr/share/common-licenses", notices / "common-licenses")
    (root / "PACKAGES.tsv").write_text("Binary\tVersion\tSource\tSource version\n" + "\n".join(sorted(manifest)) + "\n")


if __name__ == "__main__":
    bundle(Path(sys.argv[1]))

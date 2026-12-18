"""Builds the install folder and zip in ..\\build\\package from a finished build. Run with Python 3 on the test PC.

    py -3.12 install\\make_package.py <version>      for example: py -3.12 install\\make_package.py 1.0

The zip stays local until release.
"""
import hashlib
import os
import shutil
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, ".."))
BUILD = os.path.join(REPO, "build")
REL = os.path.join(BUILD, "release")  # release.bat output (player build)
NAME = "RaymanRetoldVR"
OPENXR = os.environ.get("OPENXR_DIR", r"C:\sdk\openxr_loader_1.1.65")
version = sys.argv[1]
PKG = os.path.join(BUILD, "package", NAME)

if os.path.isdir(PKG):
    shutil.rmtree(PKG)
files = os.path.join(PKG, "files")
os.makedirs(files)
for n in ("version.dll", "openxr_loader.dll"):
    shutil.copy2(os.path.join(REL, n), files)
for name in ("Install RaymanRetoldVR.bat", "README.txt", "THIRD-PARTY-NOTICES.txt"):
    with open(os.path.join(HERE, name), "rb") as src:
        text = src.read().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")  # Windows line endings, whatever git did
    with open(os.path.join(PKG, name), "wb") as dst:
        dst.write(text)
lic = os.path.join(PKG, "licences")
os.makedirs(lic)
shutil.copy2(os.path.join(REPO, "LICENSE"), os.path.join(lic, "RaymanRetoldVR-LICENSE.txt"))
shutil.copy2(os.path.join(OPENXR, "share", "doc", "openxr", "LICENSE"), os.path.join(lic, "OpenXR-loader-LICENSE.txt"))
shutil.copy2(os.path.join(REPO, "mod", "third_party", "minhook", "LICENSE.txt"), os.path.join(lic, "MinHook-LICENSE.txt"))

zip_path = os.path.join(BUILD, "package", "%s-%s.zip" % (NAME, version))
with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as z:
    for root, _, names in os.walk(PKG):
        for n in names:
            p = os.path.join(root, n)
            z.write(p, os.path.join(NAME, os.path.relpath(p, PKG)))
for root, _, names in os.walk(PKG):
    for n in sorted(names):
        p = os.path.join(root, n)
        print(hashlib.sha256(open(p, "rb").read()).hexdigest()[:16], os.path.relpath(p, PKG))
print("zip:", zip_path, hashlib.sha256(open(zip_path, "rb").read()).hexdigest())

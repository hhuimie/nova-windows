"""Create ZIP-only AUX names and run the native filesystem regression."""
import hashlib
import pathlib
import subprocess
import sys
import tempfile
import zipfile

binary = pathlib.Path(sys.argv[1]).resolve()
# Stay within the build tree. Retain failed fixtures for diagnosis.
root = pathlib.Path(tempfile.mkdtemp(prefix="aux-paths-", dir=binary.parent))
payload = "你\tab\n好\tcd\n".encode("utf-8")
manifest = ("id: aux-test\ntype: aux\nname: test\nversion: 1.0\nauthor: test\n"
            "license: MIT\nfiles:\n  aux.tsv: " + hashlib.sha256(payload).hexdigest() + "\n")
for filename, prefix in (("root.zip", ""), ("wrapped.zip", "wrapper/")):
    with zipfile.ZipFile(root / filename, "w") as archive:
        archive.writestr(prefix + "manifest.yaml", manifest)
        archive.writestr(prefix + "aux.tsv", payload)
result = subprocess.run([str(binary), str(root)], check=False)
raise SystemExit(result.returncode)

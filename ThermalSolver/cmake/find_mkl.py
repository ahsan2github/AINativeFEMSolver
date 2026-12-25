"""Prints the folder of a pip-installed MKL (the one with include/ and lib/), or nothing.  Used by mkl.cmake."""
from importlib import metadata

for package, header in (("mkl-include", "mkl_pardiso.h"),):
    try:
        files = metadata.files(package) or []
    except metadata.PackageNotFoundError:
        continue
    for file in files:
        if file.name == header:
            print(file.locate().resolve().parent.parent.as_posix())
            raise SystemExit

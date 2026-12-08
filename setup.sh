#!/bin/sh
# No Linux or macOS build of Recoil yet: the host is pcrecomp native32
# (32-bit Windows, real DirectX and MFC42 DLLs), and no Wine path has been tried.
echo "The Recoil recomp builds on Windows only for now." >&2
exit 1

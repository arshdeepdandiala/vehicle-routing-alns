#!/usr/bin/env bash
# Downloads Solomon's 56 VRPTW instances (100 customers) and 49 SINTEF best-known solution files into
# data/solomon/, then checks them against data/solomon.sha256.
#
# Source: the instance and solution files collected in github.com/dietmarwo/VRPTW (MIT), pinned to one commit.
# The instances are Solomon's (1987) public benchmark; the solution files are the detailed solutions published
# on SINTEF's VRPTW benchmark pages. C101 was also checked byte for byte against the copy in PyVRP/VRPLIB.
set -euo pipefail

REPO_URL="https://github.com/dietmarwo/VRPTW.git"
COMMIT="326c781ebe422a9700fe474a2309778a07cc66c7"

data_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
target="${data_dir}/solomon"
tmp="$(mktemp -d)"
trap 'rm -rf "${tmp}"' EXIT

git -C "${tmp}" init -q
git -C "${tmp}" remote add origin "${REPO_URL}"
git -C "${tmp}" fetch -q --depth 1 origin "${COMMIT}"
git -C "${tmp}" checkout -q FETCH_HEAD

mkdir -p "${target}/instances" "${target}/sintef"
cp "${tmp}"/problems/*.txt "${target}/instances/"
cp "${tmp}"/sintef/*.txt "${target}/sintef/"

# sha256sum on Linux, shasum on macOS (which ships without sha256sum before macOS 15).
if command -v sha256sum >/dev/null 2>&1; then
  (cd "${target}" && sha256sum --quiet -c "${data_dir}/solomon.sha256")
else
  (cd "${target}" && shasum -a 256 -c "${data_dir}/solomon.sha256" >/dev/null)
fi
echo "Solomon data ready in ${target}: $(ls "${target}/instances" | wc -l) instances, $(ls "${target}/sintef" | wc -l) SINTEF solutions"

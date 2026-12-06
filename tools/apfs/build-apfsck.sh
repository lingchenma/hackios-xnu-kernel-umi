#!/bin/bash
# Build apfsck (linux-apfs/apfsprogs, GPL-2.0, not in this repository) for this machine and print
# its path.  The checkout lives in xnu-deps/build/apfsprogs at the commit below.  That checkout may
# hold a build made for another host (a Linux container shares the tree): when its apfsck does not
# run here, the same commit is exported to xnu-deps/build/apfsprogs-<os>-<arch> and built there.
# On macOS, host-shim/apfsprogs stands in for the three Linux and OpenSSL headers apfsck includes.
#
# usage: APFSCK=$(tools/apfs/build-apfsck.sh)
set -eu
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
APFSPROGS=$ROOT/xnu-deps/build/apfsprogs
APFSPROGS_URL=https://github.com/linux-apfs/apfsprogs.git
APFSPROGS_COMMIT=1bd1c1c2140d13d1b6d2e03379316572bee70aa3   # "mkapfs: set INODE_NO_RSRC_FORK on the directories"

runs_here() {
	# apfsck without arguments prints its usage; 126/127 mean it is not a program for this host.
	[ -x "$1" ] || return 1
	local rc=0
	"$1" > /dev/null 2>&1 || rc=$?
	[ "$rc" -ne 126 ] && [ "$rc" -ne 127 ]
}

build() {
	local dir=$1 cflags=""
	if [ "$(uname -s)" = Darwin ]; then cflags="-I$HERE/host-shim/apfsprogs"; fi
	make -C "$dir/apfsck" --silent --no-print-directory CFLAGS="$cflags" > /dev/null 2>&1 ||
		make -C "$dir/apfsck" --no-print-directory CFLAGS="$cflags" >&2
}

if [ ! -d "$APFSPROGS/.git" ]; then
	mkdir -p "$(dirname "$APFSPROGS")"
	git clone -q "$APFSPROGS_URL" "$APFSPROGS"
fi
if [ "$(git -C "$APFSPROGS" rev-parse HEAD)" != "$APFSPROGS_COMMIT" ]; then
	git -C "$APFSPROGS" checkout -q "$APFSPROGS_COMMIT"
	rm -f "$APFSPROGS/apfsck/apfsck"
fi
[ -e "$APFSPROGS/apfsck/apfsck" ] || build "$APFSPROGS"
if runs_here "$APFSPROGS/apfsck/apfsck"; then
	echo "$APFSPROGS/apfsck/apfsck"
	exit 0
fi

HOST_BUILD=$APFSPROGS-$(uname -s)-$(uname -m)
stamp=$HOST_BUILD/.apfsprogs-commit
if [ ! -f "$stamp" ] || [ "$(cat "$stamp")" != "$APFSPROGS_COMMIT" ] || ! runs_here "$HOST_BUILD/apfsck/apfsck"; then
	rm -rf "$HOST_BUILD"
	mkdir -p "$HOST_BUILD"
	git -C "$APFSPROGS" archive "$APFSPROGS_COMMIT" | tar -x -C "$HOST_BUILD"
	build "$HOST_BUILD"
	echo "$APFSPROGS_COMMIT" > "$stamp"
fi
runs_here "$HOST_BUILD/apfsck/apfsck" || { echo "build-apfsck.sh: no apfsck runs on this host" >&2; exit 1; }
echo "$HOST_BUILD/apfsck/apfsck"

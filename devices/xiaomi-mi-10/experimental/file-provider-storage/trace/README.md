# Local Storage diagnostics (test images only)

Diagnostic library used on 2026-12-06 to find the FP -1005 behind "On My iPhone" on the HFS
`/private/var` (see the device README, 系统文件选择器 section). It is linked into the same dylib as
[umi_fileprovider.c](../../../overlays/userland/src/umi_fileprovider.c) and is never part of the daily image.

- `gen.py` reads the 20F66 `LocalStorageFileProvider` fixups with `dyld_info` and writes
  `trace_table.h` and `trace_thunks.s` (one thunk per wrapped GOT slot).
- `trace.c`: in the extension, logs failing file-system imports (unslid return address, path, errno
  before/after), every syscall failing with ENOTTY (replaced `cerror`, with backtrace); in both processes, crashes through a task exception port served by its own thread
  (works when the faulting thread has run out of stack); in
  the extension and `fileproviderd`, makes `os_log` arguments public.
- `trace_common.s`: the shared thunk body (arguments, stack and indirect-result register untouched,
  return address kept in a per-thread side stack) and the `cerror` entry points.

Build (from this directory):

    python3 gen.py
    xcrun --sdk iphoneos clang -target arm64-apple-ios16.5 \
        -isysroot ../../../../../xnu-deps/theos-mac/sdks/iPhoneOS16.5.sdk \
        -O2 -Wall -Wextra -Werror -Wno-unused-parameter -dynamiclib \
        -install_name /redwood/lib/umi-fileprovider.dylib \
        ../../../overlays/userland/src/umi_fileprovider.c trace.c trace_common.s trace_thunks.s \
        -o umi-fileprovider.dylib

/* apfsprogs on macOS: only regular image files are checked, so the Linux block-device size ioctl
 * is never reached; the constant only has to exist. */
#ifndef UMI_HOST_LINUX_FS_H
#define UMI_HOST_LINUX_FS_H
#define BLKGETSIZE64 0x80081272
#endif

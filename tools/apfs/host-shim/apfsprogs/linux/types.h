/* apfsprogs on macOS: the little-endian types and loff_t it takes from <linux/types.h>. */
#ifndef UMI_HOST_LINUX_TYPES_H
#define UMI_HOST_LINUX_TYPES_H
#include <stdint.h>
typedef uint16_t __le16;
typedef uint32_t __le32;
typedef uint64_t __le64;
typedef uint32_t __be32;
typedef uint64_t __be64;
typedef int64_t loff_t;
#endif

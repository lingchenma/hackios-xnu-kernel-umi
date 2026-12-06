/* apfsprogs on macOS: SHA256() from CommonCrypto instead of OpenSSL. */
#ifndef UMI_HOST_OPENSSL_SHA_H
#define UMI_HOST_OPENSSL_SHA_H
#include <CommonCrypto/CommonDigest.h>
#include <stddef.h>

static inline unsigned char *
SHA256(const void *data, size_t len, unsigned char *out)
{
	CC_SHA256_CTX c;
	const unsigned char *p = data;

	CC_SHA256_Init(&c);
	while (len) {
		CC_LONG n = len > 0xffffffffu ? 0xffffffffu : (CC_LONG)len;
		CC_SHA256_Update(&c, p, n);
		p += n;
		len -= n;
	}
	CC_SHA256_Final(out, &c);
	return out;
}
#endif

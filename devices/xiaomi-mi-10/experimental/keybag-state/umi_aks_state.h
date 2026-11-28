/* Public state encoding for an explicitly opted-in, independent test bag.
 * Does not change system bag selection, notifications or protection policy.
 */
#ifndef UMI_AKS_STATE_H
#define UMI_AKS_STATE_H
static size_t lab_der_field(uint8_t *out, size_t at, const char *key, uint32_t value) {
    size_t n = strlen(key);
    uint8_t raw[5] = {0};
    size_t int_len = 0;
    if (value == 0) {
        raw[0] = 0;
        int_len = 1;
    } else {
        uint8_t be[4] = {
            (uint8_t)(value >> 24), (uint8_t)(value >> 16),
            (uint8_t)(value >> 8), (uint8_t)value
        };
        size_t first = 0;
        while (first < 3 && be[first] == 0) ++first;
        if (be[first] & 0x80) raw[int_len++] = 0;
        while (first < 4) raw[int_len++] = be[first++];
    }
    out[at++] = 0x30; out[at++] = (uint8_t)(2 + n + 2 + int_len);
    out[at++] = 0x0c; out[at++] = (uint8_t)n;
    memcpy(out + at, key, n); at += n;
    out[at++] = 2; out[at++] = (uint8_t)int_len;
    memcpy(out + at, raw, int_len); at += int_len;
    return at;
}
/* Matches the existing iOS 16.5 state schema; version 2 bags have no passcode (ss=6, sls=3). */
static size_t lab_state_der_ex(const UmiLabBag *bag, uint32_t failed_attempts,
                               uint32_t backoff_seconds, uint8_t out[128]) {
    int no_pass = lab_bag_no_passcode(bag->blob, LAB_BAG_SIZE);
    size_t n = 2;
    n = lab_der_field(out, n, "sb", no_pass ? 0 : backoff_seconds);
    n = lab_der_field(out, n, "sr", 0);
    n = lab_der_field(out, n, "ss", no_pass ? 6u : ((bag->unlocked ? 0u : 1u) | (bag->everUnlocked ? 4u : 0u)));
    n = lab_der_field(out, n, "sas", 0);
    n = lab_der_field(out, n, "sfa", no_pass ? 0 : failed_attempts);
    n = lab_der_field(out, n, "sgs", 0);
    n = lab_der_field(out, n, "sls", no_pass ? 3u : (bag->unlocked ? 0u : 1u));
    n = lab_der_field(out, n, "sgpe", 0);
    n = lab_der_field(out, n, "srcd", 0);
    out[0] = 0x31; out[1] = (uint8_t)(n - 2);
    return n;
}
static size_t lab_state_der(const UmiLabBag *bag, uint8_t out[128]) {
    return lab_state_der_ex(bag, 0, 0, out);
}
#endif

#include "atb1113.h"
#include "atb_client.h"
#include "wire/ble_service.h"
#include <errno.h>
#include <string.h>

static int name_capability(struct atb_result *out)
{
    struct atb_result caps_result;
    struct atb_caps caps;
    int rc = atb_get_caps(&caps, &caps_result);
    if (rc) {
        if (out) { *out = caps_result; }
        return rc;
    }
    if (!(caps.bits & ATB_CAP_BLE_DYNAMIC_NAME)) {
        if (out) { memset(out, 0, sizeof(*out)); }
        return -ENOTSUP;
    }
    if (out) { memset(out, 0, sizeof(*out)); }
    return 0;
}

static bool printable_name(const char *name, size_t *length)
{
    size_t i;
    if (!name) { return false; }
    for (i = 0; i <= ATB_BLE_NAME_MAX; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (!ch) { break; }
        if (ch < 0x20u || ch > 0x7eu) { return false; }
    }
    if (!i || i > ATB_BLE_NAME_MAX) { return false; }
    *length = i;
    return true;
}

int atb_ble_set_name(const char *name, struct atb_result *result)
{
    struct atb_result tmp;
    size_t length;
    int rc;
    if (!result) { result = &tmp; }
    memset(result, 0, sizeof(*result));
    if (!printable_name(name, &length)) { return -EINVAL; }
    rc = name_capability(result);
    if (rc) { return rc; }
    return atb_api_request(PUPPY_BLE_SET_NAME, (const uint8_t *)name,
                           (uint16_t)length, result, 0, false, 0, -1);
}

int atb_ble_get_name(char *buffer, size_t capacity, size_t *name_length,
                     struct atb_result *result)
{
    struct atb_result tmp;
    size_t length, i;
    int rc;
    if (!result) { result = &tmp; }
    memset(result, 0, sizeof(*result));
    if (!buffer || !capacity || !name_length) { return -EINVAL; }
    buffer[0] = '\0';
    *name_length = 0;
    rc = name_capability(result);
    if (rc) { return rc; }
    rc = atb_api_request(PUPPY_BLE_GET_NAME, NULL, 0, result, 0, false, 0, -1);
    if (rc) { return rc; }
    if (result->length < 1u) { return -EBADMSG; }
    length = result->data[0];
    if (!length || length > ATB_BLE_NAME_MAX || result->length != length + 1u) {
        return -EBADMSG;
    }
    for (i = 0; i < length; ++i) {
        if (result->data[i + 1u] < 0x20u || result->data[i + 1u] > 0x7eu) {
            return -EBADMSG;
        }
    }
    *name_length = length;
    if (capacity <= length) { return -ENOSPC; }
    memcpy(buffer, result->data + 1, length);
    buffer[length] = '\0';
    return 0;
}

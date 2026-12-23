#include "store/file.h"

#include <stdio.h>

#define PATH_MAX_STORE 300

indigo_store_status
indigo_file_write_atomic(const char *path, const void *data, size_t len)
{
    char tmp[PATH_MAX_STORE];
    FILE *f;
    int ok;

    if (!path || !data || snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int) sizeof tmp) {
        return INDIGO_STORE_IO;
    }
    f = fopen(tmp, "wb");
    if (!f) {
        return INDIGO_STORE_IO;
    }
    ok = fwrite(data, 1, len, f) == len;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(tmp);
        return INDIGO_STORE_IO;
    }
    /* A rename that replaces the target is atomic. FAT will not do that on
     * every libc, and only then is the target cleared first. */
    if (rename(tmp, path) == 0) {
        return INDIGO_STORE_OK;
    }
    remove(path);
    /* The temporary stays on failure: it may now be the only copy, and
     * a store that calls indigo_file_recover() puts it back. */
    return rename(tmp, path) == 0 ? INDIGO_STORE_OK : INDIGO_STORE_IO;
}

indigo_store_status
indigo_file_read(const char *path, void *buf, size_t cap, size_t *len)
{
    FILE *f;
    int err;

    if (len) {
        *len = 0;
    }
    if (!path || !buf || !len) {
        return INDIGO_STORE_IO;
    }
    f = fopen(path, "rb");
    if (!f) {
        return INDIGO_STORE_MISSING;
    }
    *len = fread(buf, 1, cap, f);
    err = ferror(f) != 0;
    fclose(f);
    if (err) {
        *len = 0;
        return INDIGO_STORE_IO;
    }
    return INDIGO_STORE_OK;
}

void
indigo_file_recover(const char *path)
{
    char tmp[PATH_MAX_STORE];
    FILE *f;

    if (!path || snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int) sizeof tmp) {
        return;
    }
    f = fopen(path, "rb");
    if (f) {
        fclose(f);
        return;
    }
    rename(tmp, path);
}

indigo_store_status
indigo_file_remove_all(const char *path)
{
    char side[PATH_MAX_STORE];
    static const char *const suffixes[] = {".tmp", ".bad"};
    indigo_store_status status = INDIGO_STORE_OK;

    /* The copies go first: cut short, this must not leave a temporary alone for
     * indigo_file_recover() to restore. */
    for (size_t i = 0; i < sizeof suffixes / sizeof suffixes[0]; i++) {
        if (!path || snprintf(side, sizeof side, "%s%s", path, suffixes[i]) >= (int) sizeof side ||
            indigo_file_remove(side) != INDIGO_STORE_OK) {
            status = INDIGO_STORE_IO;
        }
    }
    if (indigo_file_remove(path) != INDIGO_STORE_OK) {
        status = INDIGO_STORE_IO;
    }
    return status;
}

void
indigo_file_set_aside(const char *path)
{
    char bad[PATH_MAX_STORE];

    if (path && snprintf(bad, sizeof bad, "%s.bad", path) < (int) sizeof bad) {
        remove(bad);
        rename(path, bad);
    }
}

indigo_store_status
indigo_file_remove(const char *path)
{
    if (path && remove(path) != 0) {
        FILE *f = fopen(path, "rb");

        if (f) {
            fclose(f);
            return INDIGO_STORE_IO;
        }
    }
    return INDIGO_STORE_OK;
}

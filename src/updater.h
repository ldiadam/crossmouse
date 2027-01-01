#ifndef CROSSMOUSE_UPDATER_H
#define CROSSMOUSE_UPDATER_H

#include <stdbool.h>
#include <stddef.h>

#define CM_STR_HELPER(x) #x
#define CM_STR(x) CM_STR_HELPER(x)

#ifdef CM_VERSION_RAW
#define CM_VERSION CM_STR(CM_VERSION_RAW)
#elif !defined(CM_VERSION)
#define CM_VERSION "1.2.3"
#endif

#define CM_GITHUB_REPO "ldiadam/crossmouse"

typedef struct {
    bool has_update;
    char latest_version[32];   /* e.g. "1.3.0" (without leading 'v') */
    char tag_name[32];         /* e.g. "v1.3.0" */
    char html_url[256];        /* release page URL */
    char download_url[512];    /* direct asset URL for this OS/mode */
    char changelog[2048];      /* release notes body */
} cm_update_info_t;

/* Compare two semver strings (optional leading 'v'). Returns >0 if a > b. */
static inline int cm_version_compare(const char *a, const char *b) {
    if (!a) a = "0";
    if (!b) b = "0";
    if (*a == 'v' || *a == 'V') a++;
    if (*b == 'v' || *b == 'V') b++;

    int ma = 0, na = 0, pa = 0;
    int mb = 0, nb = 0, pb = 0;
    /* Manual parse to avoid sscanf header dependency */
    while (*a >= '0' && *a <= '9') { ma = ma * 10 + (*a++ - '0'); }
    if (*a == '.') a++;
    while (*a >= '0' && *a <= '9') { na = na * 10 + (*a++ - '0'); }
    if (*a == '.') a++;
    while (*a >= '0' && *a <= '9') { pa = pa * 10 + (*a++ - '0'); }

    while (*b >= '0' && *b <= '9') { mb = mb * 10 + (*b++ - '0'); }
    if (*b == '.') b++;
    while (*b >= '0' && *b <= '9') { nb = nb * 10 + (*b++ - '0'); }
    if (*b == '.') b++;
    while (*b >= '0' && *b <= '9') { pb = pb * 10 + (*b++ - '0'); }

    if (ma != mb) return ma - mb;
    if (na != nb) return na - nb;
    return pa - pb;
}

/* Synchronous check against GitHub Releases latest API.
 * service_mode (Windows): selects CrossMouse-Setup.exe vs crossmouse-windows-x64.exe. */
bool cm_updater_check(bool service_mode, cm_update_info_t *out);

/* Download and apply the update (Windows: OTA self-replace or silent Setup.exe;
 * macOS: downloads CrossMouse-macOS.dmg to ~/Downloads and opens it).
 * Returns true if update was launched (caller should quit on Windows OTA). */
bool cm_updater_apply(const cm_update_info_t *info, bool service_mode);

#endif /* CROSSMOUSE_UPDATER_H */

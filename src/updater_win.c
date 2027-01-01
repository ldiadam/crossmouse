#ifdef _WIN32

#include "updater.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>

static bool winhttp_get_to_buffer(const wchar_t *host, const wchar_t *path,
                                  char **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;

    HINTERNET hSession = WinHttpOpen(L"CrossMouse-Updater/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession, 5000, 5000, 10000, 10000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, NULL,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    WinHttpAddRequestHeaders(hRequest, L"Accept: application/vnd.github+json\r\n",
                             (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);

    bool ok = false;
    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, NULL)) {
        DWORD status = 0;
        DWORD status_sz = sizeof(status);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);

        if (status == 200) {
            size_t cap = 16384;
            size_t len = 0;
            char *buf = (char *)malloc(cap);
            if (buf) {
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                    if (len + avail + 1 > 512 * 1024) break;
                    if (len + avail + 1 > cap) {
                        size_t ncap = cap * 2;
                        while (ncap < len + avail + 1) ncap *= 2;
                        char *nb = (char *)realloc(buf, ncap);
                        if (!nb) break;
                        buf = nb;
                        cap = ncap;
                    }
                    DWORD got = 0;
                    if (!WinHttpReadData(hRequest, buf + len, avail, &got) || got == 0) break;
                    len += got;
                }
                buf[len] = '\0';
                *out_buf = buf;
                *out_len = len;
                ok = (len > 0);
                if (!ok) free(buf);
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

static bool json_extract_string(const char *json, const char *key, char *out, size_t out_len) {
    if (!json || !key || !out || out_len == 0) return false;
    out[0] = '\0';

    char pattern[96];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (!p) return false;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n') p++;
    if (*p != '"') return false;
    p++;

    size_t j = 0;
    while (*p && *p != '"' && j + 1 < out_len) {
        if (*p == '\\' && p[1]) {
            p++;
            if (*p == 'n') {
                if (j + 2 < out_len) { out[j++] = '\r'; out[j++] = '\n'; }
            } else if (*p == 'r') {
                /* skip, paired with \n */
            } else if (*p == 't') {
                out[j++] = ' ';
            } else if (*p == '"' || *p == '\\' || *p == '/') {
                out[j++] = *p;
            } else {
                out[j++] = *p;
            }
            p++;
        } else {
            out[j++] = *p++;
        }
    }
    out[j] = '\0';
    return j > 0;
}

static bool json_find_asset_url(const char *json, const char *asset_name, char *out, size_t out_len) {
    if (!json || !asset_name || !out || out_len == 0) return false;
    const char *p = json;
    while ((p = strstr(p, "\"browser_download_url\"")) != NULL) {
        char url[512];
        if (json_extract_string(p, "browser_download_url", url, sizeof(url))) {
            if (strstr(url, asset_name)) {
                snprintf(out, out_len, "%s", url);
                return true;
            }
        }
        p += 22;
    }
    return false;
}

bool cm_updater_check(bool service_mode, cm_update_info_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));

    char *json = NULL;
    size_t json_len = 0;
    if (!winhttp_get_to_buffer(L"api.github.com",
                               L"/repos/ldiadam/crossmouse/releases/latest",
                               &json, &json_len)) {
        return false;
    }

    char tag[32] = { 0 };
    if (!json_extract_string(json, "tag_name", tag, sizeof(tag))) {
        free(json);
        return false;
    }

    snprintf(out->tag_name, sizeof(out->tag_name), "%s", tag);
    const char *ver = (tag[0] == 'v' || tag[0] == 'V') ? tag + 1 : tag;
    snprintf(out->latest_version, sizeof(out->latest_version), "%s", ver);

    json_extract_string(json, "html_url", out->html_url, sizeof(out->html_url));
    if (!out->html_url[0]) {
        snprintf(out->html_url, sizeof(out->html_url),
                 "https://github.com/%s/releases/latest", CM_GITHUB_REPO);
    }

    if (!json_extract_string(json, "body", out->changelog, sizeof(out->changelog))) {
        snprintf(out->changelog, sizeof(out->changelog), "New version available on GitHub.");
    }

    const char *wanted = service_mode ? "CrossMouse-Setup.exe" : "crossmouse-windows-x64.exe";
    if (!json_find_asset_url(json, wanted, out->download_url, sizeof(out->download_url))) {
        json_find_asset_url(json, "crossmouse-windows-x64.exe", out->download_url, sizeof(out->download_url));
    }

    out->has_update = (cm_version_compare(out->latest_version, CM_VERSION) > 0);
    free(json);
    return true;
}

static bool winhttp_download_file(const char *url_utf8, const wchar_t *dest_path) {
    wchar_t wurl[512];
    if (MultiByteToWideChar(CP_UTF8, 0, url_utf8, -1, wurl, 512) <= 0) return false;

    URL_COMPONENTSW uc;
    ZeroMemory(&uc, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    wchar_t host[128] = { 0 };
    wchar_t path[384] = { 0 };
    uc.lpszHostName = host;
    uc.dwHostNameLength = 128;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 384;

    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) return false;

    HINTERNET hSession = WinHttpOpen(L"CrossMouse-Updater/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));
    WinHttpSetTimeouts(hSession, 10000, 10000, 30000, 30000);

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, NULL,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    bool ok = false;
    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, NULL)) {
        DWORD status = 0;
        DWORD status_sz = sizeof(status);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);

        if (status == 200) {
            HANDLE hFile = CreateFileW(dest_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                                       FILE_ATTRIBUTE_NORMAL, NULL);
            if (hFile != INVALID_HANDLE_VALUE) {
                BYTE buf[16384];
                DWORD total = 0;
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                    DWORD to_read = (avail > sizeof(buf)) ? (DWORD)sizeof(buf) : avail;
                    DWORD got = 0;
                    if (!WinHttpReadData(hRequest, buf, to_read, &got) || got == 0) break;
                    DWORD written = 0;
                    if (!WriteFile(hFile, buf, got, &written, NULL) || written != got) {
                        total = 0;
                        break;
                    }
                    total += written;
                }
                CloseHandle(hFile);
                ok = (total > 32768);
                if (!ok) DeleteFileW(dest_path);
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool cm_updater_apply(const cm_update_info_t *info, bool service_mode) {
    if (!info) return false;
    if (!info->download_url[0]) {
        wchar_t wurl[256];
        MultiByteToWideChar(CP_UTF8, 0, info->html_url, -1, wurl, 256);
        ShellExecuteW(NULL, L"open", wurl, NULL, NULL, SW_SHOWNORMAL);
        return false;
    }

    wchar_t temp_dir[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temp_dir)) return false;

    if (service_mode && strstr(info->download_url, "CrossMouse-Setup.exe")) {
        wchar_t setup_path[MAX_PATH];
        _snwprintf(setup_path, MAX_PATH, L"%lsCrossMouse-Setup-update.exe", temp_dir);
        setup_path[MAX_PATH - 1] = L'\0';

        if (!winhttp_download_file(info->download_url, setup_path)) {
            return false;
        }
        HINSTANCE r = ShellExecuteW(NULL, L"runas", setup_path, L"/SILENT", NULL, SW_SHOWNORMAL);
        return ((INT_PTR)r > 32);
    }

    /* Portable OTA: download new .exe, launch small cmd self-replace script, and exit */
    wchar_t cur_exe[MAX_PATH];
    if (!GetModuleFileNameW(NULL, cur_exe, MAX_PATH)) return false;

    wchar_t new_exe[MAX_PATH];
    _snwprintf(new_exe, MAX_PATH, L"%lscrossmouse_new.exe", temp_dir);
    new_exe[MAX_PATH - 1] = L'\0';

    if (!winhttp_download_file(info->download_url, new_exe)) {
        return false;
    }

    wchar_t bat_path[MAX_PATH];
    _snwprintf(bat_path, MAX_PATH, L"%lscrossmouse_ota.bat", temp_dir);
    bat_path[MAX_PATH - 1] = L'\0';

    FILE *fp = _wfopen(bat_path, L"w");
    if (!fp) return false;
    fprintf(fp,
            "@echo off\r\n"
            "ping 127.0.0.1 -n 3 > nul\r\n"
            "move /y \"%ls\" \"%ls\"\r\n"
            "start \"\" \"%ls\"\r\n"
            "del \"%%~f0\"\r\n",
            new_exe, cur_exe, cur_exe);
    fclose(fp);

    HINSTANCE r = ShellExecuteW(NULL, L"open", bat_path, NULL, NULL, SW_HIDE);
    return ((INT_PTR)r > 32);
}

#endif /* _WIN32 */

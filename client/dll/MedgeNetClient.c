/* Patches Mirror's Edge in memory after MedgeNetLauncher injects this DLL. */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../MedgeNetVersion.h"

#pragma comment(lib, "kernel32.lib")
int _fltused = 0;

void *__cdecl memcpy(void *dst, const void *src, size_t len)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (len--) *d++ = *s++;
    return dst;
}

void *__cdecl memset(void *dst, int value, size_t len)
{
    unsigned char *d = (unsigned char *)dst;
    while (len--) *d++ = (unsigned char)value;
    return dst;
}

/* ── Configuration ─────────────────────────────────────────────────── */

#define INI_SECTION "Server"
#define INI_FILE    "MedgeNetClient.ini"
#define LOG_FILE    "MedgeNetClient.log"

#define DEFAULT_HOST "127.0.0.1"
#define DEFAULT_HTTP_PORT 80

#define MAX_HOST_LEN 64
#define MAX_URL_LEN 1024

static char g_host[MAX_HOST_LEN];
static int  g_http_port;
static char g_ini_path[MAX_PATH];
static char g_log_path[MAX_PATH];
static HINSTANCE g_module_instance;

/* ── Executable Profiles (image base 0x400000) ─────────────────────── */

typedef struct MedgeNetExeProfile {
    const char *name;
    const char *drm_section;
    unsigned long proto_http_set_secure;
    unsigned long proto_http_secure_flag;
    unsigned long proto_http_get;
    unsigned long proto_http_request;
    unsigned long proto_http_update;
    unsigned long fesl_push_hostname;
    unsigned long fesl_hostname_str;
    unsigned long fesl_packet_default;
    unsigned long fesl_load_paddr;
    unsigned long fesl_conn_vtable_tick;
    unsigned long fesl_conn_update;
    unsigned long process_tick;
    unsigned long g_network_obj;
    unsigned long proto_ssl_update;
    unsigned long locker_callback_func_slot;
    unsigned long locker_callback_userdata_slot;
    unsigned long locker_callback_expected_func;
    unsigned long fesl_session_global;
    unsigned long put_parse_branch_patch;
    unsigned long submit_txn_busy_guard;
    const unsigned char *expect_set_secure;
    unsigned int expect_set_secure_len;
    const unsigned char *expect_secure_flag;
    unsigned int expect_secure_flag_len;
    const unsigned char *expect_push_host;
    unsigned int expect_push_host_len;
    const unsigned char *expect_load_paddr;
    unsigned int expect_load_paddr_len;
    const unsigned char *expect_fesl_packet_default;
    unsigned int expect_fesl_packet_default_len;
    const unsigned char *expect_process_tick;
    unsigned int expect_process_tick_len;
    const unsigned char *expect_proto_http_get;
    unsigned int expect_proto_http_get_len;
    const unsigned char *expect_proto_http_request;
    unsigned int expect_proto_http_request_len;
} MedgeNetExeProfile;

static const MedgeNetExeProfile *g_profile;

/* install_process_tick_hook copies ProcessTick's first 7 bytes into g_pt_trampoline:
 *   8B 41 C4           mov eax, [ecx-0x3C]
 *   D9 44 24 04        fld dword ptr [esp+4]
 */
static const unsigned char EXPECT_PROCESS_TICK[] = {
    0x8B, 0x41, 0xC4, 0xD9, 0x44, 0x24, 0x04
};

static const unsigned char EXPECT_SET_SECURE[]  = {
    0x8B, 0x4C, 0x24, 0x04, 0x33, 0xC0, 0x83, 0x7C
};
static const unsigned char EXPECT_SECURE_FLAG[] = {
    0x83, 0xC7, 0x01, 0x85, 0xED, 0x75, 0x0F, 0x8B
};
static const unsigned char EXPECT_PUSH_HOST_GOG[] = {
    0x68, 0x80, 0x83, 0xD8, 0x01
};
static const unsigned char EXPECT_PUSH_HOST_RETAIL[] = {
    0x68, 0x40, 0xA4, 0xD8, 0x01
};
static const unsigned char EXPECT_PUSH_HOST_DLC[] = {
    0x68, 0xD0, 0x0A, 0xD9, 0x01
};
static const unsigned char EXPECT_LOAD_PADDR[]  = { 0x8B, 0x40, 0x04, 0x0F, 0xB7, 0xC9 };
static const unsigned char EXPECT_FESL_PACKET_DEFAULT[] = {
    0xC7, 0x47, 0x0C, 0xA0, 0x1F, 0x00, 0x00
};
static const unsigned char EXPECT_PROTO_HTTP_GET[] = {
    0x8B, 0x4C, 0x24, 0x08, 0x33, 0xC0
};
static const unsigned char EXPECT_PROTO_HTTP_REQUEST[] = {
    0x8B, 0x4C, 0x24, 0x10, 0x8B, 0x44, 0x24, 0x04
};

static const unsigned char PATCH_SET_SECURE[]  = { 0xC3 };
static const unsigned char PATCH_SECURE_FLAG[] = { 0x31, 0xFF, 0x90 };
static const unsigned char PATCH_FESL_PACKET_DEFAULT[] = {
    0xC7, 0x47, 0x0C, 0x00, 0x00, 0x01, 0x00
};

/* GOG also matches Steam and EA App executables, so it must come after them. */
static const MedgeNetExeProfile g_profiles[] = {
    {
        "Steam",
        ".bind",
        0x01664300, 0x0165E076, 0x0165E6D0, 0x0165E6F0,
        0x0165ED40, 0x015B9648, 0x01D88380, 0x015CCFD3,
        0x015B9640, 0x01D88368, 0x015B9680, 0x011C8DC0,
        0x0206E3F0, 0x01664380, 0x0206E4D0, 0x0206E4D4,
        0x0165D120, 0x0206E414, 0x0165CE47, 0x015E97BD,
        EXPECT_SET_SECURE, sizeof(EXPECT_SET_SECURE),
        EXPECT_SECURE_FLAG, sizeof(EXPECT_SECURE_FLAG),
        EXPECT_PUSH_HOST_GOG, sizeof(EXPECT_PUSH_HOST_GOG),
        EXPECT_LOAD_PADDR, sizeof(EXPECT_LOAD_PADDR),
        EXPECT_FESL_PACKET_DEFAULT, sizeof(EXPECT_FESL_PACKET_DEFAULT),
        EXPECT_PROCESS_TICK, sizeof(EXPECT_PROCESS_TICK)
        , EXPECT_PROTO_HTTP_GET, sizeof(EXPECT_PROTO_HTTP_GET),
        EXPECT_PROTO_HTTP_REQUEST, sizeof(EXPECT_PROTO_HTTP_REQUEST)
    },
    {
        "EA App",
        ".ooa",
        0x01664300, 0x0165E076, 0x0165E6D0, 0x0165E6F0,
        0x0165ED40, 0x015B9648, 0x01D88380, 0x015CCFD3,
        0x015B9640, 0x01D88368, 0x015B9680, 0x011C8DC0,
        0x0206E3F0, 0x01664380, 0x0206E4D0, 0x0206E4D4,
        0x0165D120, 0x0206E414, 0x0165CE47, 0x015E97BD,
        EXPECT_SET_SECURE, sizeof(EXPECT_SET_SECURE),
        EXPECT_SECURE_FLAG, sizeof(EXPECT_SECURE_FLAG),
        EXPECT_PUSH_HOST_GOG, sizeof(EXPECT_PUSH_HOST_GOG),
        EXPECT_LOAD_PADDR, sizeof(EXPECT_LOAD_PADDR),
        EXPECT_FESL_PACKET_DEFAULT, sizeof(EXPECT_FESL_PACKET_DEFAULT),
        EXPECT_PROCESS_TICK, sizeof(EXPECT_PROCESS_TICK)
        , EXPECT_PROTO_HTTP_GET, sizeof(EXPECT_PROTO_HTTP_GET),
        EXPECT_PROTO_HTTP_REQUEST, sizeof(EXPECT_PROTO_HTTP_REQUEST)
    },
    {
        "GOG",
        NULL,
        0x01664300, 0x0165E076, 0x0165E6D0, 0x0165E6F0,
        0x0165ED40, 0x015B9648, 0x01D88380, 0x015CCFD3,
        0x015B9640, 0x01D88368, 0x015B9680, 0x011C8DC0,
        0x0206E3F0, 0x01664380, 0x0206E4D0, 0x0206E4D4,
        0x0165D120, 0x0206E414, 0x0165CE47, 0x015E97BD,
        EXPECT_SET_SECURE, sizeof(EXPECT_SET_SECURE),
        EXPECT_SECURE_FLAG, sizeof(EXPECT_SECURE_FLAG),
        EXPECT_PUSH_HOST_GOG, sizeof(EXPECT_PUSH_HOST_GOG),
        EXPECT_LOAD_PADDR, sizeof(EXPECT_LOAD_PADDR),
        EXPECT_FESL_PACKET_DEFAULT, sizeof(EXPECT_FESL_PACKET_DEFAULT),
        EXPECT_PROCESS_TICK, sizeof(EXPECT_PROCESS_TICK)
        , EXPECT_PROTO_HTTP_GET, sizeof(EXPECT_PROTO_HTTP_GET),
        EXPECT_PROTO_HTTP_REQUEST, sizeof(EXPECT_PROTO_HTTP_REQUEST)
    },
    {
        "Retail",
        NULL,
        0x01665FE0, 0x0165FD56, 0x016603B0, 0x016603D0,
        0x01660A20, 0x015BB328, 0x01D8A440, 0x015CECB3,
        0x015BB320, 0x01D8A428, 0x015BB360, 0x011C9BD0,
        0x02087630, 0x01666060, 0x02087710, 0x02087714,
        0x0165EE00, 0x02087654, 0x0165EB27, 0x015EB49D,
        EXPECT_SET_SECURE, sizeof(EXPECT_SET_SECURE),
        EXPECT_SECURE_FLAG, sizeof(EXPECT_SECURE_FLAG),
        EXPECT_PUSH_HOST_RETAIL, sizeof(EXPECT_PUSH_HOST_RETAIL),
        EXPECT_LOAD_PADDR, sizeof(EXPECT_LOAD_PADDR),
        EXPECT_FESL_PACKET_DEFAULT, sizeof(EXPECT_FESL_PACKET_DEFAULT),
        EXPECT_PROCESS_TICK, sizeof(EXPECT_PROCESS_TICK)
        , EXPECT_PROTO_HTTP_GET, sizeof(EXPECT_PROTO_HTTP_GET),
        EXPECT_PROTO_HTTP_REQUEST, sizeof(EXPECT_PROTO_HTTP_REQUEST)
    },
    {
        "DLC Retail",
        NULL,
        0x0166A440, 0x016641B6, 0x01664810, 0x01664830,
        0x01664E80, 0x015BF788, 0x01D90AD0, 0x015D3113,
        0x015BF780, 0x01D90AB8, 0x015BF7C0, 0x011CC780,
        0x0208E750, 0x0166A4C0, 0x0208E830, 0x0208E834,
        0x01663260, 0x0208E774, 0x01662F87, 0x015EF8FD,
        EXPECT_SET_SECURE, sizeof(EXPECT_SET_SECURE),
        EXPECT_SECURE_FLAG, sizeof(EXPECT_SECURE_FLAG),
        EXPECT_PUSH_HOST_DLC, sizeof(EXPECT_PUSH_HOST_DLC),
        EXPECT_LOAD_PADDR, sizeof(EXPECT_LOAD_PADDR),
        EXPECT_FESL_PACKET_DEFAULT, sizeof(EXPECT_FESL_PACKET_DEFAULT),
        EXPECT_PROCESS_TICK, sizeof(EXPECT_PROCESS_TICK)
        , EXPECT_PROTO_HTTP_GET, sizeof(EXPECT_PROTO_HTTP_GET),
        EXPECT_PROTO_HTTP_REQUEST, sizeof(EXPECT_PROTO_HTTP_REQUEST)
    }
};

/* ── Logging ───────────────────────────────────────────────────────── */

static HANDLE g_log = INVALID_HANDLE_VALUE;
static unsigned int g_patch_failures;
static unsigned int g_patch_skips;

static void log_open(void)
{
    g_log = CreateFileA(g_log_path, GENERIC_WRITE, FILE_SHARE_READ,
                        NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

static void log_str(const char *s)
{
    DWORD n;
    const char *p = s;
    if (g_log == INVALID_HANDLE_VALUE) return;
    while (*p) p++;
    WriteFile(g_log, s, (DWORD)(p - s), &n, NULL);
}

static void log_hex(unsigned long v)
{
    char buf[11];
    const char hex[] = "0123456789ABCDEF";
    buf[0] = '0'; buf[1] = 'x';
    buf[2] = hex[(v >> 28) & 0xF]; buf[3] = hex[(v >> 24) & 0xF];
    buf[4] = hex[(v >> 20) & 0xF]; buf[5] = hex[(v >> 16) & 0xF];
    buf[6] = hex[(v >> 12) & 0xF]; buf[7] = hex[(v >>  8) & 0xF];
    buf[8] = hex[(v >>  4) & 0xF]; buf[9] = hex[v & 0xF];
    buf[10] = '\0';
    log_str(buf);
}

static void log_dec_ulong(unsigned long v)
{
    char buf[16];
    int i = 0, j;
    if (v == 0) {
        log_str("0");
        return;
    }
    while (v > 0 && i < (int)sizeof(buf) - 1) {
        buf[i++] = (char)('0' + (v % 10));
        v /= 10;
    }
    for (j = i - 1; j >= 0; j--) {
        char c[2];
        c[0] = buf[j];
        c[1] = '\0';
        log_str(c);
    }
}

/* Logs [FAIL] and [SKIP] results and ignores [OK], which the summary line covers. */
static void log_line(const char *status, const char *name, unsigned long addr)
{
    if (status[1] == 'F') {
        g_patch_failures++;
        log_str("[FAIL] ");
    } else if (status[1] == 'S') {
        g_patch_skips++;
        log_str("[SKIP] ");
    } else {
        return;
    }
    log_str(name);
    log_str(" @ ");
    log_hex(addr);
    log_str("\r\n");
}

static void log_close(void)
{
    if (g_log != INVALID_HANDLE_VALUE) {
        FlushFileBuffers(g_log);
        CloseHandle(g_log);
    }
    g_log = INVALID_HANDLE_VALUE;
}

/* ── Helpers ───────────────────────────────────────────────────────── */

static void build_paths(void)
{
    char dir[MAX_PATH];
    char *slash, *p;

    GetModuleFileNameA(g_module_instance, dir, MAX_PATH);
    slash = dir;
    for (p = dir; *p; p++) {
        if (*p == '\\' || *p == '/') slash = p;
    }
    slash[1] = '\0';

    p = g_ini_path;
    { const char *s = dir; while (*s) *p++ = *s++; }
    { const char *s = INI_FILE; while (*s) *p++ = *s++; }
    *p = '\0';

    p = g_log_path;
    { const char *s = dir; while (*s) *p++ = *s++; }
    { const char *s = LOG_FILE; while (*s) *p++ = *s++; }
    *p = '\0';
}

static int verify_bytes(unsigned long addr, const unsigned char *expect, unsigned int len)
{
    const unsigned char *p = (const unsigned char *)addr;
    unsigned int i;
    if (IsBadReadPtr((void *)addr, len)) return 0;
    for (i = 0; i < len; i++) {
        if (p[i] != expect[i]) return 0;
    }
    return 1;
}

static int patch_bytes(unsigned long addr, const unsigned char *data, unsigned int len)
{
    DWORD old;
    unsigned int i;
    if (!VirtualProtect((void *)addr, len, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    for (i = 0; i < len; i++)
        ((volatile unsigned char *)addr)[i] = data[i];
    VirtualProtect((void *)addr, len, old, &old);
    return 1;
}

static IMAGE_NT_HEADERS *module_nt_headers(void)
{
    unsigned char *base = (unsigned char *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS *nt;

    if (!base || IsBadReadPtr(base, sizeof(IMAGE_DOS_HEADER)))
        return NULL;

    dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE)
        return NULL;

    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (IsBadReadPtr(nt, sizeof(IMAGE_NT_HEADERS)) ||
        nt->Signature != IMAGE_NT_SIGNATURE)
        return NULL;

    return nt;
}

static int module_has_section(const char *name)
{
    IMAGE_NT_HEADERS *nt = module_nt_headers();
    IMAGE_SECTION_HEADER *section;
    unsigned int count, i, j;

    if (!nt)
        return 0;

    section = IMAGE_FIRST_SECTION(nt);
    count = nt->FileHeader.NumberOfSections;
    if (IsBadReadPtr(section, count * sizeof(IMAGE_SECTION_HEADER)))
        return 0;

    for (i = 0; i < count; i++, section++) {
        for (j = 0; j < IMAGE_SIZEOF_SHORT_NAME && name[j]; j++) {
            if (section->Name[j] != (BYTE)name[j])
                break;
        }
        if (!name[j] && (j == IMAGE_SIZEOF_SHORT_NAME || !section->Name[j]))
            return 1;
    }
    return 0;
}

static int verify_anchor(const char *name, unsigned long addr,
                         const unsigned char *expect, unsigned int len, int log_mismatches)
{
    if (verify_bytes(addr, expect, len))
        return 1;
    if (log_mismatches) {
        log_str("       ");
        log_str(name);
        log_str(" @ ");
        log_hex(addr);
        log_str("\r\n");
    }
    return 0;
}

static int verify_profile_anchors(const MedgeNetExeProfile *profile, int log_mismatches)
{
    int ok = 1;

    ok &= verify_anchor("ProtoHttpSetSecure", profile->proto_http_set_secure,
                        profile->expect_set_secure, profile->expect_set_secure_len,
                        log_mismatches);
    ok &= verify_anchor("ProtoHttp secure flag", profile->proto_http_secure_flag,
                        profile->expect_secure_flag, profile->expect_secure_flag_len,
                        log_mismatches);
    ok &= verify_anchor("FESL hostname push", profile->fesl_push_hostname,
                        profile->expect_push_host, profile->expect_push_host_len,
                        log_mismatches);
    ok &= verify_anchor("FESL pAddr load", profile->fesl_load_paddr,
                        profile->expect_load_paddr, profile->expect_load_paddr_len,
                        log_mismatches);
    ok &= verify_anchor("ProcessTick", profile->process_tick,
                        profile->expect_process_tick, profile->expect_process_tick_len,
                        log_mismatches);
    ok &= verify_anchor("ProtoHttpGet", profile->proto_http_get,
                        profile->expect_proto_http_get, profile->expect_proto_http_get_len,
                        log_mismatches);
    ok &= verify_anchor("ProtoHttpRequest", profile->proto_http_request,
                        profile->expect_proto_http_request, profile->expect_proto_http_request_len,
                        log_mismatches);
    return ok;
}

static const MedgeNetExeProfile *find_exe_profile(void)
{
    const MedgeNetExeProfile *partial = NULL;
    unsigned int i;

    for (i = 0; i < sizeof(g_profiles) / sizeof(g_profiles[0]); i++) {
        const MedgeNetExeProfile *profile = &g_profiles[i];
        if (profile->drm_section && !module_has_section(profile->drm_section))
            continue;
        if (verify_profile_anchors(profile, 0))
            return profile;

        /* The hostname push holds the address of this build's fesl.ea.com string,
         * so it identifies the build even when other anchors differ. */
        if (!partial && verify_bytes(profile->fesl_push_hostname, profile->expect_push_host,
                                     profile->expect_push_host_len))
            partial = profile;
    }

    if (partial) {
        log_str("\r\nProfile: ");
        log_str(partial->name);
        log_str(", but its code differs from the stock game at:\r\n");
        verify_profile_anchors(partial, 1);
    }
    return NULL;
}

static int write_jump_patch(unsigned long addr, void *target, unsigned int patch_len)
{
    unsigned char patch[16];
    unsigned int i;
    long rel;

    if (patch_len < 5 || patch_len > sizeof(patch))
        return 0;

    rel = (long)((unsigned long)target - (addr + 5));
    patch[0] = 0xE9;
    patch[1] = (unsigned char)(rel & 0xFF);
    patch[2] = (unsigned char)((rel >> 8) & 0xFF);
    patch[3] = (unsigned char)((rel >> 16) & 0xFF);
    patch[4] = (unsigned char)((rel >> 24) & 0xFF);
    for (i = 5; i < patch_len; i++)
        patch[i] = 0x90;

    return patch_bytes(addr, patch, patch_len);
}

static unsigned int cstr_len(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (unsigned int)(p - s);
}

static unsigned long module_image_size(void)
{
    IMAGE_NT_HEADERS *nt = module_nt_headers();
    return nt ? nt->OptionalHeader.SizeOfImage : 0;
}

static unsigned long find_module_pattern(const unsigned char *pattern, const char *mask)
{
    unsigned char *base = (unsigned char *)GetModuleHandleA(NULL);
    unsigned long size = module_image_size();
    unsigned int len = cstr_len(mask);
    unsigned long i;

    if (!base || size == 0 || len == 0 || size < len)
        return 0;

    for (i = 0; i <= size - len; i++) {
        unsigned int j;
        for (j = 0; j < len; j++) {
            if (mask[j] == 'x' && base[i + j] != pattern[j])
                break;
        }
        if (j == len)
            return (unsigned long)(base + i);
    }
    return 0;
}

static int install_trampoline_raw(unsigned long addr, unsigned int stolen_len,
                                  unsigned char *trampoline, void *detour)
{
    DWORD old;
    unsigned int i;
    long rel;

    if (!addr || stolen_len < 5 || stolen_len > 24)
        return 0;

    for (i = 0; i < stolen_len; i++)
        trampoline[i] = ((unsigned char *)addr)[i];

    trampoline[stolen_len] = 0xE9;
    rel = (long)((addr + stolen_len) - ((unsigned long)&trampoline[stolen_len] + 5));
    trampoline[stolen_len + 1] = (unsigned char)(rel & 0xFF);
    trampoline[stolen_len + 2] = (unsigned char)((rel >> 8) & 0xFF);
    trampoline[stolen_len + 3] = (unsigned char)((rel >> 16) & 0xFF);
    trampoline[stolen_len + 4] = (unsigned char)((rel >> 24) & 0xFF);

    if (!VirtualProtect((void *)trampoline, stolen_len + 5,
                        PAGE_EXECUTE_READWRITE, &old))
        return 0;

    return write_jump_patch(addr, detour, stolen_len);
}

static int install_trampoline(unsigned long addr, const unsigned char *expect,
                              unsigned int stolen_len, unsigned char *trampoline,
                              void *detour)
{
    DWORD old;
    unsigned int i;
    long rel;

    if (!verify_bytes(addr, expect, stolen_len))
        return 0;

    for (i = 0; i < stolen_len; i++)
        trampoline[i] = ((unsigned char *)addr)[i];

    trampoline[stolen_len] = 0xE9;
    rel = (long)((addr + stolen_len) - ((unsigned long)&trampoline[stolen_len] + 5));
    trampoline[stolen_len + 1] = (unsigned char)(rel & 0xFF);
    trampoline[stolen_len + 2] = (unsigned char)((rel >> 8) & 0xFF);
    trampoline[stolen_len + 3] = (unsigned char)((rel >> 16) & 0xFF);
    trampoline[stolen_len + 4] = (unsigned char)((rel >> 24) & 0xFF);

    if (!VirtualProtect((void *)trampoline, stolen_len + 5,
                        PAGE_EXECUTE_READWRITE, &old))
        return 0;

    return write_jump_patch(addr, detour, stolen_len);
}

static void log_reopen(void);

/* ── RestartLevel Race Fix ─────────────────────────────────────────── */

#define UE_OBJECT_OUTER_OFFSET       0x28
#define UE_OBJECT_NAME_OFFSET        0x2C
#define UE_OBJECT_CLASS_OFFSET       0x34
#define UE_ACTOR_WORLDINFO_OFFSET    0x9C
#define UE_WORLDINFO_GAME_OFFSET     0x0CC4
#define UE_FNAME_ENTRY_WIDE_OFFSET   0x10
#define UE_PROCESS_EVENT_STOLEN_LEN  9  /* The je at +11 would jump relative to the trampoline. */
#define UE_MAX_OBJECT_SCAN           500000

typedef struct UEArray {
    void *data;
    int count;
    int max;
} UEArray;

typedef struct UEFName {
    int index;
    int number;
} UEFName;

typedef struct UEObject UEObject;
typedef struct UEFunction UEFunction;

static UEArray *g_ue_names;
static UEArray *g_ue_objects;
static UEFunction *g_ue_fn_restart_level;
static UEFunction *g_ue_fn_restart_race;
static unsigned char g_process_event_trampoline[32];
static unsigned long g_process_event_trampoline_addr;
static volatile LONG g_restart_fix_in_process_event;
static volatile unsigned long g_restart_fix_intercepts;
static volatile unsigned long g_restart_fix_resolve_attempts;

static int call_original_process_event(UEObject *object, UEFunction *function,
                                       void *params, void *result)
{
    int ret_value;
    __asm {
        mov  ecx, object
        push result
        push params
        push function
        call dword ptr [g_process_event_trampoline_addr]
        mov  ret_value, eax
    }
    return ret_value;
}

static int ue_array_valid(UEArray *array)
{
    if (!array || IsBadReadPtr(array, sizeof(UEArray)))
        return 0;
    if (array->count < 0 || array->count > UE_MAX_OBJECT_SCAN)
        return 0;
    if (array->max < array->count)
        return 0;
    if (array->count > 0 && (!array->data || IsBadReadPtr(array->data, array->count * 4)))
        return 0;
    return 1;
}

static void *ue_object_field(UEObject *object, unsigned long offset)
{
    if (!object || IsBadReadPtr((void *)((unsigned char *)object + offset), 4))
        return 0;
    return *(void **)((unsigned char *)object + offset);
}

static UEFName *ue_object_fname(UEObject *object)
{
    if (!object || IsBadReadPtr((void *)((unsigned char *)object + UE_OBJECT_NAME_OFFSET), sizeof(UEFName)))
        return 0;
    return (UEFName *)((unsigned char *)object + UE_OBJECT_NAME_OFFSET);
}

static int ue_wide_name_equals_ascii(const wchar_t *wide, const char *ascii)
{
    if (!wide || !ascii || IsBadReadPtr(wide, sizeof(wchar_t)))
        return 0;

    while (*ascii) {
        if (IsBadReadPtr(wide, sizeof(wchar_t)))
            return 0;
        if (*wide != (wchar_t)*ascii)
            return 0;
        wide++;
        ascii++;
    }

    if (IsBadReadPtr(wide, sizeof(wchar_t)))
        return 0;
    return *wide == 0;
}

static int ue_fname_equals_ascii(UEFName *name, const char *ascii)
{
    void **names_data;
    void *entry;
    wchar_t *wide_name;

    if (!ue_array_valid(g_ue_names) || !name || name->index < 0 ||
        name->index >= g_ue_names->count)
        return 0;

    names_data = (void **)g_ue_names->data;
    entry = names_data[name->index];
    if (!entry || IsBadReadPtr(entry, UE_FNAME_ENTRY_WIDE_OFFSET + sizeof(wchar_t)))
        return 0;

    wide_name = (wchar_t *)((unsigned char *)entry + UE_FNAME_ENTRY_WIDE_OFFSET);
    return ue_wide_name_equals_ascii(wide_name, ascii);
}

static int ue_object_name_equals(UEObject *object, const char *name)
{
    UEFName *fname = ue_object_fname(object);
    return fname && ue_fname_equals_ascii(fname, name);
}

static int ue_object_class_name_equals(UEObject *object, const char *class_name)
{
    UEObject *class_object = (UEObject *)ue_object_field(object, UE_OBJECT_CLASS_OFFSET);
    return class_object && ue_object_name_equals(class_object, class_name);
}

static UEObject *ue_object_outer(UEObject *object)
{
    return (UEObject *)ue_object_field(object, UE_OBJECT_OUTER_OFFSET);
}

static UEFunction *ue_find_function(const char *package_name,
                                    const char *class_name,
                                    const char *function_name)
{
    void **objects_data;
    int i;

    if (!ue_array_valid(g_ue_objects))
        return 0;

    objects_data = (void **)g_ue_objects->data;
    for (i = 0; i < g_ue_objects->count; i++) {
        UEObject *object = (UEObject *)objects_data[i];
        UEObject *outer_class;
        UEObject *outer_package;

        if (!object || IsBadReadPtr(object, UE_OBJECT_CLASS_OFFSET + 4))
            continue;
        if (!ue_object_class_name_equals(object, "Function"))
            continue;
        if (!ue_object_name_equals(object, function_name))
            continue;

        outer_class = ue_object_outer(object);
        outer_package = ue_object_outer(outer_class);
        if (!outer_class || !outer_package)
            continue;
        if (!ue_object_name_equals(outer_class, class_name))
            continue;
        if (!ue_object_name_equals(outer_package, package_name))
            continue;

        return (UEFunction *)object;
    }
    return 0;
}

static int ue_resolve_restart_functions(void)
{
    if ((!g_ue_fn_restart_level || !g_ue_fn_restart_race) &&
        g_restart_fix_resolve_attempts > 0 &&
        (g_restart_fix_resolve_attempts & 0xFF) != 0)
    {
        g_restart_fix_resolve_attempts++;
        return 0;
    }

    g_restart_fix_resolve_attempts++;

    if (!g_ue_fn_restart_level)
        g_ue_fn_restart_level =
            ue_find_function("Engine", "PlayerController", "RestartLevel");
    if (!g_ue_fn_restart_race)
        g_ue_fn_restart_race =
            ue_find_function("TdGame", "TdSPLevelRace", "RestartRace");

    return g_ue_fn_restart_level && g_ue_fn_restart_race;
}

static UEObject *ue_current_level_race_game(UEObject *controller)
{
    UEObject *world;
    UEObject *game;

    if (!controller ||
        IsBadReadPtr((void *)((unsigned char *)controller + UE_ACTOR_WORLDINFO_OFFSET), 4))
        return 0;

    world = *(UEObject **)((unsigned char *)controller + UE_ACTOR_WORLDINFO_OFFSET);
    if (!world ||
        IsBadReadPtr((void *)((unsigned char *)world + UE_WORLDINFO_GAME_OFFSET), 4))
        return 0;

    game = *(UEObject **)((unsigned char *)world + UE_WORLDINFO_GAME_OFFSET);
    if (!game || !ue_object_class_name_equals(game, "TdSPLevelRace"))
        return 0;

    return game;
}

static void log_restart_fix_first_intercept(void)
{
    log_reopen();
    log_str("[OK]   RestartLevel redirected to TdSPLevelRace.RestartRace\r\n");
    log_close();
}

static int __fastcall detour_ProcessEvent(UEObject *object, void *edx,
                                          UEFunction *function,
                                          void *params, void *result)
{
    UEObject *race_game;
    unsigned char empty_params[4] = { 0, 0, 0, 0 };
    int ret_value;

    (void)edx;

    if (InterlockedCompareExchange(&g_restart_fix_in_process_event, 1, 0) == 0)
    {
        if (ue_resolve_restart_functions() && function == g_ue_fn_restart_level) {
            race_game = ue_current_level_race_game(object);
            if (race_game) {
                g_restart_fix_intercepts++;
                if (g_restart_fix_intercepts == 1)
                    log_restart_fix_first_intercept();

                ret_value = call_original_process_event(
                    race_game, g_ue_fn_restart_race, empty_params, result);
                InterlockedExchange(&g_restart_fix_in_process_event, 0);
                return ret_value;
            }
        }
        InterlockedExchange(&g_restart_fix_in_process_event, 0);
    }

    return call_original_process_event(object, function, params, result);
}

/* Each pattern must also match the Retail and DLC executables,
 * whose code differs from GOG and Steam in places. */
static int install_restartlevel_race_fix(void)
{
    unsigned long gnames_site;
    unsigned long gobjects_site;
    unsigned long process_event_site;

    gnames_site = find_module_pattern(
        (const unsigned char *)"\x8B\x0D\x00\x00\x00\x00\x8B\x84\x24\x00\x00\x00\x00\x8B\x04\x81",
        "xx????xxx????xxx");
    if (!gnames_site) {
        log_line("[SKIP] ", "RestartLevel race fix GNames pattern", 0);
        return 0;
    }
    g_ue_names = *(UEArray **)(gnames_site + 2);

    gobjects_site = find_module_pattern(
        (const unsigned char *)"\xA1\x00\x00\x00\x00\x8B\x04\x88\x3B\xC7\x74\x0F",
        "x????xxxxxxx");
    if (!gobjects_site) {
        log_line("[SKIP] ", "RestartLevel race fix GObjects pattern", 0);
        return 0;
    }
    g_ue_objects = *(UEArray **)(gobjects_site + 1);

    if (!ue_array_valid(g_ue_names) || !ue_array_valid(g_ue_objects)) {
        log_line("[SKIP] ", "RestartLevel race fix reflection globals", 0);
        return 0;
    }

    process_event_site = find_module_pattern(
        (const unsigned char *)"\x56\x8B\xF1\x8B\x0D\x00\x00\x00\x00\x85\xC9\x74\x09",
        "xxxxx????xxxx");
    if (!process_event_site) {
        log_line("[SKIP] ", "RestartLevel race fix ProcessEvent pattern", 0);
        return 0;
    }

    if (!install_trampoline_raw(process_event_site, UE_PROCESS_EVENT_STOLEN_LEN,
                                g_process_event_trampoline, detour_ProcessEvent)) {
        log_line("[FAIL] ", "Hook ProcessEvent for RestartLevel race fix",
                 process_event_site);
        return 0;
    }
    g_process_event_trampoline_addr = (unsigned long)&g_process_event_trampoline[0];

    log_str("[OK]   Hook ProcessEvent for RestartLevel race fix @ ");
    log_hex(process_event_site);
    log_str("\r\n");
    ue_resolve_restart_functions();
    return 1;
}

/* ── Account Creation Login Fix ────────────────────────────────────── */

/* Unless this flag is set, FESL's login state sends the save file's remembered login
 * instead of the credentials it was given, then logs into the remembered persona.
 * The game only sets it when the player chooses to log in after a failed automatic login,
 * and clears it when the connection closes. */
#define FESL_INTERACTIVE_LOGIN_OFFSET 0x12A

static unsigned char g_create_account_login_trampoline[16];
static unsigned long g_create_account_login_trampoline_addr;

__declspec(naked) static void detour_CreateAccountLogin(void)
{
    __asm {
        mov  byte ptr [ecx + FESL_INTERACTIVE_LOGIN_OFFSET], 1
        jmp  dword ptr [g_create_account_login_trampoline_addr]
    }
}

/* Hooks the end of NuAddAccount's success handler, which enters the login state
 * with the new credentials. ecx holds the FESL connection at the hooked instruction. */
static void install_create_account_login_fix(void)
{
    unsigned long site;

    site = find_module_pattern(
        (const unsigned char *)"\xC6\x84\x24\xB4\x00\x00\x00\x00\x88\x9C\x24\xB4\x04\x00\x00"
                               "\x8B\x11\x8B\x52\x04\x50\x6A\x07\xFF\xD2",
        "xxxxxxxxxxxxxxxxxxxxxxxxx");
    if (!site) {
        log_line("[SKIP] ", "Account creation login fix pattern", 0);
        return;
    }
    site += 15;  /* mov edx, [ecx] */

    g_create_account_login_trampoline_addr = (unsigned long)&g_create_account_login_trampoline[0];
    if (!install_trampoline_raw(site, 5, g_create_account_login_trampoline,
                                detour_CreateAccountLogin))
        log_line("[FAIL] ", "Hook account creation login", site);
}

/* ── Config ────────────────────────────────────────────────────────── */

static void read_config(void)
{
    char http_port_buf[16];

    GetPrivateProfileStringA(INI_SECTION, "Host", DEFAULT_HOST,
                             g_host, MAX_HOST_LEN, g_ini_path);

    GetPrivateProfileStringA(INI_SECTION, "HTTPPort", "80",
                             http_port_buf, sizeof(http_port_buf), g_ini_path);

    g_http_port = 0;
    { const char *p = http_port_buf; while (*p >= '0' && *p <= '9') { g_http_port = g_http_port * 10 + (*p - '0'); p++; } }
    if (g_http_port == 0) g_http_port = DEFAULT_HTTP_PORT;
}

static void log_reopen(void);

typedef int (__cdecl *ProtoHttpGet_t)(void *httpRef, const char *url, int headOnly);
typedef int (__cdecl *ProtoHttpRequest_t)(void *httpRef, const char *url,
                                          const void *body, int bodyLen, int doPut);

static unsigned char g_proto_http_get_trampoline[16];
static unsigned char g_proto_http_request_trampoline[16];
static ProtoHttpGet_t g_ProtoHttpGet = (ProtoHttpGet_t)g_proto_http_get_trampoline;
static ProtoHttpRequest_t g_ProtoHttpRequest = (ProtoHttpRequest_t)g_proto_http_request_trampoline;

static int str_starts_with(const char *value, const char *prefix)
{
    while (*prefix) {
        if (*value++ != *prefix++)
            return 0;
    }
    return 1;
}

static char *append_text(char *dst, char *end, const char *src)
{
    while (*src && dst < end)
        *dst++ = *src++;
    return dst;
}

static char *append_uint(char *dst, char *end, unsigned int value)
{
    char tmp[12];
    unsigned int n = 0, i;

    if (value == 0) {
        if (dst < end) *dst++ = '0';
        return dst;
    }

    while (value > 0 && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (value % 10));
        value /= 10;
    }
    for (i = 0; i < n && dst < end; i++)
        *dst++ = tmp[n - 1 - i];
    return dst;
}

static int rewrite_easo_url(const char *url, char *out, unsigned int out_len)
{
    const char *path;
    char *p, *end;

    if (!url || !out || out_len == 0)
        return 0;

    if (str_starts_with(url, "https://easo.ea.com"))
        path = url + 19;
    else if (str_starts_with(url, "http://easo.ea.com"))
        path = url + 18;
    else
        return 0;

    if (*path == '\0')
        path = "/";

    p = out;
    end = out + out_len - 1;
    p = append_text(p, end, "http://");
    p = append_text(p, end, g_host);
    if (g_http_port != 80) {
        if (p < end) *p++ = ':';
        p = append_uint(p, end, (unsigned int)g_http_port);
    }
    p = append_text(p, end, path);
    *p = '\0';

    return 1;
}

static int __cdecl detour_ProtoHttpGet(void *httpRef, const char *url, int headOnly)
{
    char rewritten[MAX_URL_LEN];
    if (rewrite_easo_url(url, rewritten, sizeof(rewritten))) {
        return g_ProtoHttpGet(httpRef, rewritten, headOnly);
    }
    return g_ProtoHttpGet(httpRef, url, headOnly);
}

static int __cdecl detour_ProtoHttpRequest(void *httpRef, const char *url,
                                           const void *body, int bodyLen, int doPut)
{
    char rewritten[MAX_URL_LEN];
    if (rewrite_easo_url(url, rewritten, sizeof(rewritten))) {
        return g_ProtoHttpRequest(httpRef, rewritten, body, bodyLen, doPut);
    }
    return g_ProtoHttpRequest(httpRef, url, body, bodyLen, doPut);
}

static void install_protohttp_url_hooks(void)
{
    int ok;
    const MedgeNetExeProfile *profile = g_profile;

    if (!profile)
        return;

    ok = install_trampoline(profile->proto_http_get, profile->expect_proto_http_get,
                            profile->expect_proto_http_get_len,
                            g_proto_http_get_trampoline,
                            detour_ProtoHttpGet);
    log_line(ok ? "[OK]   " : "[SKIP] ", "Hook ProtoHttpGet URL rewrite",
             profile->proto_http_get);

    ok = install_trampoline(profile->proto_http_request, profile->expect_proto_http_request,
                            profile->expect_proto_http_request_len,
                            g_proto_http_request_trampoline,
                            detour_ProtoHttpRequest);
    log_line(ok ? "[OK]   " : "[SKIP] ", "Hook ProtoHttpRequest URL rewrite",
             profile->proto_http_request);
}

/* ── ProcessTick Capture Hook ──────────────────────────────────────── */

/*
 * The UE3 tick loop pauses during loading,
 * but FeslConnection::Tick keeps running from a DirtySock timer.
 * detour_FeslConnUpdate calls ProcessTick from that timer when the main tick stalls,
 * so ghost uploads and stat writes that are in flight during a load still complete.
 * capture_ProcessTick records ProcessTick's this pointer during normal play for those calls.
 */

static volatile unsigned long g_process_tick_ecx = 0;
static volatile unsigned long g_pt_counter = 0;
static volatile long g_in_process_tick = 0;
static unsigned long g_orig_FeslConnUpdate_addr = 0;
static unsigned long g_network_obj_addr = 0;

typedef void (__cdecl *ProtoHttpUpdate_t)(void *httpRef);
static ProtoHttpUpdate_t g_ProtoHttpUpdate = (ProtoHttpUpdate_t)0;
typedef void (__cdecl *LockerCallback_t)(void *locker, int result, void *response, void *userData);

static void log_reopen(void);

static void tick_http_locker(void)
{
    unsigned long func, locker, httpHandle, httpState;
    const MedgeNetExeProfile *profile = g_profile;

    if (!profile)
        return;

    if (IsBadReadPtr((void *)profile->locker_callback_func_slot, 4)) return;
    func = *(unsigned long *)profile->locker_callback_func_slot;
    if (func != profile->locker_callback_expected_func) return;

    if (IsBadReadPtr((void *)profile->locker_callback_userdata_slot, 4)) return;
    locker = *(unsigned long *)profile->locker_callback_userdata_slot;
    if (!locker || IsBadReadPtr((void *)locker, 4)) return;

    httpHandle = *(unsigned long *)locker;
    if (!httpHandle || IsBadReadPtr((void *)(httpHandle + 0x44), 4)) return;

    httpState = *(unsigned long *)(httpHandle + 0x18);
    if (httpState <= 2) {
        *(unsigned long *)(httpHandle + 0x44) = 0;
    }

    g_ProtoHttpUpdate((void *)httpHandle);
}

static volatile unsigned long g_locker_prev_state = 0;

static void diag_locker_state(void)
{
    unsigned long locker, state;
    const MedgeNetExeProfile *profile = g_profile;

    if (!profile)
        return;

    if (IsBadReadPtr((void *)profile->locker_callback_userdata_slot, 4)) return;
    locker = *(unsigned long *)profile->locker_callback_userdata_slot;
    if (!locker || IsBadReadPtr((void *)(locker + 0x1DE30), 4)) return;

    state = *(unsigned long *)(locker + 0x1DE30);
    if (state == 0 && g_locker_prev_state != 0) {
        unsigned long err = 0, lastResult = 0;
        unsigned long callback = 0, userData = 0, responseData;
        if (!IsBadReadPtr((void *)(locker + 0x1DDEC), 4))
            err = *(unsigned long *)(locker + 0x1DDEC);
        if (!IsBadReadPtr((void *)(locker + 0x1DDE8), 4))
            lastResult = *(unsigned long *)(locker + 0x1DDE8);
        if (!IsBadReadPtr((void *)(locker + 0x1DDC4), 4))
            callback = *(unsigned long *)(locker + 0x1DDC4);
        if (!IsBadReadPtr((void *)(locker + 0x1DDC8), 4))
            userData = *(unsigned long *)(locker + 0x1DDC8);
        responseData = locker + 0x1DC1C;

        if (g_locker_prev_state == 5 && lastResult == 4 && callback &&
            !IsBadReadPtr((void *)callback, 1))
        {
            LockerCallback_t cb = (LockerCallback_t)callback;
            cb((void *)locker, 1, (void *)responseData, (void *)userData);
        }

        if (err != 0 || lastResult == 0xFFFFFFFF) {
            log_reopen();
            log_str("[WARN] FileLocker PUT completion");
            log_str(" result="); log_hex(lastResult);
            log_str(" err="); log_hex(err);
            log_str("\r\n");
            log_close();
        }

        g_locker_prev_state = 0;
        return;
    }
    g_locker_prev_state = state;
}

/* Holds ProcessTick's first 7 bytes and a jump to the rest of ProcessTick.
 * Bytes 12 to 15 hold its own address, which capture_ProcessTick jumps through. */
static unsigned char g_pt_trampoline[16];

__declspec(naked) static void capture_ProcessTick(void)
{
    __asm {
        mov  dword ptr [g_process_tick_ecx], ecx
        inc  dword ptr [g_pt_counter]
        jmp  dword ptr [g_pt_trampoline + 12]
    }
}

static int install_process_tick_hook(void)
{
    const MedgeNetExeProfile *profile = g_profile;
    unsigned long target;
    unsigned long capture_addr = (unsigned long)capture_ProcessTick;
    unsigned char jmp_patch[7];
    long rel;
    DWORD old;

    if (!profile)
        return 0;

    target = profile->process_tick;
    if (!verify_bytes(target, profile->expect_process_tick, profile->expect_process_tick_len))
        return 0;

    g_pt_trampoline[0]  = 0x8B;  /* mov eax, [ecx-0x3C] */
    g_pt_trampoline[1]  = 0x41;
    g_pt_trampoline[2]  = 0xC4;
    g_pt_trampoline[3]  = 0xD9;  /* fld dword ptr [esp+4] */
    g_pt_trampoline[4]  = 0x44;
    g_pt_trampoline[5]  = 0x24;
    g_pt_trampoline[6]  = 0x04;
    g_pt_trampoline[7]  = 0xE9;  /* jmp rel32 to ProcessTick + 7 */
    {
        unsigned long jmp_addr = (unsigned long)&g_pt_trampoline[7];
        long back_rel = (long)((target + 7) - (jmp_addr + 5));
        g_pt_trampoline[8]  = (unsigned char)(back_rel & 0xFF);
        g_pt_trampoline[9]  = (unsigned char)((back_rel >> 8) & 0xFF);
        g_pt_trampoline[10] = (unsigned char)((back_rel >> 16) & 0xFF);
        g_pt_trampoline[11] = (unsigned char)((back_rel >> 24) & 0xFF);
    }
    *(unsigned long *)&g_pt_trampoline[12] = (unsigned long)&g_pt_trampoline[0];

    if (!VirtualProtect((void *)g_pt_trampoline, sizeof(g_pt_trampoline),
                        PAGE_EXECUTE_READWRITE, &old))
        return 0;

    rel = (long)(capture_addr - (target + 5));
    jmp_patch[0] = 0xE9;
    jmp_patch[1] = (unsigned char)(rel & 0xFF);
    jmp_patch[2] = (unsigned char)((rel >> 8) & 0xFF);
    jmp_patch[3] = (unsigned char)((rel >> 16) & 0xFF);
    jmp_patch[4] = (unsigned char)((rel >> 24) & 0xFF);
    jmp_patch[5] = 0x90;
    jmp_patch[6] = 0x90;

    return patch_bytes(target, jmp_patch, 7);
}

/* ── FeslConnection::Tick Detour ───────────────────────────────────── */

/* Bit pattern of 0.016f, the delta time that detour_FeslConnUpdate passes to ProcessTick. */
#define FLOAT_16MS 0x3C83126F

/* capture_ProcessTick increments g_pt_counter on every ProcessTick.
 * When it stays unchanged for PT_STALE_THRESHOLD transport ticks (about half a second),
 * detour_FeslConnUpdate treats the main tick as paused and calls ProcessTick itself. */
static unsigned long g_pt_last_seen = 0;
static unsigned long g_pt_stale = 0;

#define PT_STALE_THRESHOLD 30

__declspec(naked) static void detour_FeslConnUpdate(void)
{
    __asm {
        push ebp
        mov  ebp, esp
        push esi
        mov  esi, ecx

        cmp  dword ptr [g_in_process_tick], 0
        jne  _reentrant

        /* Clear the GOSManager+0x1D4 busy flag, which stat reads leave at 4
         * and which stops GOSManager_SubmitTxn from running.
         * The ghost save callback submits stats from inside ProcessTick,
         * and this tick runs between frames, so the flag is clear by then. */
        mov  eax, dword ptr [g_network_obj_addr]
        mov  eax, [eax]
        test eax, eax
        jz   _skip_clear
        mov  byte ptr [eax + 0x1D4], 0
    _skip_clear:

        call tick_http_locker
        call diag_locker_state

        mov  eax, dword ptr [g_pt_counter]
        cmp  eax, dword ptr [g_pt_last_seen]
        je   _counter_stale
        mov  dword ptr [g_pt_last_seen], eax
        mov  dword ptr [g_pt_stale], 0
        jmp  _just_original
    _counter_stale:
        inc  dword ptr [g_pt_stale]
        cmp  dword ptr [g_pt_stale], PT_STALE_THRESHOLD
        jb   _just_original
        cmp  dword ptr [g_process_tick_ecx], 0
        je   _just_original

        mov  dword ptr [g_in_process_tick], 1
        push FLOAT_16MS
        mov  ecx, dword ptr [g_process_tick_ecx]
        call dword ptr [g_pt_trampoline + 12]
        add  esp, 4

        mov  dword ptr [g_in_process_tick], 0
        jmp  _done

    _just_original:
        push dword ptr [ebp+8]
        mov  ecx, esi
        call [g_orig_FeslConnUpdate_addr]
        jmp  _done

    _reentrant:
        push dword ptr [ebp+8]
        mov  ecx, esi
        call [g_orig_FeslConnUpdate_addr]

    _done:
        pop  esi
        pop  ebp
        ret  4
    }
}

/* ── Patches ───────────────────────────────────────────────────────── */

static void apply_patches(void)
{
    int ok;
    const MedgeNetExeProfile *profile = g_profile;

    if (!profile)
        return;

    /* Raise the FESL packet limit from 0x1FA0 to 0x10000.
     * FeslConn sizes its ProtoSSL buffers as this default plus 0x80,
     * and ProtoSSL checks received lengths against them, so both follow the new limit. */
    if (verify_bytes(profile->fesl_packet_default, profile->expect_fesl_packet_default,
                     profile->expect_fesl_packet_default_len)) {
        ok = patch_bytes(profile->fesl_packet_default, PATCH_FESL_PACKET_DEFAULT,
                         sizeof(PATCH_FESL_PACKET_DEFAULT));
        log_line(ok ? "[OK]   " : "[FAIL] ", "Raise FESL packet limit",
                 profile->fesl_packet_default);
    } else {
        log_line("[SKIP] ", "Raise FESL packet limit (verify failed)",
                 profile->fesl_packet_default);
    }

    /* Make ProtoHttpSetSecure return immediately, so ProtoHttp stays on plain HTTP. */
    if (verify_bytes(profile->proto_http_set_secure, profile->expect_set_secure,
                     profile->expect_set_secure_len)) {
        ok = patch_bytes(profile->proto_http_set_secure, PATCH_SET_SECURE,
                         sizeof(PATCH_SET_SECURE));
        log_line(ok ? "[OK]   " : "[FAIL] ", "NOP ProtoHttpSetSecure",
                 profile->proto_http_set_secure);
    } else {
        log_line("[SKIP] ", "NOP ProtoHttpSetSecure (verify failed)",
                 profile->proto_http_set_secure);
    }

    /* Force ProtoHttp's secure flag to 0. */
    if (verify_bytes(profile->proto_http_secure_flag, profile->expect_secure_flag,
                     profile->expect_secure_flag_len)) {
        ok = patch_bytes(profile->proto_http_secure_flag, PATCH_SECURE_FLAG,
                         sizeof(PATCH_SECURE_FLAG));
        log_line(ok ? "[OK]   " : "[FAIL] ", "Force secure=0",
                 profile->proto_http_secure_flag);
    } else {
        log_line("[SKIP] ", "Force secure=0 (verify failed)",
                 profile->proto_http_secure_flag);
    }

    install_protohttp_url_hooks();

    /* Point the pDefHost argument of ProtoSSL_Connect at g_host. */
    if (verify_bytes(profile->fesl_push_hostname, profile->expect_push_host,
                     profile->expect_push_host_len)) {
        unsigned char push_patch[5];
        unsigned long host_addr = (unsigned long)g_host;
        push_patch[0] = 0x68;
        push_patch[1] = (unsigned char)(host_addr & 0xFF);
        push_patch[2] = (unsigned char)((host_addr >> 8) & 0xFF);
        push_patch[3] = (unsigned char)((host_addr >> 16) & 0xFF);
        push_patch[4] = (unsigned char)((host_addr >> 24) & 0xFF);

        ok = patch_bytes(profile->fesl_push_hostname, push_patch, 5);
        log_line(ok ? "[OK]   " : "[FAIL] ", "Redirect FESL push",
                 profile->fesl_push_hostname);
    } else {
        log_line("[SKIP] ", "Redirect FESL push (verify failed)",
                 profile->fesl_push_hostname);
    }

    /* Overwrite the fesl.ea.com string,
     * which ProtoSSL resolves when the FeslConfig override buffer is empty.
     * Only 11 characters fit, so longer hosts rely on the pDefHost and pAddr patches. */
    {
        unsigned char host_buf[12];
        unsigned int i;
        for (i = 0; i < 12; i++) host_buf[i] = 0;
        for (i = 0; i < 11 && g_host[i]; i++) host_buf[i] = (unsigned char)g_host[i];

        ok = patch_bytes(profile->fesl_hostname_str, host_buf, 12);
        log_line(ok ? "[OK]   " : "[FAIL] ", "Overwrite fesl.ea.com string",
                 profile->fesl_hostname_str);
    }

    /* Load pAddr from g_host instead of the FeslConfig override buffer. */
    if (verify_bytes(profile->fesl_load_paddr, profile->expect_load_paddr,
                     profile->expect_load_paddr_len)) {
        unsigned char paddr_patch[6];
        unsigned long paddr_target = (unsigned long)g_host;
        paddr_patch[0] = 0xB8;
        paddr_patch[1] = (unsigned char)(paddr_target & 0xFF);
        paddr_patch[2] = (unsigned char)((paddr_target >> 8) & 0xFF);
        paddr_patch[3] = (unsigned char)((paddr_target >> 16) & 0xFF);
        paddr_patch[4] = (unsigned char)((paddr_target >> 24) & 0xFF);
        paddr_patch[5] = 0x90;

        ok = patch_bytes(profile->fesl_load_paddr, paddr_patch, 6);
        log_line(ok ? "[OK]   " : "[FAIL] ", "Force pAddr to hostname",
                 profile->fesl_load_paddr);
    } else {
        log_line("[SKIP] ", "Force pAddr (verify failed)", profile->fesl_load_paddr);
    }

    /* Force the locker PUT handler to parse the response.
     * The handler waits until bodyReceived reaches bodyTotal,
     * but bodyReceived only advances from a progress callback,
     * which the game leaves as a no-op. */
    {
        static const unsigned char expect_jge = 0x7D;
        static const unsigned char patch_jmp  = 0xEB;
        if (verify_bytes(profile->put_parse_branch_patch, &expect_jge, 1)) {
            ok = patch_bytes(profile->put_parse_branch_patch, &patch_jmp, 1);
            log_line(ok ? "[OK]   " : "[FAIL] ",
                     "Force PUT handler parse", profile->put_parse_branch_patch);
        } else {
            log_line("[SKIP] ",
                     "Force PUT handler parse (verify failed)",
                     profile->put_parse_branch_patch);
        }
    }

    /* Remove the GOSManager+0x1D4 busy check from GOSManager_SubmitTxn.
     * When the ghost save callback runs FlushOnlineStats inside ProcessTick,
     * the handler dispatcher has already set the flag to 4 earlier in that frame,
     * so the check would skip the stat write. */
    {
        static const unsigned char expect_jne[] = { 0x0F, 0x85, 0xB6, 0x00, 0x00, 0x00 };
        static const unsigned char patch_nop6[] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
        if (verify_bytes(profile->submit_txn_busy_guard, expect_jne, 6)) {
            ok = patch_bytes(profile->submit_txn_busy_guard, patch_nop6, 6);
            log_line(ok ? "[OK]   " : "[FAIL] ",
                     "NOP SubmitTxn busy guard", profile->submit_txn_busy_guard);
        } else {
            log_line("[SKIP] ",
                     "NOP SubmitTxn busy guard (verify failed)",
                     profile->submit_txn_busy_guard);
        }
    }

    {
        ok = install_process_tick_hook();
        log_line(ok ? "[OK]   " : "[SKIP] ",
                 "Capture ProcessTick", profile->process_tick);
    }

    install_restartlevel_race_fix();
    install_create_account_login_fix();

    /* Route FeslConnection::Tick through detour_FeslConnUpdate,
     * which keeps ProcessTick running while the main tick is paused. */
    {
        unsigned long vtable_slot = profile->fesl_conn_vtable_tick;
        unsigned long expected_fn = profile->fesl_conn_update;

        if (!IsBadReadPtr((void *)vtable_slot, 4) &&
            *(unsigned long *)vtable_slot == expected_fn)
        {
            unsigned long new_fn = (unsigned long)detour_FeslConnUpdate;
            ok = patch_bytes(vtable_slot, (unsigned char *)&new_fn, 4);
            log_line(ok ? "[OK]   " : "[FAIL] ",
                     "Hook FeslConnUpdate vtable", vtable_slot);
        } else {
            log_line("[SKIP] ",
                     "Hook FeslConnUpdate vtable (verify failed)", vtable_slot);
        }
    }
}

/* ── Delayed heap patch (background thread) ────────────────────────── */

#define FESL_HOST_OVERRIDE_OFFSET 0xD8

static void log_reopen(void)
{
    g_log = CreateFileA(g_log_path, GENERIC_WRITE, FILE_SHARE_READ,
                        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (g_log != INVALID_HANDLE_VALUE)
        SetFilePointer(g_log, 0, NULL, FILE_END);
}

static DWORD WINAPI patch_heap_thread(LPVOID param)
{
    const MedgeNetExeProfile *profile = g_profile;
    volatile unsigned long *session_ptr;
    unsigned long session;
    unsigned char *override_buf;
    unsigned int i;
    int attempts = 0;

    (void)param;
    if (!profile)
        return 1;

    session_ptr = (volatile unsigned long *)profile->fesl_session_global;

    while (attempts < 120) {
        Sleep(500);
        attempts++;

        if (IsBadReadPtr((void *)profile->fesl_session_global, 4))
            continue;

        session = *session_ptr;
        if (session == 0)
            continue;

        override_buf = (unsigned char *)(session + FESL_HOST_OVERRIDE_OFFSET);
        if (IsBadWritePtr((void *)override_buf, MAX_HOST_LEN))
            continue;

        for (i = 0; i < MAX_HOST_LEN - 1 && g_host[i]; i++)
            override_buf[i] = (unsigned char)g_host[i];
        override_buf[i] = 0;

        log_reopen();
        log_str("[OK]   Game session connected to ");
        log_str(g_host);
        log_str("\r\n");
        log_close();

        return 0;
    }

    log_reopen();
    log_str("[FAIL] FeslHostOverride: FeslSession not found after 60s\r\n");
    log_close();
    return 1;
}

/* ── Entry Point ───────────────────────────────────────────────────── */

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    (void)lpvReserved;

    if (fdwReason == DLL_PROCESS_ATTACH) {
        HANDLE thread;

        g_module_instance = hinstDLL;
        build_paths();
        read_config();
        log_open();

        log_str("MedgeNet Client ");
        log_str(MEDGENET_VERSION_STRING);
        log_str("\r\nServer: ");
        log_str(g_host);
        log_str(" (HTTP ");
        log_dec_ulong((unsigned long)g_http_port);
        log_str(")\r\n");

        g_profile = find_exe_profile();
        if (!g_profile) {
            log_str("\r\n[FAIL] Unsupported Mirror's Edge executable. No patches applied.\r\n");
            log_close();
            return FALSE;  /* The launcher shows a failed load as "Could not patch the game". */
        }

        g_orig_FeslConnUpdate_addr = g_profile->fesl_conn_update;
        g_network_obj_addr = g_profile->g_network_obj;
        g_ProtoHttpUpdate = (ProtoHttpUpdate_t)g_profile->proto_http_update;

        log_str("\r\nProfile: ");
        log_str(g_profile->name);
        log_str("\r\n");

        g_patch_failures = 0;
        g_patch_skips = 0;
        apply_patches();

        log_str("Patches: ");
        if (g_patch_failures == 0 && g_patch_skips == 0) {
            log_str("OK\r\nWaiting for game session...\r\n");
        } else {
            log_str("completed with ");
            log_dec_ulong(g_patch_failures);
            log_str(" failed, ");
            log_dec_ulong(g_patch_skips);
            log_str(" skipped\r\n");
        }
        log_close();

        thread = CreateThread(NULL, 0, patch_heap_thread, NULL, 0, NULL);
        if (thread)
            CloseHandle(thread);
    }

    return TRUE;
}

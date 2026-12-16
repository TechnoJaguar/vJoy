/*
 * Host tests for vjcore. They exercise the same code the driver runs,
 * with the request shapes the stock vJoyInterface.dll sends.
 */
#include "../core/vjcore.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failed = 0, g_checks = 0;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

/*
 * Guarded blocks: the block ends exactly at an inaccessible page, so reading
 * or writing one byte past the end faults instead of going unnoticed.
 */
#ifdef _WIN32
#include <windows.h>
static void* galloc(size_t len)
{
    size_t pages = (len + 4095) / 4096;
    uint8_t* base = (uint8_t*)VirtualAlloc(NULL, (pages + 1) * 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD old;
    if (!base) { printf("out of memory\n"); exit(2); }
    VirtualProtect(base + pages * 4096, 4096, PAGE_NOACCESS, &old);
    return base + pages * 4096 - len;
}
static void gfree(void* p)
{
    if (p)
        VirtualFree((void*)((uintptr_t)p & ~(uintptr_t)4095), 0, MEM_RELEASE);
}
#else
static void* galloc(size_t len) { return malloc(len ? len : 1); }
static void gfree(void* p) { free(p); }
#endif

/* Device01 descriptor exactly as vJoyConf 2.2.2.0 wrote it on the development PC (123 bytes, 16 axes, 32 buttons) */
static const char k_real_desc_hex[] =
    "050115000904A101050185010901150026FF7F75209501A10009308102093181020932810209338102093481020935810209"
    "368102093781020938810209C4810209C5810209C6810209C8810209B0810209BA810209BB8102C075209504810105091500"
    "25015500650019012920750195208102756095018101C0";

static size_t hex_to_bytes(const char* hex, uint8_t* out, size_t cap)
{
    size_t n = 0;
    while (hex[0] && hex[1] && n < cap) {
        unsigned v;
        if (sscanf(hex, "%2x", &v) != 1)
            break;
        out[n++] = (uint8_t)v;
        hex += 2;
    }
    return n;
}

static size_t wname(const char* a, uint16_t* w)
{
    size_t n = 0;
    while (a[n]) { w[n] = (uint16_t)(unsigned char)a[n]; n++; }
    return n;
}

static vj_status open_name(vj_state* s, const char* a, uint32_t pid, void* file, unsigned* id)
{
    uint16_t w[64];
    size_t n = wname(a, w);
    return vj_open(s, w, n, pid, file, id);
}

static uint32_t rng_state = 0x12345678u;
static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static vj_state* new_state_with(const uint8_t* desc, size_t len, unsigned extra_id)
{
    vj_state* s = (vj_state*)calloc(1, sizeof(vj_state));
    vj_config_begin(s);
    if (desc) {
        CHECK(vj_config_add_descriptor(s, desc, len) == VJ_STATUS_SUCCESS);
        if (extra_id) {
            uint8_t copy[256];
            memcpy(copy, desc, len);
            copy[11] = (uint8_t)extra_id;   /* the Report ID byte of this descriptor */
            CHECK(vj_config_add_descriptor(s, copy, len) == VJ_STATUS_SUCCESS);
        }
    }
    vj_config_end(s);
    return s;
}

static void test_layout(void)
{
    CHECK(sizeof(vj_joystick_position) == 124);     /* JOYSTICK_POSITION_V3 */
    CHECK(VJ_POSITION_USED_SIZE == 108);
    CHECK(offsetof(vj_joystick_position, wAxisX) == 16);
    CHECK(offsetof(vj_joystick_position, lButtons) == 76);
    CHECK(VJ_REPORT_SIZE == 97);
    /* Values of inc/public.h, computed there with CTL_CODE */
    CHECK(VJ_IOCTL_LOAD_POSITIONS == 0x0022A440u);
    CHECK(VJ_IOCTL_GET_POSITIONS  == 0x00226480u);
    CHECK(VJ_IOCTL_GET_DEV_INFO   == 0x0022245Cu);
    CHECK(VJ_IOCTL_GET_DEV_STAT   == 0x00222474u);
    CHECK(VJ_IOCTL_GET_DRV_INFO   == 0x00222478u);
    CHECK(VJ_IOCTL_RESET_DEV      == 0x0022A47Cu);
    CHECK(VJ_IOCTL_GET_FFB_DATA   == 0x0022244Au);
    CHECK(VJ_IOCTL_SET_FFB_STAT   == 0x0022244Fu);
}

static void test_descriptors(void)
{
    uint8_t d[256];
    size_t n = hex_to_bytes(k_real_desc_hex, d, sizeof(d));
    vj_desc_info info;
    vj_state* s;
    size_t cut;

    CHECK(n == 123);
    CHECK(vj_desc_parse(d, n, &info) == VJ_STATUS_SUCCESS);
    CHECK(info.report_id == 1 && info.n_report_ids == 1);
    CHECK(info.input_bits == 96 * 8);
    CHECK(!info.has_output_or_feature);

    CHECK(vj_desc_parse(vj_default_descriptor, vj_default_descriptor_len, &info) == VJ_STATUS_SUCCESS);
    CHECK(info.report_id == 1 && info.input_bits == 96 * 8);

    /* Every truncation of a real descriptor is refused, none is read out of bounds */
    for (cut = 0; cut < n; cut++) {
        uint8_t* exact = (uint8_t*)galloc(cut);
        memcpy(exact, d, cut);
        s = (vj_state*)calloc(1, sizeof(vj_state));
        vj_config_begin(s);
        CHECK(vj_config_add_descriptor(s, exact, cut) != VJ_STATUS_SUCCESS);
        CHECK(s->n_devices == 0 && s->descriptor_len == 0);
        free(s);
        gfree(exact);
    }

    /* Empty configuration falls back to the built-in device 1 */
    s = new_state_with(NULL, 0, 0);
    CHECK(s->n_devices == 1 && s->dev[0].implemented);
    CHECK(s->descriptor_len == vj_default_descriptor_len);
    free(s);

    /* Duplicate id and bad ids are skipped */
    s = (vj_state*)calloc(1, sizeof(vj_state));
    vj_config_begin(s);
    CHECK(vj_config_add_descriptor(s, d, n) == VJ_STATUS_SUCCESS);
    CHECK(vj_config_add_descriptor(s, d, n) != VJ_STATUS_SUCCESS);
    d[11] = 17;
    CHECK(vj_config_add_descriptor(s, d, n) != VJ_STATUS_SUCCESS);
    d[11] = 0;
    CHECK(vj_config_add_descriptor(s, d, n) != VJ_STATUS_SUCCESS);
    d[11] = 16;
    CHECK(vj_config_add_descriptor(s, d, n) == VJ_STATUS_SUCCESS);
    vj_config_end(s);
    CHECK(s->n_devices == 2 && s->descriptor_len == 2 * n);
    CHECK(s->dev[0].implemented && s->dev[15].implemented && !s->dev[1].implemented);
    free(s);
}

static void test_open_close(void)
{
    uint8_t d[256];
    size_t n = hex_to_bytes(k_real_desc_hex, d, sizeof(d));
    vj_state* s = new_state_with(d, n, 3);
    unsigned id = 99;
    int fileA, fileB, fileC;
    uint16_t w[16];

    /* The open that blue-screens vjoy.sys 2.2.2.0: no file name at all */
    CHECK(vj_open(s, NULL, 0, 100, &fileA, &id) == VJ_STATUS_INVALID_HANDLE && id == 0);
    CHECK(vj_open(s, NULL, 50, 100, &fileA, &id) == VJ_STATUS_INVALID_HANDLE);
    CHECK(vj_open(s, w, 0, 100, &fileA, &id) == VJ_STATUS_INVALID_HANDLE);
    CHECK(open_name(s, "\\", 100, &fileA, &id) == VJ_STATUS_INVALID_HANDLE);
    CHECK(open_name(s, "\\Device", 100, &fileA, &id) == VJ_STATUS_INVALID_HANDLE);

    /* General-purpose handle */
    CHECK(open_name(s, "\\Device_", 100, &fileA, &id) == VJ_STATUS_SUCCESS && id == 0);
    CHECK(open_name(s, "\\Device_000", 100, &fileA, &id) == VJ_STATUS_SUCCESS && id == 0);
    CHECK(open_name(s, "\\device_xyz", 100, &fileA, &id) == VJ_STATUS_SUCCESS && id == 0);

    /* Device handles: one owner, lower-case path as the stock DLL builds it */
    CHECK(open_name(s, "\\device_001", 111, &fileA, &id) == VJ_STATUS_SUCCESS && id == 1);
    CHECK(open_name(s, "\\device_001", 222, &fileB, &id) == VJ_STATUS_ACCESS_DENIED && id == 0);
    CHECK(open_name(s, "\\Device_003", 222, &fileB, &id) == VJ_STATUS_SUCCESS && id == 3);
    CHECK(open_name(s, "\\Device_002", 333, &fileC, &id) == VJ_STATUS_INVALID_HANDLE);   /* not configured */
    CHECK(open_name(s, "\\Device_017", 333, &fileC, &id) == VJ_STATUS_INVALID_HANDLE);
    CHECK(open_name(s, "\\Device_9999", 333, &fileC, &id) == VJ_STATUS_INVALID_HANDLE);
    CHECK(s->dev[0].owned && s->dev[0].owner_pid == 111);

    vj_close(s, &fileC);                /* owns nothing: no effect */
    CHECK(s->dev[0].owned && s->dev[2].owned);
    vj_close(s, &fileA);
    CHECK(!s->dev[0].owned && s->dev[2].owned);
    CHECK(open_name(s, "\\Device_001", 333, &fileC, &id) == VJ_STATUS_SUCCESS && id == 1);
    vj_close(s, NULL);
    free(s);
}

static void test_requests(void)
{
    uint8_t d[256];
    size_t n = hex_to_bytes(k_real_desc_hex, d, sizeof(d));
    vj_state* s = new_state_with(d, n, 2);
    vj_joystick_position jp, back;
    uint8_t buf[256], rep[VJ_REPORT_SIZE];
    size_t used = 0;
    unsigned submit = 0, id = 0;
    int file1;
    int32_t need = 0;
    uint32_t v;

    CHECK(open_name(s, "\\device_001", 4242, &file1, &id) == VJ_STATUS_SUCCESS && id == 1);

    /* Initial report: axes centred, POVs neutral, no buttons */
    CHECK(vj_build_report(s, 1, rep) == VJ_STATUS_SUCCESS);
    CHECK(rep[0] == 1 && rep[1] == 0x00 && rep[2] == 0x40 && rep[3] == 0 && rep[4] == 0);
    CHECK(rep[65] == 0xFF && rep[80] == 0xFF && rep[81] == 0);
    CHECK(vj_build_report(s, 5, rep) == VJ_STATUS_NO_SUCH_DEVICE);
    CHECK(vj_build_report(s, 0, rep) == VJ_STATUS_INVALID_PARAMETER);
    CHECK(vj_build_report(s, 17, rep) == VJ_STATUS_INVALID_PARAMETER);

    /* LOAD_POSITIONS as UpdateVJD() sends it */
    memset(&jp, 0, sizeof(jp));
    jp.bDevice = 1;
    jp.wAxisX = 0x1111; jp.wAxisY = 0x2222; jp.wAxisZ = 0x3333;
    jp.wAxisXRot = 0x4444; jp.wAxisYRot = 0x5555; jp.wAxisZRot = 0x6666;
    jp.wSlider = 0x0707; jp.wDial = 0x0808;
    jp.wThrottle = 0x7001; jp.wRudder = 0x7002; jp.wAileron = 0x7003;
    jp.lButtons = (int32_t)0x80000001u; jp.lButtonsEx3 = 0x00000100;
    jp.bHats = 0xFFFFFFFFu;
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_LOAD_POSITIONS, &jp, sizeof(jp), NULL, 0, &used, &submit) == VJ_STATUS_SUCCESS);
    CHECK(submit == 1 && used == 0);
    CHECK(vj_build_report(s, 1, rep) == VJ_STATUS_SUCCESS);
    memcpy(&v, rep + 1, 4);            CHECK(v == 0x1111);     /* X */
    memcpy(&v, rep + 1 + 5 * 4, 4);    CHECK(v == 0x6666);     /* RZ */
    memcpy(&v, rep + 1 + 13 * 4, 4);   CHECK(v == 0x7003);     /* Aileron */
    memcpy(&v, rep + 1 + 15 * 4, 4);   CHECK(v == 0x7001);     /* Throttle */
    memcpy(&v, rep + 1 + 64, 4);       CHECK(v == 0xFFFFFFFFu);/* POV 1 */
    memcpy(&v, rep + 1 + 80, 4);       CHECK(v == 0x80000001u);/* buttons 1-32 */
    memcpy(&v, rep + 1 + 92, 4);       CHECK(v == 0x00000100u);/* buttons 97-128 */

    /* Refusals */
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_LOAD_POSITIONS, &jp, 107, NULL, 0, &used, &submit) == VJ_STATUS_BUFFER_TOO_SMALL);
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_LOAD_POSITIONS, NULL, sizeof(jp), NULL, 0, &used, &submit) == VJ_STATUS_BUFFER_TOO_SMALL);
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_LOAD_POSITIONS, &jp, sizeof(jp), NULL, 0, &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);
    CHECK(vj_ioctl(s, 2, VJ_IOCTL_LOAD_POSITIONS, &jp, sizeof(jp), NULL, 0, &used, &submit) == VJ_STATUS_CANCELLED);
    CHECK(vj_ioctl(s, 17, VJ_IOCTL_LOAD_POSITIONS, &jp, sizeof(jp), NULL, 0, &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);
    CHECK(submit == 0);
    /* A 108-byte buffer (older DLL) and the legacy code 0x910 both work */
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_LOAD_POSITIONS_OLD, &jp, 108, NULL, 0, &used, &submit) == VJ_STATUS_SUCCESS && submit == 1);

    /* GET_POSITIONS: size query, then the data */
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_GET_POSITIONS, NULL, 0, &need, sizeof(need), &used, &submit) == VJ_STATUS_SUCCESS);
    CHECK(used == 4 && need == 124);
    memset(&back, 0xEE, sizeof(back));
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_GET_POSITIONS, NULL, 0, &back, sizeof(back), &used, &submit) == VJ_STATUS_SUCCESS);
    CHECK(used == sizeof(back) && back.bDevice == 1 && back.wAxisZ == 0x3333 && back.wRudder == 0x7002);
    CHECK(back.lButtons == (int32_t)0x80000001u && back.wAxisVZ == 0);
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_POSITIONS, NULL, 0, &back, sizeof(back), &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_GET_POSITIONS, NULL, 0, buf, 3, &used, &submit) == VJ_STATUS_BUFFER_TOO_SMALL);

    /* GET_DEV_STAT: input and output share one buffer, as with METHOD_BUFFERED */
    memset(buf, 0xAA, sizeof(buf));
    buf[0] = 1;
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DEV_STAT, buf, 1, buf, 5, &used, &submit) == VJ_STATUS_SUCCESS);
    memcpy(&v, buf + 1, 4);
    CHECK(used == 5 && buf[0] == 5 && v == 4242);      /* implemented + owned, pid */
    buf[0] = 2;
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DEV_STAT, buf, 1, buf, 5, &used, &submit) == VJ_STATUS_SUCCESS && buf[0] == 1);
    buf[0] = 9;
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DEV_STAT, buf, 1, buf, 5, &used, &submit) == VJ_STATUS_SUCCESS && buf[0] == 0);
    buf[0] = 0;
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DEV_STAT, buf, 1, buf, 5, &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);
    buf[0] = 17;
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DEV_STAT, buf, 1, buf, 5, &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);
    buf[0] = 1;
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DEV_STAT, buf, 1, buf, 4, &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DEV_STAT, buf, 2, buf, 5, &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);

    /* Driver and device information */
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DRV_INFO, NULL, 0, buf, 4, &used, &submit) == VJ_STATUS_SUCCESS);
    CHECK(used == 4 && buf[0] == 0 && buf[1] == 16 && buf[2] == 2 && buf[3] == 14);
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_GET_DEV_INFO, NULL, 0, buf, 6, &used, &submit) == VJ_STATUS_SUCCESS);
    CHECK(used == 6 && buf[0] == 1 && buf[1] == 2 && buf[2] == 1 && buf[3] == 16 && buf[4] == 0 && buf[5] == 0);
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_GET_DEV_INFO, NULL, 0, buf, 5, &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DRV_DEV_EN, NULL, 0, buf, 1, &used, &submit) == VJ_STATUS_SUCCESS && buf[0] == 2);
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_GET_DRV_DEV_MAX, NULL, 0, buf, 1, &used, &submit) == VJ_STATUS_SUCCESS && buf[0] == 16);

    /* Force feedback is reported as absent */
    buf[0] = 0x55;
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_IS_DRV_FFB_CAP, NULL, 0, buf, 1, &used, &submit) == VJ_STATUS_SUCCESS && buf[0] == 0);
    buf[0] = 0x55;
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_GET_FFB_STAT, NULL, 0, buf, 1, &used, &submit) == VJ_STATUS_SUCCESS && buf[0] == 0);
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_GET_FFB_DATA, NULL, 0, buf, 64, &used, &submit) == VJ_STATUS_NOT_SUPPORTED);
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_SET_FFB_PID_DATA, buf, 64, NULL, 0, &used, &submit) == VJ_STATUS_NOT_SUPPORTED);

    /* RESET_DEV: one device, then all through the general handle */
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_RESET_DEV, NULL, 0, NULL, 0, &used, &submit) == VJ_STATUS_SUCCESS && submit == 1);
    CHECK(s->dev[0].axes[0] == VJ_AXIS_CENTER && s->dev[0].buttons[0] == 0 && s->dev[0].hats[0] == 0xFFFFFFFFu);
    s->dev[1].axes[3] = 7;
    CHECK(vj_ioctl(s, 0, VJ_IOCTL_RESET_DEV, NULL, 0, NULL, 0, &used, &submit) == VJ_STATUS_SUCCESS && submit == 0xFF);
    CHECK(s->dev[1].axes[3] == VJ_AXIS_CENTER);

    /* Unknown codes complete with no data; optional out-parameters may be NULL */
    CHECK(vj_ioctl(s, 1, 0xDEADBEEFu, buf, 8, buf, 8, &used, &submit) == VJ_STATUS_SUCCESS && used == 0);
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_GET_DRV_DEV_MAX, NULL, 0, buf, 1, NULL, NULL) == VJ_STATUS_SUCCESS);
    CHECK(vj_ioctl(NULL, 1, VJ_IOCTL_GET_DRV_DEV_MAX, NULL, 0, buf, 1, NULL, NULL) == VJ_STATUS_NO_SUCH_DEVICE);

    /* Reconfiguration drops a device: its owner goes with it */
    vj_config_begin(s);
    d[11] = 2;
    CHECK(vj_config_add_descriptor(s, d, n) == VJ_STATUS_SUCCESS);
    vj_config_end(s);
    CHECK(!s->dev[0].implemented && !s->dev[0].owned && s->dev[1].implemented);
    CHECK(vj_ioctl(s, 1, VJ_IOCTL_LOAD_POSITIONS, &jp, sizeof(jp), NULL, 0, &used, &submit) == VJ_STATUS_NO_SUCH_DEVICE);
    free(s);
}

/* Random input must never crash or write outside the buffers it was given */
static void test_fuzz(void)
{
    static const uint32_t codes[] = {
        VJ_IOCTL_LOAD_POSITIONS, VJ_IOCTL_LOAD_POSITIONS_OLD, VJ_IOCTL_GET_FFB_DATA, VJ_IOCTL_SET_FFB_STAT,
        VJ_IOCTL_GET_FFB_PID_DATA, VJ_IOCTL_SET_FFB_PID_DATA, VJ_IOCTL_GET_FFB_STAT, VJ_IOCTL_GET_DEV_INFO,
        VJ_IOCTL_IS_DRV_FFB_CAP, VJ_IOCTL_IS_DRV_FFB_EN, VJ_IOCTL_GET_DRV_DEV_MAX, VJ_IOCTL_GET_DRV_DEV_EN,
        VJ_IOCTL_IS_DEV_FFB_START, VJ_IOCTL_GET_DEV_STAT, VJ_IOCTL_GET_DRV_INFO, VJ_IOCTL_RESET_DEV,
        VJ_IOCTL_GET_POSITIONS, 0, 0xFFFFFFFFu
    };
    uint8_t d[256];
    size_t n = hex_to_bytes(k_real_desc_hex, d, sizeof(d));
    vj_state* s = new_state_with(d, n, 7);
    int round;
    int files[8];

    for (round = 0; round < 400000; round++) {
        uint32_t r = rng();
        switch (r % 4) {
        case 0: {   /* random descriptor, often a mutated real one */
            size_t len = rng() % 200;
            uint8_t* blk = (uint8_t*)galloc(len);
            size_t i;
            vj_desc_info info;
            for (i = 0; i < len; i++)
                blk[i] = (rng() % 3) ? d[i % n] : (uint8_t)rng();
            (void)vj_desc_parse(blk, len, &info);
            if ((rng() % 64) == 0) {
                vj_config_begin(s);
                (void)vj_config_add_descriptor(s, blk, len);
                (void)vj_config_add_descriptor(s, d, n);
                vj_config_end(s);
            }
            gfree(blk);
            break;
        }
        case 1: {   /* random open name of exact length */
            size_t cch = rng() % 14;
            uint16_t* w = (uint16_t*)galloc(cch * sizeof(uint16_t));
            static const char base[] = "\\Device_0010";
            size_t i;
            unsigned id;
            for (i = 0; i < cch; i++)
                w[i] = (rng() % 4) ? (uint16_t)base[i % 12] : (uint16_t)rng();
            (void)vj_open(s, (rng() % 16) ? w : NULL, cch, r, &files[rng() % 8], &id);
            CHECK(id <= VJ_MAX_DEVICES);
            gfree(w);
            break;
        }
        case 2:
            vj_close(s, &files[rng() % 8]);
            break;
        default: {  /* random request with exact-size buffers and guard bytes after the output */
            size_t in_len = rng() % 140, out_len = rng() % 140, used = 0;
            uint8_t* in = (uint8_t*)galloc(in_len);
            uint8_t* out = (uint8_t*)malloc(out_len + 8);
            unsigned submit = 0, file_id = rng() % 20;
            uint32_t code = (rng() % 8) ? codes[rng() % (sizeof(codes) / sizeof(codes[0]))] : rng();
            size_t i;
            vj_status st;
            for (i = 0; i < in_len; i++)
                in[i] = (uint8_t)rng();
            if (in_len && (rng() % 2))
                in[0] = (uint8_t)(rng() % 18);
            memset(out + out_len, 0xC3, 8);
            st = vj_ioctl(s, file_id, code, (rng() % 16) ? in : NULL, in_len, (rng() % 16) ? out : NULL, out_len, &used, &submit);
            CHECK(used <= out_len);
            CHECK(submit == 0 || submit == 0xFF || (submit >= 1 && submit <= VJ_MAX_DEVICES));
            if (!VJ_SUCCEEDED(st))
                CHECK(used == 0 && submit == 0);
            for (i = 0; i < 8; i++)
                if (out[out_len + i] != 0xC3) { CHECK(!"output overrun"); break; }
            if (submit >= 1 && submit <= VJ_MAX_DEVICES) {
                uint8_t rep[VJ_REPORT_SIZE];
                CHECK(vj_build_report(s, submit, rep) == VJ_STATUS_SUCCESS && rep[0] == submit);
            }
            gfree(in);
            free(out);
            break;
        }
        }
        CHECK(s->n_devices >= 1 && s->n_devices <= VJ_MAX_DEVICES);
        CHECK(s->descriptor_len <= VJ_MAX_DESCRIPTOR);
    }
    free(s);
}

int main(void)
{
    test_layout();
    test_descriptors();
    test_open_close();
    test_requests();
    test_fuzz();
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}

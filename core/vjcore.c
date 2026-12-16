/* vjcore - see vjcore.h */
#include "vjcore.h"
#include <string.h>

/* "Device_" : prefix of the interface reference string (VJOY_INTERFACE) */
#define VJ_PREFIX_CCH   7
#define VJ_ID_MAX_CCH   4

/*
 * Built-in device: 8 axes (X Y Z RX RY RZ Slider Dial), no POV, 32 buttons.
 * Same layout as the descriptors vJoyConf 2.2.2 writes: every report carries
 * 16 axis slots, 4 POV slots and 128 button bits; unused ones are constant.
 */
const uint8_t vj_default_descriptor[] = {
    0x05, 0x01,             /* Usage Page (Generic Desktop) */
    0x15, 0x00,             /* Logical Minimum (0) */
    0x09, 0x04,             /* Usage (Joystick) */
    0xA1, 0x01,             /* Collection (Application) */
    0x05, 0x01,             /*   Usage Page (Generic Desktop) */
    0x85, 0x01,             /*   Report ID (1) */
    0x09, 0x01,             /*   Usage (Pointer) */
    0x15, 0x00,             /*   Logical Minimum (0) */
    0x26, 0xFF, 0x7F,       /*   Logical Maximum (32767) */
    0x75, 0x20,             /*   Report Size (32) */
    0x95, 0x01,             /*   Report Count (1) */
    0xA1, 0x00,             /*   Collection (Physical) */
    0x09, 0x30, 0x81, 0x02, /*     X */
    0x09, 0x31, 0x81, 0x02, /*     Y */
    0x09, 0x32, 0x81, 0x02, /*     Z */
    0x09, 0x33, 0x81, 0x02, /*     Rx */
    0x09, 0x34, 0x81, 0x02, /*     Ry */
    0x09, 0x35, 0x81, 0x02, /*     Rz */
    0x09, 0x36, 0x81, 0x02, /*     Slider */
    0x09, 0x37, 0x81, 0x02, /*     Dial */
    0x81, 0x01, 0x81, 0x01, 0x81, 0x01, 0x81, 0x01, /* 8 unused axis slots */
    0x81, 0x01, 0x81, 0x01, 0x81, 0x01, 0x81, 0x01,
    0xC0,                   /*   End Collection */
    0x75, 0x20, 0x95, 0x04, 0x81, 0x01, /* 4 unused POV slots */
    0x05, 0x09,             /*   Usage Page (Button) */
    0x15, 0x00, 0x25, 0x01, /*   Logical 0..1 */
    0x55, 0x00, 0x65, 0x00, /*   Unit Exponent 0, Unit none */
    0x19, 0x01, 0x29, 0x20, /*   Usage 1..32 */
    0x75, 0x01, 0x95, 0x20, 0x81, 0x02, /* 32 buttons */
    0x75, 0x60, 0x95, 0x01, 0x81, 0x01, /* 96 unused button bits */
    0xC0                    /* End Collection */
};
const size_t vj_default_descriptor_len = sizeof(vj_default_descriptor);

/* ---- HID report descriptor walk ---- */

vj_status vj_desc_parse(const uint8_t* desc, size_t len, vj_desc_info* info)
{
    size_t   i = 0;
    uint32_t report_size = 0, report_count = 0;
    int      depth = 0;
    int      seen_top = 0;      /* a top-level collection was opened */
    int      closed_top = 0;    /* ... and closed again */

    if (!desc || !info || len == 0)
        return VJ_STATUS_INVALID_PARAMETER;
    memset(info, 0, sizeof(*info));

    while (i < len) {
        uint8_t  prefix = desc[i];
        size_t   size;
        uint32_t value = 0;
        size_t   k;

        if (prefix == 0xFE) {           /* long item: size byte, tag byte, data */
            if (len - i < 3)
                return VJ_STATUS_INVALID_PARAMETER;
            size = desc[i + 1];
            if (len - i - 3 < size)
                return VJ_STATUS_INVALID_PARAMETER;
            i += 3 + size;
            continue;
        }

        size = prefix & 0x03;
        if (size == 3)
            size = 4;
        if (len - i - 1 < size)
            return VJ_STATUS_INVALID_PARAMETER;
        for (k = 0; k < size; k++)
            value |= (uint32_t)desc[i + 1 + k] << (8 * k);
        i += 1 + size;

        switch (prefix & 0xFC) {
        case 0x74:  /* Report Size */
            report_size = value;
            break;
        case 0x94:  /* Report Count */
            report_count = value;
            break;
        case 0x84:  /* Report ID */
            if (info->n_report_ids == 0 || value != info->report_id)
                info->n_report_ids++;
            info->report_id = value;
            break;
        case 0x80:  /* Input */
            /* Bounded so that a hostile descriptor cannot overflow the sum */
            if (report_size > 0xFFFF || report_count > 0xFFFF)
                return VJ_STATUS_INVALID_PARAMETER;
            info->input_bits += (size_t)report_size * report_count;
            if (info->input_bits > 0xFFFF * 8u)
                return VJ_STATUS_INVALID_PARAMETER;
            break;
        case 0x90:  /* Output */
        case 0xB0:  /* Feature */
            info->has_output_or_feature = 1;
            break;
        case 0xA0:  /* Collection */
            if (depth == 0) {
                if (closed_top)         /* a second top-level collection */
                    return VJ_STATUS_INVALID_PARAMETER;
                seen_top = 1;
            }
            depth++;
            break;
        case 0xC0:  /* End Collection */
            if (depth == 0)
                return VJ_STATUS_INVALID_PARAMETER;
            depth--;
            if (depth == 0)
                closed_top = 1;
            break;
        default:
            break;
        }
    }

    if (depth != 0 || !seen_top)
        return VJ_STATUS_INVALID_PARAMETER;
    return VJ_STATUS_SUCCESS;
}

/* ---- configuration ---- */

static void vj_reset_controls(vj_device* d)
{
    int i;
    for (i = 0; i < VJ_AXES; i++)
        d->axes[i] = VJ_AXIS_CENTER;
    for (i = 0; i < 4; i++) {
        d->hats[i] = 0xFFFFFFFFu;       /* POV neutral */
        d->buttons[i] = 0;
    }
}

void vj_config_begin(vj_state* s)
{
    unsigned i;
    if (!s)
        return;
    for (i = 0; i < VJ_MAX_DEVICES; i++)
        s->dev[i].implemented = 0;
    s->n_devices = 0;
    s->descriptor_len = 0;
}

vj_status vj_config_add_descriptor(vj_state* s, const uint8_t* desc, size_t len)
{
    vj_desc_info info;
    vj_status    st;
    vj_device*   d;

    if (!s || !desc || len == 0)
        return VJ_STATUS_INVALID_PARAMETER;
    if (len > VJ_MAX_DESCRIPTOR - s->descriptor_len)
        return VJ_STATUS_BUFFER_TOO_SMALL;

    st = vj_desc_parse(desc, len, &info);
    if (!VJ_SUCCEEDED(st))
        return st;
    if (info.n_report_ids != 1 || info.report_id < 1 || info.report_id > VJ_MAX_DEVICES)
        return VJ_STATUS_INVALID_PARAMETER;
    if (info.input_bits != VJ_REPORT_PAYLOAD * 8u)
        return VJ_STATUS_INVALID_PARAMETER;

    d = &s->dev[info.report_id - 1];
    if (d->implemented)
        return VJ_STATUS_INVALID_PARAMETER;     /* duplicate id */

    memcpy(s->descriptor + s->descriptor_len, desc, len);
    s->descriptor_len += len;
    d->implemented = 1;
    vj_reset_controls(d);
    s->n_devices++;
    return VJ_STATUS_SUCCESS;
}

void vj_config_end(vj_state* s)
{
    unsigned i;
    if (!s)
        return;
    if (s->n_devices == 0)
        (void)vj_config_add_descriptor(s, vj_default_descriptor, vj_default_descriptor_len);
    for (i = 0; i < VJ_MAX_DEVICES; i++) {
        vj_device* d = &s->dev[i];
        if (!d->implemented) {
            d->owned = 0;
            d->owner_pid = 0;
            d->owner_file = NULL;
        }
    }
}

/* ---- file objects ---- */

vj_status vj_open(vj_state* s, const uint16_t* name, size_t name_cch,
                  uint32_t pid, void* file, unsigned* id_out)
{
    size_t   i, id_start, id_end;
    unsigned id = 0;
    vj_device* d;

    if (id_out)
        *id_out = 0;
    if (!s || !id_out)
        return VJ_STATUS_INVALID_PARAMETER;

    /* No name, or a name too short to hold "\Device_": not one of our interfaces */
    id_start = VJ_PREFIX_CCH + 1;
    if (!name || name_cch < id_start)
        return VJ_STATUS_INVALID_HANDLE;

    id_end = id_start + VJ_ID_MAX_CCH;
    if (id_end > name_cch)
        id_end = name_cch;

    /* Decimal digits after the prefix; none at all means id 0 */
    for (i = id_start; i < id_end; i++) {
        uint16_t c = name[i];
        if (c < '0' || c > '9')
            break;
        id = id * 10 + (unsigned)(c - '0');
    }
    if (id > VJ_MAX_DEVICES)
        return VJ_STATUS_INVALID_HANDLE;

    if (id == 0)
        return VJ_STATUS_SUCCESS;       /* general-purpose handle */

    d = &s->dev[id - 1];
    if (!d->implemented)
        return VJ_STATUS_INVALID_HANDLE;
    if (d->owned)
        return VJ_STATUS_ACCESS_DENIED;

    d->owned = 1;
    d->owner_pid = pid;
    d->owner_file = file;
    *id_out = id;
    return VJ_STATUS_SUCCESS;
}

void vj_close(vj_state* s, void* file)
{
    unsigned i;
    if (!s || !file)
        return;
    for (i = 0; i < VJ_MAX_DEVICES; i++) {
        vj_device* d = &s->dev[i];
        if (d->owned && d->owner_file == file) {
            d->owned = 0;
            d->owner_pid = 0;
            d->owner_file = NULL;
        }
    }
}

/* ---- requests ---- */

static void put_le32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

vj_status vj_build_report(const vj_state* s, unsigned id, uint8_t* buf)
{
    const vj_device* d;
    uint8_t* p;
    int i;

    if (!s || !buf || id < 1 || id > VJ_MAX_DEVICES)
        return VJ_STATUS_INVALID_PARAMETER;
    d = &s->dev[id - 1];
    if (!d->implemented)
        return VJ_STATUS_NO_SUCH_DEVICE;

    buf[0] = (uint8_t)id;
    p = buf + 1;
    for (i = 0; i < VJ_AXES; i++, p += 4)
        put_le32(p, (uint32_t)d->axes[i]);
    for (i = 0; i < 4; i++, p += 4)
        put_le32(p, d->hats[i]);
    for (i = 0; i < 4; i++, p += 4)
        put_le32(p, d->buttons[i]);
    return VJ_STATUS_SUCCESS;
}

/* One zero-filled answer of `need` bytes at least; more room is zeroed too, like the stock driver */
static vj_status vj_answer(void* out, size_t out_len, size_t need, uint8_t** p, size_t* out_used)
{
    if (!out || out_len < need)
        return VJ_STATUS_NO_SUCH_DEVICE;    /* historical status of the stock driver */
    memset(out, 0, out_len);
    *p = (uint8_t*)out;
    *out_used = out_len;
    return VJ_STATUS_SUCCESS;
}

vj_status vj_ioctl(vj_state* s, unsigned file_id, uint32_t code,
                   const void* in, size_t in_len,
                   void* out, size_t out_len,
                   size_t* out_used, unsigned* submit_id)
{
    uint8_t*  p = NULL;
    vj_status st;
    size_t    used_dummy = 0;
    unsigned  submit_dummy = 0;

    if (!out_used)
        out_used = &used_dummy;
    if (!submit_id)
        submit_id = &submit_dummy;
    *out_used = 0;
    *submit_id = 0;

    if (!s || file_id > VJ_MAX_DEVICES)
        return VJ_STATUS_NO_SUCH_DEVICE;

    switch (code) {

    case VJ_IOCTL_GET_DEV_STAT: {
        /* in: 1 byte device id. out: flags byte + owner process id */
        unsigned id;
        const vj_device* d;
        if (!out || out_len < 5 || !in || in_len != 1)
            return VJ_STATUS_NO_SUCH_DEVICE;
        id = *(const uint8_t*)in;       /* read before the shared buffer is zeroed */
        if (id < 1 || id > VJ_MAX_DEVICES)
            return VJ_STATUS_NO_SUCH_DEVICE;
        st = vj_answer(out, out_len, 5, &p, out_used);
        if (!VJ_SUCCEEDED(st))
            return st;
        d = &s->dev[id - 1];
        p[0] = (uint8_t)((d->implemented ? 1 : 0) | (d->owned ? 4 : 0));  /* bit 1 (FFB) never set */
        put_le32(p + 1, d->owned ? d->owner_pid : 0);
        return VJ_STATUS_SUCCESS;
    }

    case VJ_IOCTL_GET_DRV_INFO:
        st = vj_answer(out, out_len, 1, &p, out_used);
        if (!VJ_SUCCEEDED(st))
            return st;
        p[0] = 0;                                   /* no FFB support */
        if (out_len >= 2) p[1] = VJ_MAX_DEVICES;
        if (out_len >= 3) p[2] = (uint8_t)s->n_devices;
        if (out_len >= 4) p[3] = (uint8_t)(VJ_MAX_DEVICES - s->n_devices);
        return VJ_STATUS_SUCCESS;

    case VJ_IOCTL_GET_DEV_INFO:
        st = vj_answer(out, out_len, 6, &p, out_used);
        if (!VJ_SUCCEEDED(st))
            return st;
        p[0] = (uint8_t)file_id;
        p[1] = (uint8_t)s->n_devices;
        p[2] = 1;
        p[3] = VJ_MAX_DEVICES;
        p[4] = 0;                                   /* driver FFB support */
        p[5] = 0;                                   /* device FFB enabled */
        return VJ_STATUS_SUCCESS;

    case VJ_IOCTL_LOAD_POSITIONS_OLD:
    case VJ_IOCTL_LOAD_POSITIONS: {
        vj_joystick_position jp;
        vj_device* d;
        if (!in || in_len < VJ_POSITION_USED_SIZE)
            return VJ_STATUS_BUFFER_TOO_SMALL;
        if (file_id == 0)
            return VJ_STATUS_NO_SUCH_DEVICE;        /* general handle feeds nothing */
        memset(&jp, 0, sizeof(jp));
        memcpy(&jp, in, in_len < sizeof(jp) ? in_len : sizeof(jp));  /* caller's buffer may be unaligned */
        if (jp.bDevice != file_id)
            return VJ_STATUS_CANCELLED;
        d = &s->dev[file_id - 1];
        if (!d->implemented)
            return VJ_STATUS_NO_SUCH_DEVICE;

        d->axes[0] = jp.wAxisX;        d->axes[1] = jp.wAxisY;       d->axes[2] = jp.wAxisZ;
        d->axes[3] = jp.wAxisXRot;     d->axes[4] = jp.wAxisYRot;    d->axes[5] = jp.wAxisZRot;
        d->axes[6] = jp.wSlider;       d->axes[7] = jp.wDial;
        d->axes[8] = jp.wWheel;        d->axes[9] = jp.wAccelerator; d->axes[10] = jp.wBrake;
        d->axes[11] = jp.wClutch;      d->axes[12] = jp.wSteering;
        d->axes[13] = jp.wAileron;     d->axes[14] = jp.wRudder;     d->axes[15] = jp.wThrottle;
        d->hats[0] = jp.bHats;         d->hats[1] = jp.bHatsEx1;
        d->hats[2] = jp.bHatsEx2;      d->hats[3] = jp.bHatsEx3;
        d->buttons[0] = (uint32_t)jp.lButtons;      d->buttons[1] = (uint32_t)jp.lButtonsEx1;
        d->buttons[2] = (uint32_t)jp.lButtonsEx2;   d->buttons[3] = (uint32_t)jp.lButtonsEx3;

        *submit_id = file_id;
        return VJ_STATUS_SUCCESS;
    }

    case VJ_IOCTL_GET_POSITIONS: {
        vj_joystick_position jp;
        const vj_device* d;
        if (file_id == 0)
            return VJ_STATUS_NO_SUCH_DEVICE;
        if (!out || out_len < sizeof(int32_t))
            return VJ_STATUS_BUFFER_TOO_SMALL;
        if (out_len < sizeof(jp)) {
            /* A buffer that only holds an int asks for the size needed */
            int32_t need = (int32_t)sizeof(jp);
            memcpy(out, &need, sizeof(need));
            *out_used = sizeof(need);
            return VJ_STATUS_SUCCESS;
        }
        d = &s->dev[file_id - 1];
        if (!d->implemented)
            return VJ_STATUS_NO_SUCH_DEVICE;
        memset(&jp, 0, sizeof(jp));
        jp.bDevice = (uint8_t)file_id;
        jp.wAxisX = d->axes[0];        jp.wAxisY = d->axes[1];       jp.wAxisZ = d->axes[2];
        jp.wAxisXRot = d->axes[3];     jp.wAxisYRot = d->axes[4];    jp.wAxisZRot = d->axes[5];
        jp.wSlider = d->axes[6];       jp.wDial = d->axes[7];
        jp.wWheel = d->axes[8];        jp.wAccelerator = d->axes[9]; jp.wBrake = d->axes[10];
        jp.wClutch = d->axes[11];      jp.wSteering = d->axes[12];
        jp.wAileron = d->axes[13];     jp.wRudder = d->axes[14];     jp.wThrottle = d->axes[15];
        jp.bHats = d->hats[0];         jp.bHatsEx1 = d->hats[1];
        jp.bHatsEx2 = d->hats[2];      jp.bHatsEx3 = d->hats[3];
        jp.lButtons = (int32_t)d->buttons[0];       jp.lButtonsEx1 = (int32_t)d->buttons[1];
        jp.lButtonsEx2 = (int32_t)d->buttons[2];    jp.lButtonsEx3 = (int32_t)d->buttons[3];
        memcpy(out, &jp, sizeof(jp));
        *out_used = sizeof(jp);
        return VJ_STATUS_SUCCESS;
    }

    case VJ_IOCTL_GET_DRV_DEV_EN:
        st = vj_answer(out, out_len, 1, &p, out_used);
        if (VJ_SUCCEEDED(st))
            p[0] = (uint8_t)s->n_devices;
        return st;

    case VJ_IOCTL_GET_DRV_DEV_MAX:
        st = vj_answer(out, out_len, 1, &p, out_used);
        if (VJ_SUCCEEDED(st))
            p[0] = VJ_MAX_DEVICES;
        return st;

    /* Force feedback: reported as absent, everything else refused */
    case VJ_IOCTL_IS_DRV_FFB_CAP:
    case VJ_IOCTL_IS_DRV_FFB_EN:
    case VJ_IOCTL_IS_DEV_FFB_START:
    case VJ_IOCTL_GET_FFB_STAT:
        return vj_answer(out, out_len, 1, &p, out_used);    /* one zero byte: "no" */

    case VJ_IOCTL_GET_FFB_DATA:
    case VJ_IOCTL_SET_FFB_STAT:
    case VJ_IOCTL_GET_FFB_PID_DATA:
    case VJ_IOCTL_SET_FFB_PID_DATA:
        return VJ_STATUS_NOT_SUPPORTED;

    case VJ_IOCTL_RESET_DEV: {
        unsigned i;
        if (file_id == 0) {
            for (i = 0; i < VJ_MAX_DEVICES; i++)
                if (s->dev[i].implemented)
                    vj_reset_controls(&s->dev[i]);
            *submit_id = 0xFF;
            return VJ_STATUS_SUCCESS;
        }
        if (!s->dev[file_id - 1].implemented)
            return VJ_STATUS_NO_SUCH_DEVICE;
        vj_reset_controls(&s->dev[file_id - 1]);
        *submit_id = file_id;
        return VJ_STATUS_SUCCESS;
    }

    default:
        /* The stock driver completes unknown codes successfully with no data */
        return VJ_STATUS_SUCCESS;
    }
}

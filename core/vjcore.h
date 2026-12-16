/*
 * vjcore - the device logic of the vJoy user-mode driver prototype.
 *
 * Everything that decides what a request does lives here, in portable C with
 * no driver-framework dependency, so the same code runs inside the UMDF
 * driver (driver/vjoyum.c) and inside the host tests (tests/test_core.c).
 * The driver is a thin shell: it fetches buffers, takes one lock, calls in
 * here and hands finished HID input reports to the Virtual HID Framework.
 *
 * Wire compatibility target: vJoy 2.2.2.0 (BrunnerInnovation/vJoy),
 * USE_JOYSTICK_API_VERSION 3, as spoken by the stock vJoyInterface.dll.
 * Force feedback is not implemented.
 *
 * None of these functions is thread safe: the caller serializes them.
 */
#ifndef VJCORE_H
#define VJCORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VJ_MAX_DEVICES      16
#define VJ_AXES             16
#define VJ_AXIS_MAX         0x7FFF
#define VJ_AXIS_CENTER      (VJ_AXIS_MAX / 2 + 1)  /* 16384, the stock 50% value */
#define VJ_MAX_DESCRIPTOR   0xFFFF                 /* all devices together */

/* HID input report of one vJoy device: report id + HID_INPUT_REPORT_V3 payload */
#define VJ_REPORT_PAYLOAD   (VJ_AXES * 4 + 4 * 4 + 4 * 4)   /* 96 bytes */
#define VJ_REPORT_SIZE      (1 + VJ_REPORT_PAYLOAD)         /* 97 bytes */

/* Identity presented to HID clients; the stock DLL looks these up. */
#define VJ_VENDOR_ID        0x1234
#define VJ_PRODUCT_ID       0xBEAD
#define VJ_VERSION_NUMBER   0x0222      /* 2.2.2: DriverMatch() compares it */

/* NTSTATUS values, spelled out so that the core needs no Windows headers */
typedef int32_t vj_status;
#define VJ_STATUS_SUCCESS               ((vj_status)0x00000000)
#define VJ_STATUS_INVALID_HANDLE        ((vj_status)0xC0000008)
#define VJ_STATUS_INVALID_PARAMETER     ((vj_status)0xC000000D)
#define VJ_STATUS_NO_SUCH_DEVICE        ((vj_status)0xC000000E)
#define VJ_STATUS_ACCESS_DENIED         ((vj_status)0xC0000022)
#define VJ_STATUS_BUFFER_TOO_SMALL      ((vj_status)0xC0000023)
#define VJ_STATUS_NOT_SUPPORTED         ((vj_status)0xC00000BB)
#define VJ_STATUS_CANCELLED             ((vj_status)0xC0000120)
#define VJ_SUCCEEDED(s)                 ((s) >= 0)

/* Control codes of inc/public.h: CTL_CODE(FILE_DEVICE_UNKNOWN, fn, method, access) */
#define VJ_CTL(fn, method, access)  ((uint32_t)((0x22u << 16) | ((uint32_t)(access) << 14) | ((uint32_t)(fn) << 2) | (method)))
#define VJ_METHOD_BUFFERED      0
#define VJ_METHOD_OUT_DIRECT    2
#define VJ_METHOD_NEITHER       3
#define VJ_ANY_ACCESS           0
#define VJ_READ_ACCESS          1
#define VJ_WRITE_ACCESS         2

#define VJ_IOCTL_LOAD_POSITIONS     VJ_CTL(0x910, VJ_METHOD_BUFFERED,   VJ_WRITE_ACCESS)
#define VJ_IOCTL_LOAD_POSITIONS_OLD 0x910u  /* "backward compatibility value" of the stock driver */
#define VJ_IOCTL_GET_FFB_DATA       VJ_CTL(0x912, VJ_METHOD_OUT_DIRECT, VJ_ANY_ACCESS)
#define VJ_IOCTL_SET_FFB_STAT       VJ_CTL(0x913, VJ_METHOD_NEITHER,    VJ_ANY_ACCESS)
#define VJ_IOCTL_GET_FFB_PID_DATA   VJ_CTL(0x914, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_SET_FFB_PID_DATA   VJ_CTL(0x915, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_GET_FFB_STAT       VJ_CTL(0x916, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_GET_DEV_INFO       VJ_CTL(0x917, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_IS_DRV_FFB_CAP     VJ_CTL(0x918, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_IS_DRV_FFB_EN      VJ_CTL(0x919, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_GET_DRV_DEV_MAX    VJ_CTL(0x91A, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_GET_DRV_DEV_EN     VJ_CTL(0x91B, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_IS_DEV_FFB_START   VJ_CTL(0x91C, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_GET_DEV_STAT       VJ_CTL(0x91D, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_GET_DRV_INFO       VJ_CTL(0x91E, VJ_METHOD_BUFFERED,   VJ_ANY_ACCESS)
#define VJ_IOCTL_RESET_DEV          VJ_CTL(0x91F, VJ_METHOD_BUFFERED,   VJ_WRITE_ACCESS)
#define VJ_IOCTL_GET_POSITIONS      VJ_CTL(0x920, VJ_METHOD_BUFFERED,   VJ_READ_ACCESS)

/*
 * JOYSTICK_POSITION_V3 of inc/public.h, natural alignment (112 bytes), as the
 * feeder passes it to LOAD_POSITIONS and receives it from GET_POSITIONS.
 */
typedef struct vj_joystick_position {
    uint8_t  bDevice;           /* 1-based device id */
    int32_t  wThrottle, wRudder, wAileron;
    int32_t  wAxisX, wAxisY, wAxisZ, wAxisXRot, wAxisYRot, wAxisZRot, wSlider, wDial;
    int32_t  wWheel, wAccelerator, wBrake, wClutch, wSteering;
    int32_t  wAxisVX, wAxisVY;
    int32_t  lButtons;
    uint32_t bHats, bHatsEx1, bHatsEx2, bHatsEx3;
    int32_t  lButtonsEx1, lButtonsEx2, lButtonsEx3;
    int32_t  wAxisVZ, wAxisVBRX, wAxisVBRY, wAxisVBRZ;
} vj_joystick_position;

/* Size of the part the driver reads: everything up to and including lButtonsEx3 */
#define VJ_POSITION_USED_SIZE   (offsetof(vj_joystick_position, wAxisVZ))

/* State of one device, in HID report order (HID_INPUT_REPORT_V3) */
typedef struct vj_device {
    uint8_t  implemented;       /* a valid descriptor is configured for this id */
    uint8_t  owned;             /* a feeder holds the Device_nnn handle */
    uint32_t owner_pid;
    void*    owner_file;        /* caller's cookie of the owning file object */
    int32_t  axes[VJ_AXES];     /* X Y Z RX RY RZ Slider Dial Wheel Accel Brake Clutch Steering Aileron Rudder Throttle */
    uint32_t hats[4];
    uint32_t buttons[4];
} vj_device;

typedef struct vj_state {
    vj_device dev[VJ_MAX_DEVICES];
    unsigned  n_devices;
    uint8_t   descriptor[VJ_MAX_DESCRIPTOR];    /* concatenated top-level collections */
    size_t    descriptor_len;
} vj_state;

/* ---- configuration ---- */

/* Forget all devices and descriptors (owners are kept: see vj_config_end). */
void vj_config_begin(vj_state* s);

/*
 * Add one device's HID report descriptor (the "HidReportDescriptor" registry
 * value vJoyConf writes). It is accepted only if it is well formed, carries
 * exactly one report id in 1..16 that is not taken yet, and its input report
 * is VJ_REPORT_PAYLOAD bytes long. Anything else is skipped with an error
 * status and leaves the state untouched.
 */
vj_status vj_config_add_descriptor(vj_state* s, const uint8_t* desc, size_t len);

/*
 * Finish configuration. If no descriptor was accepted, device 1 is created
 * with a built-in descriptor (8 axes, 32 buttons), like the stock driver's
 * default device. Owners of devices that no longer exist are dropped.
 */
void vj_config_end(vj_state* s);

/* ---- file objects ---- */

/*
 * Decide what an open means from the file name the I/O manager delivers
 * ("\Device_003"; counted, not NUL-terminated, and possibly absent).
 *   id 1..16 : claim that device for this file object (one owner at a time)
 *   id 0     : general-purpose handle, never owns anything
 * A NULL or short name is refused; it can never be dereferenced out of
 * bounds. That is the open that blue-screens vjoy.sys 2.2.2.0.
 */
vj_status vj_open(vj_state* s, const uint16_t* name, size_t name_cch,
                  uint32_t pid, void* file, unsigned* id_out);

/* Release whatever this file object owned. */
void vj_close(vj_state* s, void* file);

/* ---- requests ---- */

/*
 * Handle one device-control request made on a handle whose open returned
 * file_id. in/out are the METHOD_BUFFERED buffers and may be the same memory.
 * *out_used receives the number of bytes to return. *submit_id is set to a
 * device id (1..16) when a fresh input report should be handed to HID,
 * to 0xFF when every implemented device should be resubmitted, else to 0.
 */
vj_status vj_ioctl(vj_state* s, unsigned file_id, uint32_t code,
                   const void* in, size_t in_len,
                   void* out, size_t out_len,
                   size_t* out_used, unsigned* submit_id);

/* Build the HID input report of device id (1-based) into buf[VJ_REPORT_SIZE]. */
vj_status vj_build_report(const vj_state* s, unsigned id, uint8_t* buf);

/* ---- helpers exposed for tests ---- */

typedef struct vj_desc_info {
    unsigned report_id;         /* 0 if none */
    unsigned n_report_ids;      /* distinct report ids seen */
    size_t   input_bits;        /* input report length, without the id byte */
    int      has_output_or_feature;
} vj_desc_info;

/* Walk a HID report descriptor; fails if an item runs past the end or the collections do not balance. */
vj_status vj_desc_parse(const uint8_t* desc, size_t len, vj_desc_info* info);

extern const uint8_t  vj_default_descriptor[];
extern const size_t   vj_default_descriptor_len;

#ifdef __cplusplus
}
#endif
#endif

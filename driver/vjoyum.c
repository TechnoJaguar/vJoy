/*
 * vjoyum - vJoy as a user-mode (UMDF 2) driver. PROTOTYPE: installed and
 * exercised on one PC only (see DESIGN.md, "Install test").
 *
 * Shape of the device stack:
 *
 *     HID clients (DirectInput, RawInput, HidD_*)        feeders (vJoyInterface.dll)
 *                 |                                                 |
 *     HID child device, VID 1234 PID BEAD                 GUID_DEVINTERFACE_VJOY\Device_nnn
 *     (enumerated by vhf.sys, Microsoft inbox)                      |
 *                 |                                                 |
 *     vhf.sys  <- lower filter ----  this driver (WUDFHost.exe, user mode)  <-----+
 *
 * This driver owns no kernel code. It keeps the control interface of the
 * stock vJoy driver (same interface GUID, same Device_nnn reference strings,
 * same control codes), reads the same registry configuration that vJoyConf
 * writes, and submits HID input reports through the Virtual HID Framework.
 * All request handling is in core/vjcore.c, which the host tests run too.
 *
 * A bug here ends WUDFHost.exe, which Windows restarts. It cannot bugcheck.
 */
#include <windows.h>
#include <wdf.h>
#include <vhf.h>
#include <initguid.h>
#include "../core/vjcore.h"

/* inc/public.h: GUID_DEVINTERFACE_VJOY */
DEFINE_GUID(GUID_DEVINTERFACE_VJOY, 0x781EF630, 0x72B2, 0x11d2, 0xB8, 0x52, 0x00, 0xC0, 0x4F, 0xAD, 0x51, 0x01);

/* Where vJoyConf stores one HID report descriptor per device (driver/sys/vjoy.h) */
#define VJ_REG_PARAMETERS   L"SYSTEM\\CurrentControlSet\\services\\vjoy\\Parameters"
#define VJ_REG_DEVICE       L"Device"
#define VJ_REG_DESC         L"HidReportDescriptor"
#define VJ_REG_DESC_SIZE    L"HidReportDescriptorSize"

#define VJ_IOCTL_DIAG   VJ_CTL(0x9F0, VJ_METHOD_BUFFERED, VJ_ANY_ACCESS)

typedef struct _DEVICE_CONTEXT {
    vj_state*   State;      /* heap: it holds 64 KB of descriptor space */
    WDFWAITLOCK Lock;       /* serializes every use of State and Vhf */
    VHFHANDLE   Vhf;
    LONG        SubmitCount;    /* diagnostics, see VJ_IOCTL_DIAG */
    LONG        SubmitFailures;
    NTSTATUS    LastSubmitStatus;
    WDFIOTARGET Lower;      /* handle-based target on the lower stack (vhf.sys), needed by VhfCreate */
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetDeviceContext)

typedef struct _FILE_CONTEXT {
    unsigned Id;            /* 0: general-purpose handle; 1..16: owner of that device */
} FILE_CONTEXT, *PFILE_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(FILE_CONTEXT, GetFileContext)

DRIVER_INITIALIZE                   DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD           VjEvtDeviceAdd;
EVT_WDF_OBJECT_CONTEXT_CLEANUP      VjEvtDeviceCleanup;
EVT_WDF_DEVICE_PREPARE_HARDWARE     VjEvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE     VjEvtReleaseHardware;
EVT_WDF_DEVICE_FILE_CREATE          VjEvtFileCreate;
EVT_WDF_FILE_CLEANUP                VjEvtFileCleanup;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL  VjEvtIoDeviceControl;
EVT_VHF_ASYNC_OPERATION             VjEvtVhfGetInputReport;

NTSTATUS
DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;

    WDF_DRIVER_CONFIG_INIT(&config, VjEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}

NTSTATUS
VjEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    NTSTATUS                     status;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_FILEOBJECT_CONFIG        fileConfig;
    WDF_OBJECT_ATTRIBUTES        attributes;
    WDF_IO_QUEUE_CONFIG          queueConfig;
    WDFDEVICE                    device;
    PDEVICE_CONTEXT              ctx;
    unsigned                     i;

    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = VjEvtPrepareHardware;
    pnp.EvtDeviceReleaseHardware = VjEvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &pnp);

    WDF_FILEOBJECT_CONFIG_INIT(&fileConfig, VjEvtFileCreate, WDF_NO_EVENT_CALLBACK, VjEvtFileCleanup);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, FILE_CONTEXT);
    WdfDeviceInitSetFileObjectConfig(DeviceInit, &fileConfig, &attributes);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, DEVICE_CONTEXT);
    attributes.EvtCleanupCallback = VjEvtDeviceCleanup;
    status = WdfDeviceCreate(&DeviceInit, &attributes, &device);
    if (!NT_SUCCESS(status))
        return status;

    ctx = GetDeviceContext(device);     /* zero-initialized by the framework */
    ctx->State = (vj_state*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(vj_state));
    if (!ctx->State)
        return STATUS_INSUFFICIENT_RESOURCES;

    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    attributes.ParentObject = device;
    status = WdfWaitLockCreate(&attributes, &ctx->Lock);
    if (!NT_SUCCESS(status))
        return status;

    /* One request at a time: the core is not reentrant and feeders update at most a few kHz */
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchSequential);
    queueConfig.EvtIoDeviceControl = VjEvtIoDeviceControl;
    status = WdfIoQueueCreate(device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status))
        return status;

    /* Device_000 (general purpose) and Device_001..Device_016, as the stock raw PDO registers them */
    for (i = 0; i <= VJ_MAX_DEVICES; i++) {
        WCHAR          ref[] = L"Device_000";
        UNICODE_STRING refString;

        ref[7] = (WCHAR)(L'0' + (i / 100) % 10);
        ref[8] = (WCHAR)(L'0' + (i / 10) % 10);
        ref[9] = (WCHAR)(L'0' + i % 10);
        RtlInitUnicodeString(&refString, ref);
        status = WdfDeviceCreateDeviceInterface(device, &GUID_DEVINTERFACE_VJOY, &refString);
        if (!NT_SUCCESS(status))
            return status;
    }
    return STATUS_SUCCESS;
}

VOID
VjEvtDeviceCleanup(_In_ WDFOBJECT Object)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext((WDFDEVICE)Object);

    if (ctx->State) {
        HeapFree(GetProcessHeap(), 0, ctx->State);
        ctx->State = NULL;
    }
}

/* Read every Parameters\DeviceNN\HidReportDescriptor into the state. Caller holds the lock. */
static VOID
VjLoadConfiguration(_Inout_ vj_state* State)
{
    HKEY  parameters = NULL;
    DWORD index;

    vj_config_begin(State);

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, VJ_REG_PARAMETERS, 0, KEY_READ, &parameters) == ERROR_SUCCESS) {
        for (index = 0; ; index++) {
            WCHAR name[64];
            DWORD nameCch = ARRAYSIZE(name);
            HKEY  deviceKey = NULL;
            LONG  rc = RegEnumKeyExW(parameters, index, name, &nameCch, NULL, NULL, NULL, NULL);

            if (rc == ERROR_NO_MORE_ITEMS)
                break;
            if (rc != ERROR_SUCCESS)
                continue;                               /* e.g. a name longer than ours: not a device key */
            if (nameCch < 6 || CompareStringOrdinal(name, 6, VJ_REG_DEVICE, 6, TRUE) != CSTR_EQUAL)
                continue;

            if (RegOpenKeyExW(parameters, name, 0, KEY_READ, &deviceKey) == ERROR_SUCCESS) {
                static BYTE descriptor[4096];           /* only used under the lock */
                DWORD descriptorSize = sizeof(descriptor);
                DWORD declaredSize = 0, declaredCb = sizeof(declaredSize);
                DWORD type = 0;

                /* Both values must be present, of the right type, and agree, as in the stock driver */
                if (RegQueryValueExW(deviceKey, VJ_REG_DESC, NULL, &type, descriptor, &descriptorSize) == ERROR_SUCCESS
                    && type == REG_BINARY
                    && RegQueryValueExW(deviceKey, VJ_REG_DESC_SIZE, NULL, &type, (BYTE*)&declaredSize, &declaredCb) == ERROR_SUCCESS
                    && type == REG_DWORD
                    && declaredSize == descriptorSize) {
                    (VOID)vj_config_add_descriptor(State, descriptor, descriptorSize);  /* a bad one is skipped */
                }
                RegCloseKey(deviceKey);
            }
        }
        RegCloseKey(parameters);
    }

    vj_config_end(State);       /* falls back to the built-in device 1 */
}

/* Hand the current input report of one device to HID. Caller holds the lock. */
static VOID
VjSubmit(_In_ PDEVICE_CONTEXT Ctx, _In_ unsigned Id)
{
    UCHAR           report[VJ_REPORT_SIZE];
    HID_XFER_PACKET packet;

    if (!Ctx->Vhf || !VJ_SUCCEEDED(vj_build_report(Ctx->State, Id, report)))
        return;
    packet.reportBuffer = report;
    packet.reportBufferLen = sizeof(report);
    packet.reportId = (UCHAR)Id;
    Ctx->LastSubmitStatus = VhfReadReportSubmit(Ctx->Vhf, &packet);     /* VHF copies and queues the report */
    Ctx->SubmitCount++;
    if (!NT_SUCCESS(Ctx->LastSubmitStatus))
        Ctx->SubmitFailures++;
}

static VOID
VjSubmitAll(_In_ PDEVICE_CONTEXT Ctx)
{
    unsigned id;
    for (id = 1; id <= VJ_MAX_DEVICES; id++)
        if (Ctx->State->dev[id - 1].implemented)
            VjSubmit(Ctx, id);
}

/* A HID client asks for the current input report of one device instead of waiting for the next one */
VOID
VjEvtVhfGetInputReport(_In_ PVOID VhfClientContext, _In_ VHFOPERATIONHANDLE VhfOperationHandle,
                       _In_opt_ PVOID VhfOperationContext, _In_ PHID_XFER_PACKET HidTransferPacket)
{
    PDEVICE_CONTEXT ctx = (PDEVICE_CONTEXT)VhfClientContext;
    UCHAR           report[VJ_REPORT_SIZE];
    NTSTATUS        status = STATUS_INVALID_PARAMETER;

    UNREFERENCED_PARAMETER(VhfOperationContext);

    if (HidTransferPacket && HidTransferPacket->reportBuffer) {
        if (HidTransferPacket->reportBufferLen < sizeof(report)) {
            status = STATUS_BUFFER_TOO_SMALL;
        } else {
            WdfWaitLockAcquire(ctx->Lock, NULL);
            status = (NTSTATUS)vj_build_report(ctx->State, HidTransferPacket->reportId, report);
            WdfWaitLockRelease(ctx->Lock);
            if (NT_SUCCESS(status))
                RtlCopyMemory(HidTransferPacket->reportBuffer, report, sizeof(report));
        }
    }
    (VOID)VhfAsyncOperationComplete(VhfOperationHandle, status);
}

NTSTATUS
VjEvtPrepareHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesRaw, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PDEVICE_CONTEXT           ctx = GetDeviceContext(Device);
    VHF_CONFIG                config;
    NTSTATUS                  status;
    WDF_OBJECT_ATTRIBUTES     attributes;
    WDF_IO_TARGET_OPEN_PARAMS openParams;
    WDFIOTARGET               lower = NULL;
    VHFHANDLE                 vhf = NULL;

    UNREFERENCED_PARAMETER(ResourcesRaw);
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    /*
     * VhfCreate needs a Win32 handle to the lower stack. The default I/O target
     * has none (asking it for one is a framework verifier failure), so a second
     * target is opened by file on the same stack.
     */
    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    attributes.ParentObject = Device;
    status = WdfIoTargetCreate(Device, &attributes, &lower);
    if (!NT_SUCCESS(status))
        return status;
    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_FILE(&openParams, NULL);
    status = WdfIoTargetOpen(lower, &openParams);
    if (!NT_SUCCESS(status)) {
        WdfObjectDelete(lower);
        return status;
    }

    /* vJoyConf applies a new configuration by restarting the device, which lands here */
    WdfWaitLockAcquire(ctx->Lock, NULL);
    VjLoadConfiguration(ctx->State);
    WdfWaitLockRelease(ctx->Lock);

    /*
     * Input reports are pushed with VhfReadReportSubmit and can also be asked
     * for (IOCTL_HID_GET_INPUT_REPORT; DirectInput polls that way). Output and
     * feature reports (force feedback) have no handler: VHF fails them.
     *
     * The lock is not held across VhfCreate/VhfStart: HID may call back for
     * the current input report while the child device starts. The descriptor
     * only changes in this function, so reading it unlocked here is safe.
     */
    VHF_CONFIG_INIT(&config,
                    WdfIoTargetWdmGetTargetFileHandle(lower),
                    (USHORT)ctx->State->descriptor_len,
                    ctx->State->descriptor);
    config.VendorID = VJ_VENDOR_ID;
    config.ProductID = VJ_PRODUCT_ID;
    config.VersionNumber = VJ_VERSION_NUMBER;
    config.VhfClientContext = ctx;
    config.EvtVhfAsyncOperationGetInputReport = VjEvtVhfGetInputReport;

    status = VhfCreate(&config, &vhf);
    if (!NT_SUCCESS(status)) {
        WdfObjectDelete(lower);     /* closes the handle */
        return status;
    }
    status = VhfStart(vhf);
    if (!NT_SUCCESS(status)) {
        VhfDelete(vhf, TRUE);
        WdfObjectDelete(lower);
        return status;
    }

    WdfWaitLockAcquire(ctx->Lock, NULL);
    ctx->Lower = lower;
    ctx->Vhf = vhf;
    VjSubmitAll(ctx);               /* initial state: axes centred, nothing pressed */
    WdfWaitLockRelease(ctx->Lock);
    return STATUS_SUCCESS;
}
NTSTATUS
VjEvtReleaseHardware(_In_ WDFDEVICE Device, _In_ WDFCMRESLIST ResourcesTranslated)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext(Device);
    VHFHANDLE       vhf;
    WDFIOTARGET     lower;

    UNREFERENCED_PARAMETER(ResourcesTranslated);

    WdfWaitLockAcquire(ctx->Lock, NULL);
    vhf = ctx->Vhf;
    ctx->Vhf = NULL;                /* no further submits */
    lower = ctx->Lower;
    ctx->Lower = NULL;
    WdfWaitLockRelease(ctx->Lock);

    if (vhf)
        VhfDelete(vhf, TRUE);       /* waits for the HID child to go away */
    if (lower)
        WdfObjectDelete(lower);     /* after VHF: it used this handle */
    return STATUS_SUCCESS;
}

VOID
VjEvtFileCreate(_In_ WDFDEVICE Device, _In_ WDFREQUEST Request, _In_ WDFFILEOBJECT FileObject)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext(Device);
    PFILE_CONTEXT   fileCtx = GetFileContext(FileObject);
    PUNICODE_STRING name = WdfFileObjectGetFileName(FileObject);
    unsigned        id = 0;
    vj_status       st;

    /*
     * name, or name->Buffer, is NULL when the device is opened by its own
     * name rather than through a Device_nnn interface. vj_open() refuses
     * that open; it is the request that blue-screens vjoy.sys 2.2.2.0.
     */
    WdfWaitLockAcquire(ctx->Lock, NULL);
    st = vj_open(ctx->State,
                 name ? (const uint16_t*)name->Buffer : NULL,
                 name ? name->Length / sizeof(WCHAR) : 0,
                 (uint32_t)WdfRequestGetRequestorProcessId(Request),
                 (void*)FileObject,
                 &id);
    WdfWaitLockRelease(ctx->Lock);

    fileCtx->Id = VJ_SUCCEEDED(st) ? id : 0;
    WdfRequestComplete(Request, (NTSTATUS)st);
}

VOID
VjEvtFileCleanup(_In_ WDFFILEOBJECT FileObject)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext(WdfFileObjectGetDevice(FileObject));

    WdfWaitLockAcquire(ctx->Lock, NULL);
    vj_close(ctx->State, (void*)FileObject);
    WdfWaitLockRelease(ctx->Lock);
}

VOID
VjEvtIoDeviceControl(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
                     _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength, _In_ ULONG IoControlCode)
{
    PDEVICE_CONTEXT ctx = GetDeviceContext(WdfIoQueueGetDevice(Queue));
    WDFFILEOBJECT   fileObject = WdfRequestGetFileObject(Request);
    PVOID           in = NULL, out = NULL;
    size_t          inLen = 0, outLen = 0, used = 0;
    unsigned        submit = 0;
    unsigned        fileId;
    vj_status       st;

    if (!fileObject) {
        WdfRequestComplete(Request, STATUS_INVALID_HANDLE);
        return;
    }
    fileId = GetFileContext(fileObject)->Id;

    /* Only buffered requests carry data we use; the force feedback codes that are not buffered are refused by the core */
    if ((IoControlCode & 3) == METHOD_BUFFERED) {
        if (InputBufferLength && !NT_SUCCESS(WdfRequestRetrieveInputBuffer(Request, 1, &in, &inLen))) {
            in = NULL;
            inLen = 0;
        }
        if (OutputBufferLength && !NT_SUCCESS(WdfRequestRetrieveOutputBuffer(Request, 1, &out, &outLen))) {
            out = NULL;
            outLen = 0;
        }
    }

    /* Diagnostics, not part of the stock interface: submit counters and the last VHF status */
    if (IoControlCode == VJ_IOCTL_DIAG) {
        if (out && outLen >= 12) {
            LONG diag[3];
            WdfWaitLockAcquire(ctx->Lock, NULL);
            diag[0] = ctx->SubmitCount;
            diag[1] = ctx->SubmitFailures;
            diag[2] = (LONG)ctx->LastSubmitStatus;
            WdfWaitLockRelease(ctx->Lock);
            RtlCopyMemory(out, diag, sizeof(diag));
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(diag));
        } else {
            WdfRequestComplete(Request, STATUS_BUFFER_TOO_SMALL);
        }
        return;
    }

    WdfWaitLockAcquire(ctx->Lock, NULL);
    st = vj_ioctl(ctx->State, fileId, IoControlCode, in, inLen, out, outLen, &used, &submit);
    if (submit == 0xFF)
        VjSubmitAll(ctx);
    else if (submit != 0)
        VjSubmit(ctx, submit);
    WdfWaitLockRelease(ctx->Lock);

    WdfRequestCompleteWithInformation(Request, (NTSTATUS)st, VJ_SUCCEEDED(st) ? used : 0);
}

# vJoy without a bought signing certificate: design note and prototype

Date: 2026-12-15. Status: **installed and working on the development PC** (Windows 11 26100, test-signing off, Secure Boot off). Not tested on any other PC, with Secure Boot on, or with real feeders and games.

## Summary

- **Recommended route:** rewrite vJoy as a **user-mode driver (UMDF 2)** on top of Microsoft's inbox
  Virtual HID Framework (`vhf.sys`). The package then contains one user-mode DLL and no kernel code.
- **Why it avoids a bought certificate:** Windows' kernel signing rule (EV certificate plus Microsoft
  attestation) applies to kernel binaries. A user-mode driver package still needs a signed catalog to be
  installed, but that signature can come from a certificate generated on the PC that installs it.
- **Confirmed by the install test:** Windows staged and loaded the locally signed package with
  test-signing off, and the stock `vJoyInterface.dll` 2.2.2.0 drives it end to end (see "Install test").
  Still open: the same on a PC with Secure Boot on. Secure Boot governs kernel code, and this package
  has none, so I expect no difference, but it is untested.- **Crash blast radius:** a bug ends the driver host process (`WUDFHost.exe`), which Windows restarts. It
  cannot blue-screen the PC. The request that blue-screens `vjoy.sys` 2.2.2.0 (an open with no file name)
  is a tested, refused case here.
- **Compatibility:** the prototype keeps the stock driver's control interface (same interface GUID, same
  `Device_001`..`Device_016` paths, same control codes, same registry configuration). The aim is that the
  **stock `vJoyInterface.dll` works unchanged**, including the copies that SimHub and Joystick Gremlin
  bundle. Proven for the installed 2.2.2.0 DLL with a test script; SimHub, Joystick Gremlin, vJoyConf and
  games were not tried.
- **Dropped:** force feedback. Also dropped: Windows 7/8 and Windows 10 before version 1803.

## The hard constraint

1. Windows 10/11 x64 loads a third-party **kernel** driver only if Microsoft signed it (attestation or
   WHQL), which needs an EV certificate and a Hardware Dev Center account. The alternative is test-signing
   mode, which needs Secure Boot off, shows a watermark, and is refused by some anti-cheat systems.
2. A **user-mode** driver DLL is not subject to that kernel rule. Microsoft: "UMDF drivers do not require
   Code Integrity Signing since they aren't kernel-mode code" (archived WDF team blog) and "User-mode
   drivers don't require digital signing but we recommend it" (current driver signing tutorial).
3. Plug and Play still wants a **signed catalog** to stage any driver package. Microsoft's test-signing
   page says the certificate must be in the machine's Trusted Root and Trusted Publishers stores. It
   describes this for test certificates and does not say whether test-signing boot mode is also needed
   when the package has no kernel binary. That gap is the open point above.

So "no signing at all" does not exist for anything that creates a real device. The choice is between a
signature you generate locally (route 1), a kernel driver somebody else already got signed (route 2), or
no device (route 3).

## Routes compared

| | 1. UMDF 2 + inbox VHF (recommended) | 2a. ViGEmBus | 2b. usbip-win2 + local USB/IP joystick | 3. No driver (shim DLL / TrackIR-style outputs) | 0. Harden `vjoy.sys` (existing work) |
|---|---|---|---|---|---|
| Certificate to buy | None (local self-signed) | None (already signed) | None (already signed) | None | EV cert + Dev Center, or test mode |
| Works with Secure Boot on | Expected, **not verified** (works with it off) | Yes | Yes | Yes | Only if Microsoft-signed |
| Our code in the kernel | None | None | None | None | All of it |
| Third-party kernel code | None (Microsoft inbox only) | ViGEmBus | usbip-win2 | None | - |
| Our bug can blue-screen | No | No | No | No | Yes |
| Device shape | Any HID: 16 axes, 128 buttons, 4 POVs, 16 devices | Xbox 360 / DualShock 4 only | Any HID, FFB possible | No device | Same as today |
| Stock `vJoyInterface.dll` works unchanged | Designed to | No (different API) | No (new DLL needed) | No | Yes |
| Games that see it | All HID/DirectInput consumers | XInput/DS4 consumers | All HID consumers | Only per-game or per-protocol | All |
| Maintenance status | Microsoft inbox components | Retired, archived Nov 2023 | Active, WHLK-certified releases | - | Upstream inactive since 2024 |
| Effort to a usable release | Medium | Medium, loses most features | Medium-high (USB stack emulation, attach at boot) | High per consumer | Low code, blocked on signing |

Evidence for each row:

- **Route 1 is a shape Microsoft itself ships.** On this PC, `C:\Windows\INF\hidlamparray.inf` installs
  `HidLampArray.dll`, a UMDF 2.15 driver with `LowerFilters = vhf` and `VhfMode = 1`. The Xbox "Synthetic
  Gamepad Bus" package (`oem49.inf`) uses the same directives. The WDK ships `VhfUm.lib`, and `vhf.h`
  says it is "for both User mode and Kernel mode". Microsoft's VHF overview page still says kernel-mode
  only; the inbox drivers and the header contradict it. LizardByte's libvirtualhid also documents "a
  user-mode UMDF2 control driver backed by Virtual HID Framework" (their driver is under a paid
  source-available licence, so it is evidence, not something to reuse).
- **ViGEmBus:** retired and archived on 2023-11-02; BSD-3-Clause; the signed setup is still published;
  it emulates only an Xbox 360 controller and a DualShock 4. Six axes at most, two of them 8-bit
  triggers, so it cannot carry vJoy's device model.
- **usbip-win2:** BSD-2-Clause; releases are Microsoft-signed ("attestation signed", later
  "WHLK certified"); latest seen 0.9.8.1. A local user-mode USB/IP server could present any HID
  joystick. Its README only describes Linux servers, so attaching to 127.0.0.1 is my assumption. It
  needs a reboot at install and a re-attach at each boot, and it puts a third-party kernel driver on the
  input path. It is the fallback if a machine refuses a locally signed package.
- **No driver:** a proxy `dinput8.dll` per game or a head-tracking tool's TrackIR/FreeTrack
  outputs reach only software that speaks those protocols. Nothing appears as a joystick in Windows,
  so SimHub mappings, Joystick Gremlin and any game without head-tracking input are not reached.
  Injected DLLs also collide with anti-cheat.
- **Windows gamepad injection** (`InputInjector.InjectGamepadInput`): no driver and no certificate, but
  as far as I know it only reaches Windows.Gaming.Input consumers and only gamepad-shaped input. Not
  researched further.

## Recommended design

```
 HID clients (DirectInput, RawInput, joy.cpl)       feeders: vJoyInterface.dll (stock, unchanged)
              |                                                    |
 HID child device VID 1234 / PID BEAD               GUID_DEVINTERFACE_VJOY \ Device_000..Device_016
 (created by vhf.sys)                                              |
              |                                                    |
 vhf.sys (Microsoft, lower filter)  <------  vjoyum.dll in WUDFHost.exe (user mode, ours)
```

- One root-enumerated device, hardware id `root\VID_1234&PID_BEAD&REV_0222` (the stock id, so vJoyConf's
  "apply" restarts it). The stock driver must be removed first; the two cannot coexist.
- The driver is the function driver of that device. It registers the stock control interface and handles
  opens and control codes itself, so no raw PDO and no control device are needed.
- At start it reads `HKLM\SYSTEM\CurrentControlSet\services\vjoy\Parameters\DeviceNN\HidReportDescriptor`,
  the values vJoyConf writes, concatenates the valid ones and hands them to `VhfCreate`. With no valid
  configuration it creates device 1 with a built-in descriptor.
- `LOAD_POSITIONS` (what `UpdateVJD` sends) is turned into the 97-byte HID input report and submitted with
  `VhfReadReportSubmit`.
- All decisions live in `core/vjcore.c`, portable C with no framework dependency. `driver/vjoyum.c`
  only fetches buffers, takes one lock and calls the core. The host tests run the same core.

### Compatibility matrix (design intent; only the first two rows were exercised, by script, in the install test)

| Consumer | Expected | Why / caveat |
|---|---|---|
| `vJoyInterface.dll` 2.2.2 (`vJoyEnabled`, `GetVJDStatus`, `AcquireVJD`, `RelinquishVJD`, `UpdateVJD`, `SetAxis`/`SetBtn`, axis and button queries, `GetPosition`, `ResetVJD`) | Works unchanged | Same interface GUID, paths, control codes and structures (compile-time checked against `inc/public.h`). Axis and button queries go through the HID child, which carries the same descriptor and VID/PID/version. |
| Feeders that only use the calls above (for example head-tracking tools) | Works unchanged | Same calls. |
| SimHub, Joystick Gremlin, vJoyFeeder (bundled stock DLL) | Works unchanged | Same reason. Older bundled DLLs that send the 108-byte position structure are accepted. |
| vJoyConf | Writes configuration as before; applying it should restart the device | It restarts the device by hardware id, which is kept. Not verified. FFB tick-boxes must stay off. |
| Games, DirectInput, `joy.cpl` | See 1..16 joysticks as today | The HID instance path changes (the child is now enumerated by VHF), so games that remember a device by instance may need rebinding once. |
| FFB feeders (`FfbStart`, `FfbRegisterGenCB`, ...) | Report "no FFB" | See below. |
| Windows 7/8, Windows 10 before 1803 | Not supported | UMDF 2.15 with driver-store install needs Windows 10 1803+. |

### What is dropped or changed

- **Force feedback.** The driver reports FFB as absent (`IS_DRV_FFB_CAP` = 0, device FFB flag never set)
  and refuses the FFB data codes. If a configured descriptor still contains the FFB collection, the HID
  device is created from it as is and Windows fails the FFB writes. Untested: how DirectInput reacts to
  that; the safe configuration is FFB off in vJoyConf.
- **Per-device initial values** (`DeviceNN\Init`): reset uses centred axes, released buttons and neutral
  POVs instead of the registry values.
- **Descriptor layout:** only descriptors whose input report is the 2.2.x layout (96 bytes) are accepted.
  Configurations written by much older vJoyConf versions are skipped until vJoyConf rewrites them.
- **`LOAD_POSITIONS` result:** returns success once the data is stored, like the hardened kernel driver.
  Stock 2.2.2.0 returns an error when HID had no read pending.
- **Event log messages, WPP tracing, the legacy `\\.\vJoy` control device:** not implemented.

## The prototype

```
core\vjcore.h, vjcore.c     device logic (open-name parsing, descriptor validation, control codes, reports)
driver\vjoyum.c             UMDF 2 shell: device, interfaces, registry read, VHF
driver\vjoyum.inf           package INF, modelled on Microsoft's hidlamparray.inf
driver\vjoyum.vcxproj       WDK project (WindowsUserModeDriver10.0, UMDF 2.15)
tests\test_core.c           host tests incl. 400,000 randomized rounds with guard pages
tests\test_abi.cpp          compile-time check against the real vJoy headers
tools\build.ps1             builds and checks everything; installs nothing
tools\sign-package.ps1      local certificate + catalog signature   (needs -Apply)
tools\install.ps1           stage package, create device            (needs -Apply)
tools\uninstall.ps1         remove device, package, certificate     (needs -Apply)
```

Build and test: `powershell -File tools\build.ps1`

### What is verified (run on 2026-12-15, this PC, WDK 10.0.26100, VS 18)

- `test_core`: 1,149,617 checks, 0 failed. Covers the no-file-name open, every truncation of a real
  descriptor, ownership, each control code with the stock buffer shapes, and randomized descriptors,
  names and requests with buffers that end at an inaccessible page.
- `test_abi`: structure sizes and offsets, all 16 control codes, VID/PID/version and device count match
  `inc/public.h` of vJoy 2.2.2.0 (static assertions).
- The real `Device01` descriptor from this PC's registry (123 bytes, written by vJoyConf 2.2.2.0) is
  accepted and yields a 96-byte input report, which is what the driver submits.
- `vjoyum.dll` compiles at warning level 4 with warnings as errors and links against `VhfUm.lib`. It
  imports `VhfUm.DLL` (present in `System32`) and exports `FxDriverEntryUm`, like Microsoft's
  `HidLampArray.dll`.
- Microsoft's `infverif /w` reports the package INF as valid. `Inf2Cat` builds the catalog with no errors.

### Install test (2026-12-15, this PC)

Done with the user's go-ahead. The stock driver package and its registry key were backed up first to
`backup-stock-vjoy\` (restore: `pnputil /add-driver backup-stock-vjoy\vjoy.inf /install` after
`tools\uninstall.ps1 -Apply -RemoveCertificate`, or run the stock vJoy installer).

- **Signing:** `pnputil /add-driver` accepted the package signed by the locally generated certificate
  (in LocalMachine Root and TrustedPublisher), with test-signing off. Signer shown by pnputil:
  "vJoy user-mode driver (local build on ...)". The private key was deleted after signing.
- **Start:** the device stack is `WUDFRd` over `vhf`; VHF created one HID game controller per configured
  device (three here, from the existing vJoyConf configuration).
- **Stock DLL** (`C:\Program Files\vJoy\x64\vJoyInterface.dll`, called from a script): `vJoyEnabled`,
  `DriverMatch` (0x222 both sides), `GetVJDStatus`, `AcquireVJD`, `GetOwnerPid`, `GetVJDAxisExist`,
  `GetVJDAxisMax`, `GetVJDButtonNumber`, `SetAxis`, `SetBtn`, `ResetVJD`, `RelinquishVJD` all behave as
  with the stock driver. `vJoyFfbCap` and `IsDeviceFfb` report no FFB.
- **Consumer side:** a raw read of the HID device returns the exact report, and `joyGetPosEx` (winmm, on
  top of DirectInput) shows the fed values (X, Y, Z, button 5) while the feeder runs.
- **The crash case:** opening the device object by its own name with no file name, which blue-screens
  `vjoy.sys` 2.2.2.0, is refused with "invalid handle" and the device keeps working.
- **Restart:** disable/enable removes and recreates the HID devices and feeding works again afterwards.
- **Blast radius, seen for real:** my first build had a start-up bug (it asked the framework for a file
  handle on the default I/O target). Windows logged "a runtime failure has occurred in user-mode driver
  vjoyum.dll", ended the host process and marked the device as failed. No blue screen. Fixed by opening
  a second I/O target by file.

Found during the test:

- **`GetNumberExistingVJD` returns 0** through the stock DLL. The driver answers correctly (16 max, 3
  existing, read directly). The stock DLL's `GetDrvStat` drops the byte count when a request completes
  asynchronously, which it always does through the user-mode reflector. Anything else in the DLL that
  shares that pattern would behave the same; `GetVJDStatus` and device info do not.
- **Current-state queries:** DirectInput reads the device state on demand; the driver now answers
  `IOCTL_HID_GET_INPUT_REPORT` through `EvtVhfAsyncOperationGetInputReport`.
- A consumer that opens the joystick after the last update sees centred axes until the next update,
  because it has no report yet. Continuous feeders hide this. Not compared with the stock driver.
- Programs that had the stock driver open (one had the DLL loaded during the swap) need a restart.
- A diagnostic control code (`VJ_IOCTL_DIAG`, function 0x9F0) returns report submit counters; it is not
  part of the stock interface.

### What is not verified

1. **Secure Boot on**, and any PC other than this one.
2. **Real feeders and consumers:** SimHub, Joystick Gremlin, vJoyFeeder, games.
3. **vJoyConf's apply/restart path**, and **DirectInput behaviour** with an FFB descriptor.
4. **Security descriptor:** the INF lets every user read/write the control interface (as stock does);
   UAC is off on this PC, so a non-elevated feeder was not tried.
5. **Driver Verifier / UMDF verifier runs, latency measurement, long runs, sleep/resume, multi-session.**
6. **Reboot:** whether the device comes back cleanly after a restart of Windows.

## Next steps

- Use it for a while with the real tools (SimHub, the screen tool, a game) and reboot once.
- Decide what to do about `GetNumberExistingVJD`: ship a fixed `vJoyInterface.dll`, or leave it.
- For a release beyond this PC: a small installer that creates the root device without the WDK's
  `devcon` and generates the certificate, an uninstaller, and a test on a Secure Boot machine.
- Fallback if some machine refuses the locally signed package: route 2b (usbip-win2 with a local USB/IP
  joystick server, reusing `core/`).
## Sources

- Microsoft, "Do UMDF drivers require signing?": https://learn.microsoft.com/en-us/archive/blogs/peterwie/do-umdf-drivers-require-signing
- Microsoft, Windows driver signing tutorial: https://learn.microsoft.com/en-us/windows-hardware/drivers/install/windows-driver-signing-tutorial
- Microsoft, Test signing: https://learn.microsoft.com/en-us/windows-hardware/drivers/install/test-signing
- Microsoft, Virtual HID Framework: https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/virtual-hid-framework--vhf-
- LizardByte libvirtualhid, Windows driver: https://docs.lizardbyte.dev/projects/libvirtualhid/latest/md_docs_2windows-driver.html
- ViGEm end of life: https://docs.nefarius.at/projects/ViGEm/End-of-Life/ and https://github.com/nefarius/ViGEmBus
- usbip-win2: https://github.com/vadimgrn/usbip-win2
- Local files: `C:\Windows\INF\hidlamparray.inf`, `C:\Windows\INF\oem49.inf`,
  `C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\shared\vhf.h`
- vJoy source used as read-only reference: a clone of https://github.com/BrunnerInnovation/vJoy
  (`inc/public.h`, `driver/sys/rawpdo.c`, `driver/sys/hid.c`, `apps/common/vJoyInterface/vJoyInterface.cpp`)

## End-user zip (2026-12-15)

`tools\build-release.ps1` assembles `dist\vjoy-usermode-driver-preview-<date>.zip` from `release\` (installer, uninstaller, README) plus the
built driver with an unsigned catalog and the source. The installer signs on the user's PC with stock Windows PowerShell and creates the
root device through SetupAPI, so it needs no WDK. Tested on the development PC by uninstalling and reinstalling from the extracted zip under
Windows PowerShell 5.1, then feeding through the stock DLL. Not tested: its stock-vJoy backup-and-replace branch, the typed-YES and elevation
prompts (run with -Yes, already elevated), a second PC, Secure Boot on.


## Complete package (preview 2)

Preview 1 shipped only the driver and expected an official vJoy to be installed for vJoyConf and `vJoyInterface.dll`.
Preview 2 adds the official 64-bit vJoy programs, copied unmodified from the vJoy 2.2.2.0 release (MIT licence; the
signatures of the signed files are checked when the zip is assembled; `THIRD-PARTY.txt` in the zip lists every file with
its SHA-256).

- **Do the stock tools work with this driver?** Tested on the development PC with the official files: `vJoyConfig -t`
  reports the devices; creating device 4 (`vJoyConfig 4 -f -a x y z -b 8`) made the driver restart and expose a fourth
  controller, and `-d 4` removed it again. vJoyConf starts and finds the driver. This is the same path as vJoyConf's Apply
  button: the tools write `HKLM\SYSTEM\CurrentControlSet\services\vjoy\Parameters\DeviceNN` and restart the device by
  disabling and enabling it by hardware id, which the driver supports. Their "repair" step does not replace the driver, even
  with the stock `vjoy.inf` still present in `Program Files\vJoy`.
- **Careful: `vJoyConfig -r` is "reset to default configuration", not "report"** (`-t` reports). It deletes the device
  descriptors.
- **Configuration can vanish when the stock driver is removed.** On the development PC the whole `services\vjoy` key,
  including the `Parameters\DeviceNN` configuration written by vJoyConf, was gone after the stock driver package had been
  removed. The installer therefore saves the `DeviceNN` keys first and puts them back before the device is created
  (`Save-VjConfig` / `Restore-VjConfig` in `release\VjLib.ps1`; it never overwrites an existing configuration).
- **Where things go:** programs to `Program Files\vJoy\x64` (the stock location, so feeders that look there keep
  working), Start Menu shortcuts, and an "Apps & features" entry under the stock installer's key
  (`{8E31F76F-...}_is1`, with `DllX64Location`), created only if missing. A manifest in `ProgramData\vJoy-usermode` records
  what was added, replaced (originals saved) or already identical, so the uninstaller undoes exactly that.
- **Tests:** `tests\test_lib.ps1` runs the installer logic against temporary folders and a temporary registry key (clean PC,
  existing stock install, file in use, configuration save and restore): 43 checks. On the development PC the zip's installer
  was then run twice (over the stock programs: 17 identical, nothing replaced) with an uninstall in between.
- **Not tested for real:** the clean-PC branch (no `Program Files\vJoy` at all) beyond the unit tests, a PC with Secure Boot
  on, and the stock-driver replacement branch of this installer version (the development PC no longer has a stock driver).
- **Winmm limit seen:** the legacy joystick API on the development PC listed only two of the three vJoy controllers (one slot
  is taken by another device); the third works (direct HID read). DirectInput was not checked.

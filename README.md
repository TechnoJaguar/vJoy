# vJoy-UserMode

vJoy as a **user-mode driver**: a replacement for the vJoy kernel driver (`vjoy.sys`) that has no kernel
code of its own and needs no bought code-signing certificate. Each user signs the driver package on
their own PC with a certificate generated there.

**Status: preview.** Preview 1 was installed and exercised on one PC (Windows 11 24H2, Secure Boot off) and reported
working by the SimHub maintainer. Preview 2 (complete package, see below) has been tested on the development PC only.
Not tested: Secure Boot on, Windows 10, SimHub and Joystick Gremlin with this build.

**Built with Claude.** This project was designed, written and tested with Claude (Anthropic's AI model) through Claude Code, working with a human maintainer who ran the tests on their own PC and decided what to publish. Read the source before you trust it. It installs a driver and adds a certificate to your PC's trust stores.

This branch (`main`) contains only the user-mode driver. The original vJoy source tree this repository
was forked from is on the `master` branch.

## Why

- `vjoy.sys` 2.2.2.0 and earlier blue-screen the PC (bugcheck 0x3B in `vjoy.sys`) when a program opens
  the device without a file name. Git Bash `find /proc` does that. See upstream issues
  [12](https://github.com/BrunnerInnovation/vJoy/issues/12),
  [14](https://github.com/BrunnerInnovation/vJoy/issues/14),
  [15](https://github.com/BrunnerInnovation/vJoy/issues/15) and
  [16](https://github.com/BrunnerInnovation/vJoy/issues/16).
- A fixed kernel driver has to be signed by Microsoft, which needs an EV certificate and a Hardware Dev
  Center account. No fixed, signed build exists.
- A user-mode driver is not subject to that rule, and a bug in it ends a host process that Windows
  restarts. It cannot blue-screen the PC.

## How it works

```
 HID clients (DirectInput, RawInput, joy.cpl)       feeders: vJoyInterface.dll (stock, unchanged)
              |                                                    |
 HID game controllers, VID 1234 / PID BEAD          GUID_DEVINTERFACE_VJOY \ Device_000..Device_016
 (created by vhf.sys)                                              |
              |                                                    |
 vhf.sys (Microsoft, inbox)  <------  vjoyum.dll in WUDFHost.exe (user mode, this project)
```

A UMDF 2 driver sits on Microsoft's inbox Virtual HID Framework. It keeps the stock vJoy control
interface (same interface GUID, device paths, control codes and vJoyConf registry configuration), so
the stock `vJoyInterface.dll` 2.2.x works against it unchanged. [DESIGN.md](DESIGN.md) has the route
comparison, the evidence and the test results.

## What works and what does not

| | |
|---|---|
| Devices, axes, buttons, POVs | Up to 16 devices, 16 axes, 128 buttons, 4 POV hats, as configured by vJoyConf 2.2.x |
| Official `vJoyInterface.dll` 2.2.2 | Works unchanged: enable check, status, acquire, relinquish, axis and button queries, `SetAxis`, `SetBtn`, `UpdateVJD`, reset |
| Force feedback | **Not supported.** The driver reports "no FFB". Turn FFB off in vJoyConf |
| `GetNumberExistingVJD()` | Returns 0 through the stock DLL (the DLL mishandles requests that complete asynchronously) |
| Windows versions | 64-bit Windows 10 1803 or later, Windows 11. No Windows 7/8 |
| vJoyConf, vJoyConfig, vJoyFeeder, vJoyList, JoyMonitor, vJoyInterface.dll | **Included in the release zip** (64-bit), copied unmodified from the official vJoy 2.2.2.0 release, so vJoy does not have to be installed first. Not included: 32-bit programs |

Not tested: Secure Boot on, Windows 10, SimHub, Joystick Gremlin, vJoyConf's Apply button, sleep and
resume, feeders running without administrator rights.

## Install

Download the zip from [Releases](../../releases), extract it, close every program that uses vJoy and
run `Install.cmd`. It prints what it will do and waits for a typed `YES`. Then it:

1. creates a code-signing certificate on your PC and signs the driver catalog with it,
2. trusts that certificate on your PC (Trusted Root and Trusted Publishers),
3. deletes the certificate's private key,
4. copies the vJoy programs to `Program Files\vJoy\x64` with Start Menu shortcuts and an "Apps & features" entry,
5. saves your vJoy device configuration, backs up and removes a stock vJoy driver if one is installed (the two
   cannot coexist), and restores the configuration,
6. adds the driver to the driver store and creates the vJoy device.

No test-signing mode, no boot or Secure Boot change. `Uninstall.cmd` removes the device, the driver
package, the certificate and the programs it copied (files that were already there are left, files it replaced are put back). Read [release/README.txt](release/README.txt) first, in particular
"What you are trusting": the driver files are signed by nobody until your own PC signs them, so only
install a zip you got from a source you trust, or build it yourself.

## Build

Needs Visual Studio with the C++ tools and the Windows Driver Kit (developed with WDK 10.0.26100).

```powershell
powershell -File tools\build.ps1          # host tests, driver DLL, package, INF verifier
powershell -File tools\build-release.ps1  # the end-user zip in dist\ (needs an installed official vJoy 2.2.2.0 for its programs; -AppsDir)
```

`build.ps1` installs nothing. Its ABI cross-check compiles against `inc\public.h` of a vJoy 2.2.2 source
tree; pass `-VJoySource <path>` or it is skipped.

Layout:

```
core\      device logic in portable C (open-name parsing, descriptor validation, control codes, reports)
driver\    UMDF 2 shell, INF, project
tests\     host tests of core\, and a compile-time check against the real vJoy headers
release\   end-user installer, uninstaller and README (what goes in the zip)
tools\     build scripts; developer install scripts that use the WDK's tools
```

## Licence and origin

MIT, see [LICENSE](LICENSE). vJoy is by Shaul Eizikovich and contributors; this project is a new
implementation of the vJoy 2.2.2.0 device interface as published at
[BrunnerInnovation/vJoy](https://github.com/BrunnerInnovation/vJoy). It is not made or endorsed by the
vJoy authors or by Brunner Elektronik AG. Provided as is, without warranty.

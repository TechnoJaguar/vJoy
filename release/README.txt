vJoy user-mode driver - PREVIEW 2
=================================

A replacement for the vJoy kernel driver (vjoy.sys) that runs in user mode, packaged together with
the vJoy programs (vJoyConf, vJoyFeeder, vJoyList, JoyMonitor and vJoyInterface.dll). You do not
need to install vJoy first.

It exists because vjoy.sys 2.2.2.0 and earlier can blue-screen the PC (bugcheck 0x3B in vjoy.sys
when a program opens the device without a file name, for example Git Bash "find /proc"), and no
fixed, signed build of the kernel driver is available.

This driver has no kernel code of its own. If it has a bug, Windows restarts the driver's host
process; it cannot blue-screen the PC.

BUILT WITH CLAUDE
This driver was designed, written and tested with Claude (Anthropic's AI model) through Claude
Code, working with a human maintainer who ran the tests on their own PC. Read the source before
you trust it: it installs a driver and adds a certificate to your PC's trust stores.

STATUS: preview. Preview 1 was installed and exercised on one PC and reported working by a second
person (the SimHub maintainer). This preview 2 adds the vJoy programs and an installer that
saves your vJoy configuration; that installer has been tested on the development PC only. Not
tested: Secure Boot on, Windows 10, SimHub with this build, Joystick Gremlin. Use it if you are
comfortable undoing it (Uninstall.cmd).


Install
-------
1. Extract the whole zip to a folder.
2. Close every program that uses vJoy (vJoyConf, vJoyFeeder, feeders, SimHub, Joystick Gremlin,
   games).
3. Double-click Install.cmd and approve the administrator prompt.
4. Read the plan it prints and type YES.
5. Restart the programs that use vJoy.

Needs 64-bit Windows 10 version 1803 or later, or Windows 11. Nothing else: no developer tools,
no test-signing mode, no boot or Secure Boot change, no reboot expected, and no earlier vJoy
installation.

Afterwards use Start Menu > vJoy > "Configure vJoy" to set up devices, axes and buttons, and
"vJoy Device List" to see what is installed.

Uninstall: Start Menu > vJoy > "Uninstall vJoy user-mode driver", "Apps & features", or
Uninstall.cmd in this folder.


What the installer does
-----------------------
1. Creates a code-signing certificate on your PC and signs the driver's catalog with it.
   Windows only installs driver packages that are signed by a certificate the PC trusts.
   Nobody bought a certificate for this driver; you make your own, for your PC only.
2. Adds that certificate to your PC's Trusted Root and Trusted Publishers stores.
3. Deletes the certificate's private key.
4. Copies the vJoy programs to C:\Program Files\vJoy\x64 and adds Start Menu shortcuts and an
   "Apps & features" entry. Files that are already there and identical are left alone; different
   ones are saved to C:\ProgramData\vJoy-usermode\replaced-app-files and put back on uninstall.
5. If a stock vJoy driver is installed: saves your device configuration, backs the driver up to
   C:\ProgramData\vJoy-usermode\stock-vjoy-backup, removes it (the two cannot be installed
   together, because this driver takes over vJoy's device and interface), and restores your
   device configuration.
6. Adds the driver to the Windows driver store and creates the vJoy device.

A log is written to C:\ProgramData\vJoy-usermode\install.log.


What you are trusting
---------------------
- The certificate is generated on your PC. It is not shipped in this zip and never leaves
  your PC. Its private key is deleted right after the one signature is made, so neither
  you nor anyone else can sign anything more with it. What stays in your trust stores is
  the public certificate only.
- You are trusting the files in the "driver" folder: vjoyum.dll (the driver), vjoyum.inf
  and vjoyum.cat. They are not signed by anyone until your own PC signs them. Only install
  this if you got the zip from a source you trust, or build it yourself from the "source"
  folder (see source\DESIGN.md; it needs Visual Studio and the Windows Driver Kit).
- The programs in "apps\x64" are not built by this project. They are copied unmodified from the
  official vJoy 2.2.2.0 release. Where that release signs a file, the signature is intact; check
  it in the file's Properties. THIRD-PARTY.txt lists every file with its version, signer and
  SHA-256.
- The driver runs in a Windows driver host process (WUDFHost.exe) as a restricted
  service account, not in the kernel.
- Uninstall removes the certificate again.


What works and what does not
----------------------------
Keeps:
- The vJoy device as programs know it: up to 16 devices, 16 axes, 128 buttons, 4 POV hats.
- The vJoyInterface.dll interface. The official vJoyInterface.dll 2.2.x works unchanged, so feeders
  do not need to be changed or rebuilt.
- Your existing vJoyConf configuration (number of devices, axes, buttons).
- vJoyConf (including Apply), vJoyConfig, vJoyList, vJoyFeeder and JoyMonitor, from the official release.

Does not have:
- Force feedback. The driver reports "no FFB". Turn FFB off for every device in vJoyConf.
- 32-bit programs: only the 64-bit vJoyInterface.dll is included. A 32-bit feeder brings its own
  32-bit DLL, which also works.

Known differences:
- GetNumberExistingVJD() in the official vJoyInterface.dll returns 0 with this driver. Device
  status, acquiring and feeding are not affected.
- Tools that show the product name see "HID VHF Driver / Microsoft" instead of
  "vJoy - Virtual Joystick". Games list the devices as "HID-compliant game controller" either way.
- Windows sees the joysticks as new devices. A game that remembers a joystick by its
  hardware instance may ask you to bind its axes and buttons again, once.
- A program that starts reading a joystick sees centred axes until the feeder sends its
  next update.
- Device configurations written by vJoy versions before 2.2 are ignored until vJoyConf
  2.2.x saves them again.

Not tested: Secure Boot on, Windows 10, SimHub and Joystick Gremlin with this build, sleep and
resume, feeders that run without administrator rights.


If it does not work
-------------------
- "Windows refused the driver package": look at C:\ProgramData\vJoy-usermode\install.log.
  Some company-managed PCs block locally trusted certificates or driver installs by policy.
- "These files are in use": close vJoyConf, vJoyFeeder, JoyMonitor and every program that uses
  vJoy, then run Install.cmd again.
- The device shows a warning in Device Manager (Human Interface Devices, "vJoy Device
  (user-mode driver)"): open Event Viewer, Windows Logs, System, and look for entries from
  "DriverFrameworks-UserMode" naming vjoyum.dll.
- A feeder says vJoy is not installed or the device is busy: close and restart the feeder;
  only one program can own a vJoy device at a time.
- To go back to stock vJoy: run Uninstall (answer YES to restoring the stock driver backup if you
  had one), then install vJoy from its own installer.


Licence and origin
------------------
This driver is a new implementation of the vJoy device interface. vJoy is by Shaul
Eizikovich and contributors (MIT licence); this package follows the interface of vJoy
2.2.2.0 as published at github.com/BrunnerInnovation/vJoy and includes its programs
unmodified (see THIRD-PARTY.txt). It is not made or endorsed by the vJoy authors or by
Brunner Elektronik AG. It is provided as is, without warranty of any kind; see LICENSE.txt.

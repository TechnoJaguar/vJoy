vJoy user-mode driver - PREVIEW
================================

A replacement for the vJoy kernel driver (vjoy.sys) that runs in user mode.
It exists because vjoy.sys 2.2.2.0 and earlier can blue-screen the PC (bugcheck 0x3B
in vjoy.sys when a program opens the device without a file name, for example Git Bash
"find /proc"), and no fixed, signed build of the kernel driver is available.

This driver has no kernel code of its own. If it has a bug, Windows restarts the driver's
host process; it cannot blue-screen the PC.

BUILT WITH CLAUDE
This driver was designed, written and tested with Claude (Anthropic's AI model) through Claude Code, working with a human maintainer who ran the tests on their own PC. Read the source before you trust it: it installs a driver and adds a certificate to your PC's trust stores.

STATUS: preview. It has been installed and exercised on ONE PC (Windows 11 24H2, Secure
Boot off). It has not been tested on a PC with Secure Boot on, on Windows 10, or with every
feeder and game. Use it if you are comfortable undoing it (Uninstall.cmd).


Install
-------
1. Extract the whole zip to a folder.
2. Close every program that uses vJoy (feeders, SimHub, Joystick Gremlin, games).
3. Double-click Install.cmd and approve the administrator prompt.
4. Read the plan it prints and type YES.
5. Restart the programs that use vJoy.

Needs 64-bit Windows 10 version 1803 or later, or Windows 11. Nothing else: no developer
tools, no test-signing mode, no boot or Secure Boot change, no reboot expected.

Uninstall: double-click Uninstall.cmd.


What the installer does
-----------------------
1. Creates a code-signing certificate on your PC and signs the driver's catalog with it.
   Windows only installs driver packages that are signed by a certificate the PC trusts.
   Nobody bought a certificate for this driver; you make your own, for your PC only.
2. Adds that certificate to your PC's Trusted Root and Trusted Publishers stores.
3. Deletes the certificate's private key.
4. If a stock vJoy driver is installed, backs it up to
   C:\ProgramData\vJoy-usermode\stock-vjoy-backup and removes it. The two cannot be
   installed together, because this driver takes over vJoy's device and interface.
5. Adds the driver to the Windows driver store and creates the vJoy device.

A log is written to C:\ProgramData\vJoy-usermode\install.log.


What you are trusting
---------------------
- The certificate is generated on your PC. It is not shipped in this zip and never leaves
  your PC. Its private key is deleted right after the one signature is made, so neither
  you nor anyone else can sign anything more with it. What stays in your trust stores is
  the public certificate only.
- You are trusting the files in the "driver" folder: vjoyum.dll (the driver), vjoyum.inf
  and vjoyum.cat. They are not signed by anyone until your PC signs them. Only install
  this if you got the zip from a source you trust, or build it yourself from the "source"
  folder (see source\DESIGN.md; it needs Visual Studio and the Windows Driver Kit).
- The driver runs in a Windows driver host process (WUDFHost.exe) as a restricted
  service account, not in the kernel.
- Uninstall.cmd removes the certificate again.


What works and what does not
----------------------------
Keeps:
- The vJoy device as programs know it: up to 16 devices, 16 axes, 128 buttons, 4 POV hats.
- The vJoyInterface.dll interface. The stock vJoyInterface.dll (2.2.x) works unchanged,
  so feeders do not need to be changed or rebuilt.
- Your existing vJoyConf configuration (number of devices, axes, buttons).

Does not have:
- Force feedback. The driver reports "no FFB". Turn FFB off for every device in vJoyConf.
- vJoyConf, vJoyList, vJoyFeeder and vJoyInterface.dll are NOT in this zip. If you had
  stock vJoy installed, its programs stay in Program Files\vJoy and keep working. On a PC
  that never had vJoy, one device with 8 axes and 32 buttons is created; to change that
  you need vJoyConf from a stock vJoy 2.2.x installation.

Known differences:
- GetNumberExistingVJD() in the stock vJoyInterface.dll returns 0 with this driver. Device
  status, acquiring and feeding are not affected.
- Windows sees the joysticks as new devices. A game that remembers a joystick by its
  hardware instance may ask you to bind its axes and buttons again, once.
- A program that starts reading a joystick sees centred axes until the feeder sends its
  next update.
- Device configurations written by vJoy versions before 2.2 are ignored until vJoyConf
  2.2.x saves them again.

Not tested: Secure Boot on, Windows 10, SimHub, Joystick Gremlin, vJoyConf's Apply button,
sleep and resume, feeders that run without administrator rights.


If it does not work
-------------------
- "Windows refused the driver package": look at C:\ProgramData\vJoy-usermode\install.log.
  Some company-managed PCs block locally trusted certificates or driver installs by policy.
- The device shows a warning in Device Manager (Human Interface Devices, "vJoy Device
  (user-mode driver)"): open Event Viewer, Windows Logs, System, and look for entries from
  "DriverFrameworks-UserMode" naming vjoyum.dll.
- A feeder says vJoy is not installed or the device is busy: close and restart the feeder;
  only one program can own a vJoy device at a time.
- To go back to stock vJoy: run Uninstall.cmd, then install vJoy from its own installer.


Licence and origin
------------------
This driver is a new implementation of the vJoy device interface. vJoy is by Shaul
Eizikovich and contributors (MIT licence); this package follows the interface of vJoy
2.2.2.0 as published at github.com/BrunnerInnovation/vJoy. It is not made or endorsed by
the vJoy authors or by Brunner Elektronik AG. It is provided as is, without warranty of
any kind; see LICENSE.txt.

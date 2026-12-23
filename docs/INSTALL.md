# Install Conjunction OS

You need a USB stick (8 GB or bigger), a PC with an Intel or AMD processor made in roughly the last
10 years, 8 GB of memory and 60 GB of free disk space.

> **Back up your files first.** Conjunction is a preview. It has been tested in a virtual
> machine, not on a wide range of real PCs. Don't install it on your only computer yet.

## 1. Download

Get **Conjunction-Installer.iso** from the [releases page](https://github.com/echo-ilovech3ss/conjunction/releases).
It downloads the rest of the system while installing, so the PC needs Wi-Fi or a network cable.

No internet on that PC? Download and open **Get-Conjunction-Offline.cmd** on a Windows PC instead. It
fetches the full installer. Windows may warn you about it because it is not signed: choose
*More info*, then *Run anyway*.

## 2. Put it on a USB stick

1. Install [balenaEtcher](https://etcher.balena.io) or [Fedora Media Writer](https://fedoraproject.org/workstation/download).
2. Choose the file you downloaded, choose your USB stick, and start.
   **Everything on the USB stick is erased.**

## 3. Start the PC from the USB stick

1. Leave the stick in and turn the PC off.
2. Turn it on and keep tapping the boot menu key: usually **F12**, **F9** (HP), **F8** (ASUS desktop),
   **Esc** or **F2**.
3. Choose the USB stick, then **Check the USB stick, then install** (it also starts by itself).

## 4. Follow the steps

Pick your language, connect to Wi-Fi, check the time zone, and choose where to install:

* **Use entire disk** erases everything on that disk, including other systems.
* **Share disk with other operating systems** keeps what's there. The installer names the systems it
  found: Windows, Ubuntu, macOS and so on. You need free space first. In Windows, open *Disk
  Management*, right-click your main drive, and choose *Shrink Volume*.

Check the disk name and size carefully before you continue. Then choose your name and password, and start.

> **Windows "dynamic" disks:** don't install onto one. Disk Management shows *Dynamic* under the disk number.
> The one exception is a disk that already has Linux on it: choose **Replace Linux next to Windows (advanced)** in the
> USB stick's first menu. It erases only that Linux, shows you what is erased and what is kept, and asks twice.

> **Already have Fedora?** Install Conjunction on a different drive. Both use the same startup folder, so on
> one drive the newer one replaces the older one in the startup menu.

When it finishes, restart and remove the USB stick. A short setup helps you with the rest.

## More than one system on your PC

Click the **&** in the top left corner and choose *Restart into Windows*, *Restart into Debian*, or whatever
else you have. The list fills itself in. PCs with an old-style (non-UEFI) startup don't show it: use the
startup menu key from step 3 instead.

## If something goes wrong

* **Black screen when starting the installer:** choose *Having trouble?*, then *safe graphics mode*.
* **NVIDIA card with Secure Boot on:** the basic driver is used. Turn Secure Boot off in the PC's setup
  screen to be offered the faster one.
* **An update caused a problem:** open *Settings > Updates* and choose *Go back to previous version*.
* **Anything else:** [tell us what happened](https://github.com/echo-ilovech3ss/conjunction/issues).

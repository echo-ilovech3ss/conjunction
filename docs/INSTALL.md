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
3. Choose the USB stick, then **Install Conjunction OS**.

## 4. Follow the steps

Pick your language, connect to Wi-Fi, check the time zone, and choose where to install:

* **Whole disk** erases everything on that disk, including Windows.
* **Free space** keeps what's there. Make room in Windows first: open *Disk Management*, right-click
  your main drive, and choose *Shrink Volume*.

Check the disk name and size carefully before you continue. Then choose your name and password, and start.

> **Windows "dynamic" disks:** don't install onto one. Disk Management shows *Dynamic* under the disk number.

When it finishes, restart and remove the USB stick. A short setup helps you with the rest.

## If something goes wrong

* **Black screen when starting the installer:** choose *Troubleshooting*, then *basic graphics mode*.
* **NVIDIA card with Secure Boot on:** the basic driver is used. Turn Secure Boot off in the PC's setup
  screen to be offered the faster one.
* **An update caused a problem:** open *Settings > Updates* and choose *Go back to previous version*.
* **Anything else:** [tell us what happened](https://github.com/echo-ilovech3ss/conjunction/issues).

**Conjunction OS is a preview.** Every release is installed and started in a virtual machine before it is
published, but it has not been tested on a real PC yet. Installing
next to Windows and system updates are untested too. Use a spare computer, and back up your files first.

## Download

| File | Who it's for |
|---|---|
| **Conjunction-Installer.iso** | Most people. Small download; the PC needs Wi-Fi or a cable while installing. |
| **Get-Conjunction-Offline.cmd** | For PCs without internet. Run it on Windows and it downloads the full installer for you. |

Then follow the [step-by-step install guide](https://github.com/echo-ilovech3ss/conjunction/blob/@TAG@/docs/INSTALL.md).

The `.part` files are pieces of the offline installer, and `SHA256SUMS.txt` lets you check downloads. You can ignore both.
On Linux or a Mac, join the pieces with `cat Conjunction-Offline.iso.*.part > Conjunction-Offline.iso`.

## Good to know

* Works on PCs with Intel or AMD processors. Not on Macs, phones or ARM laptops.
* Newer NVIDIA cards (GTX 16, RTX 20 and later) get the right driver automatically if Secure Boot is off.
* Some Windows apps and most games with kernel anti-cheat don't work.
* The first time you open a Windows app, a box about "Wine Mono" may appear. Choose *Install* and wait for it to finish.

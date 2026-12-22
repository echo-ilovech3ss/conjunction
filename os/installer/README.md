# Conjunction installer

`build-iso.sh` builds two installers from one source:

| File | Contents | Needs internet while installing |
|---|---|---|
| `Conjunction-Installer.iso` | Installer only (fits in one GitHub release file) | Yes, Wi-Fi or cable |
| `Conjunction-Offline.iso` | Installer plus the whole OS | No |

Both use Fedora's signed boot chain (Secure Boot works) and Anaconda's step-by-step
Web UI. The presets live in `interactive-defaults.ks` rather than a normal kickstart,
because Anaconda skips the wizard when it is given a kickstart file.

Safety rule: nothing here may choose, clear or format a disk. The person installing always
does that in the wizard.

`detect-source.sh` picks the OS image. PCs with an NVIDIA card that the open kernel module supports
(GTX 16 / RTX 20 and newer) get the NVIDIA image, unless Secure Boot is on: the
module is unsigned, so it would not load. Everything else gets the standard image.

Boot options for testing: `conj.image=<registry ref>` overrides the image.

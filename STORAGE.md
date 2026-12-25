# Sparrow OS 0.10 — native storage preview

The kernel discovers a firmware-assigned PCI bus-0 AHCI controller (class 01/06/01), maps its register page supervisor-only / non-executable, takes ownership where BOH is advertised, configures DMA structures in kernel-owned aligned pages, and polls one command slot per discovered port. It issues only ATA IDENTIFY DEVICE (0xEC) and READ DMA EXT (0x25), for 512-byte logical sectors and LBA48. Timeouts fail closed and retain the static DMA buffers. No disk-write, format, erase, installer, NCQ, interrupt completion, reset or hot-plug command exists.

After ExitBootServices the native code checks protective MBR, primary GPT revision/header/CRC and entry-array CRC, and mounts the first EFI partition as FAT32. It bounds all offsets to the selected partition, checks the BPB and cluster numbers, skips deleted/volume/long-name entries, and can list short names in a bounded root directory and read a file up to 64 KiB with strict end-of-chain checking. It does not repair malformed media, traverse arbitrary subdirectories, implement a writable filesystem, or verify backup GPT during runtime. CRC is not authentication.

## Supported and planned media

| Media | 0.10 status |
|---|---|
| SATA HDD | QEMU AHCI device with 7200-RPM IDENTIFY flag tested, read-only |
| SATA SSD | QEMU AHCI device with nonrotating IDENTIFY flag tested, read-only |
| External SATA devices | Not tested; same controller interface only |
| NVMe SSD | Planned separate PCIe NVMe driver |
| USB flash / USB external HDD/SSD | Planned USB host and mass-storage drivers |
| SD / microSD cards | Planned SD host controller / USB reader support |
| Optical CD/DVD | Planned ATAPI/packet and ISO9660 |
| FAT32 | GPT first EFI partition, 512B logical sector, root short names, read-only |
| exFAT, NTFS, ext filesystems | Planned, separate implementations and tests |
| 4Kn sectors, hot-plug, writing, installer | Not implemented |

## Test disks and launch

- build/SparrowOS-0.10.img (or SparrowOS-0.10.vdi) — primary boot HDD fixture.
- build/SparrowMedia-0.10.img — second nonboot SATA SSD fixture: MEDIA.TXT (two noncontiguous clusters) and DISKAPP.SPX (independently built, not in the boot catalog).
- tests/smoke.py attaches both images to QEMU q35's AHCI ports, with explicit virtual rotational/nonrotational flags. The images are snapshots; original hashes are compared unchanged.
- F7 STORAGE: select device 1/2, R read test, A execute the disk-only SPX from the selected second device. This is a controlled VM demonstration, not a general-purpose application installer.
- F2: disks, disktest, diskrun.

Only virtual machines, no physical hardware or working-disk installation. For delivery on real hardware, DMA isolation, controller handoff/PCI enumeration, device removal, error recovery and security review need further implementation. Hardware interface standards are not imported source code. See SOURCES.md.

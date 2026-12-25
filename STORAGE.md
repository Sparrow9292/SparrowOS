# Sparrow OS 0.11 — native read-only block devices

The original block registry presents logical 512-byte sectors to the filesystem. Each device registers its transport, unit, capacity, model and read callback. The common API enforces bounds and tracks successful/failed reads, isolates a failed device without disabling the others, and has no write entry point.

## Drivers

- PCI configuration mechanism 1, bus zero in this preview. Firmware-assigned BAR register pages mapped supervisor-only / non-executable / uncached; 64-bit NVMe BAR supported within the lower canonical address range.
- AHCI SATA: one controller, one command slot per discovered port, IDENTIFY DEVICE (0xEC) and READ DMA EXT (0x25) only, 512-byte sectors and LBA48; polled completion.
- NVMe PCIe: one controller, namespace 1, 512-byte NVM LBA format without metadata or protection information, 4 KiB memory pages. Controller enable/disable, aligned Admin SQ/CQ and one I/O SQ/CQ, depth eight, one outstanding command, CID and CQ phase/head validation with ring wrap, IDENTIFY controller and namespace, Set Features Number of Queues, Create I/O Completion/Submission Queue, NVM READ (0x02) only. No NVM write, trim or format path; polled completion. Static DMA pages remain reserved after timeouts.

After ExitBootServices, the same native GPT/FAT32 reader works over SATA and NVMe. It checks protective MBR, primary GPT revision/header/CRC and entry-array CRC, and mounts the first EFI partition as FAT32. It bounds offsets and validates BPB/cluster chains. Root short-name listing and file reading up to 64 KiB; no writes, repair, arbitrary subdirectories or backup GPT validation at runtime. CRC is not authentication.

| Media | 0.11 status |
|---|---|
| SATA HDD | QEMU AHCI device with 7200-RPM IDENTIFY flag tested, read-only |
| SATA SSD | QEMU AHCI device with nonrotating IDENTIFY flag tested, read-only |
| NVMe SSD | QEMU PCIe NVM controller namespace 1, read-only; separate NVMe-only UEFI boot tested |
| External SATA devices | Not tested; same controller interface only |
| USB flash / USB external HDD/SSD | Planned USB host and mass-storage drivers |
| SD / microSD cards | Planned SD host controller / USB reader support |
| Optical CD/DVD | Planned ATAPI/packet and ISO9660 |
| FAT32 | GPT first EFI partition, 512B logical sector, root short names, read-only |
| exFAT, NTFS, ext filesystems | Planned, separate implementations and tests |
| 4Kn sectors, hot-plug, writing, installer | Not implemented |

## Test disks and launch

- build/SparrowOS-0.11.img (or SparrowOS-0.11.vdi) — primary boot fixture.
- build/SparrowMedia-0.11.img — nonboot SATA SSD fixture: MEDIA.TXT (two noncontiguous clusters) and DISKAPP.SPX (independently built, not in boot catalog).
- build/SparrowNvme-0.11.img — nonboot NVMe fixture: NVME.TXT (two noncontiguous clusters with distinct data) and NVMEAPP.SPX (independently built, not in boot catalog).
- tests/smoke.py attaches three images to QEMU q35's AHCI ports and PCIe NVMe device, runs actual keyboard UI. The inputs are snapshots; original hashes are compared unchanged.
- TEST_NVME_BOOT=1 python3 tests/smoke.py attaches the primary image exclusively as an NVMe boot device.
- F7 STORAGE: select 1/2/3, R read test, A execute the disk-only SPX from selected data device. F2: disks, disktest, diskrun, nvmerun.

Only virtual machines, no physical hardware or working-disk installation. For delivery on real hardware, DMA isolation, comprehensive PCI enumeration, controller handoff/PCI power, queue/error handling, namespaces, device removal, and security review need further implementation. Hardware interface standards are not imported source code. See SOURCES.md.

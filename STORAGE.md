# Sparrow OS 0.12 — native read-only block devices

The original common registry exposes logical 512-byte sectors. Each transport registers capacity, model and a read callback. Range checks, counters and failure isolation apply uniformly. There is no block-write API.

## Drivers

- PCI configuration mechanism 1, bus zero in this preview, firmware-assigned MMIO mappings supervisor-only / non-executable.
- AHCI SATA: one controller, one command slot per discovered port. IDENTIFY DEVICE and READ DMA EXT, 512-byte sectors, LBA48; polling.
- NVMe PCIe: one controller, namespace 1, 512-byte format without metadata/PI, aligned Admin and I/O queue pair, depth eight, one outstanding command, CID/CQ phase validation, NVM READ; polling.
- EHCI USB 2.0: one direct high-speed root-port Mass Storage device, standard USB control enumeration (device/config descriptors, SET_ADDRESS, SET_CONFIGURATION), bounded interface/endpoint parser, DMA QH/qTD asynchronous schedule with explicit stop before reuse. PIT channel 2 provides bounded port reset/recovery waits before channel 0 starts. Bulk endpoints use BOT (CBW and CSW validation, data toggles), SCSI INQUIRY, TEST UNIT READY, REQUEST SENSE, READ CAPACITY(10), READ(10), LUN 0, 512-byte sectors; one command at a time. No xHCI, hubs, USB3/UAS, hotplug, general USB classes, or disk writes. Static DMA pages retained on failure.

After ExitBootServices, the same native GPT/FAT32 reader works over SATA, NVMe and USB. It validates primary GPT header/entry CRC, partition bounds, BPB and cluster chains. Root short-name listing and file reading up to 64 KiB; no writes, repair, arbitrary subdirectories or backup GPT validation at runtime. A read-only fragmentation inspector counts clusters and contiguous extents of a bounded file. CRC is not authentication.

| Media | 0.12 status |
|---|---|
| SATA HDD | QEMU AHCI device marked 7200 RPM, read-only |
| SATA SSD | QEMU AHCI nonrotating device, read-only |
| NVMe SSD | QEMU PCIe namespace 1, read-only |
| USB flash / USB external HDD/SSD | One emulated EHCI high-speed BOT mass-storage device, read-only; compatible physical devices not tested |
| USB-C/USB3/xHCI/UAS | Planned |
| SD / microSD cards | Planned SD host controller / USB reader support |
| Optical CD/DVD | Planned ATAPI and ISO9660 |
| FAT32 | GPT first EFI partition, 512B logical sector, root short names, read-only |
| exFAT, NTFS, ext filesystems | Planned, separate implementations and tests |
| Formatting, HDD defragmentation, SSD TRIM | Planned; first read-only fragmentation analysis implemented, see DISK_MANAGEMENT.md |

## Test disks and launch

- build/SparrowOS-0.12.img (or SparrowOS-0.12.vdi) — primary boot fixture.
- build/SparrowMedia-0.12.img — SATA SSD fixture: MEDIA.TXT and DISKAPP.SPX.
- build/SparrowNvme-0.12.img — NVMe fixture: NVME.TXT and NVMEAPP.SPX.
- build/SparrowUsb-0.12.img — USB BOT fixture: USB.TXT and USBAPP.SPX. Each text file contains two noncontiguous clusters and a distinct test pattern. The SPX files are independently compiled, not embedded in boot catalog.
- tests/smoke.py attaches four images to QEMU q35 AHCI, NVMe and EHCI; original hashes are compared unchanged. Can also test an NVMe-only or USB-only UEFI boot.
- F7 STORAGE: select 1–4, R read test, A execute the disk-only SPX, F read-only fragmentation analysis. F2: disks, disktest, diskrun, nvmerun, usbrun, fragcheck.

Only virtual machines, no physical hardware or working-disk installation. For delivery on real hardware, DMA isolation, comprehensive PCI enumeration, controller handoff/PCI power, queue/error handling, namespaces, USB reset recovery, device removal, and security review need further implementation. Hardware interface standards are not imported source code. See SOURCES.md.

## 0.13: изолированный RAM FORMAT LAB
Нативный F8 форматирует только выделенный объект памяти. Общий реестр видит его как DISK_RAM после запроса плана; физические драйверы не имеют операций записи. 66 MiB логически, 64 MiB FAT32, резервные GPT/BPB/FSInfo, зеркальные FAT, пустой корень. Тестовый файл создаётся только отдельной командой и исчезает после повторного формата. Подтверждение обязательно; отмена сохраняет существующие данные. Не является установщиком или поддержкой форматирования физических устройств.

## 0.14: файловые операции RAM
В изолированном объекте FAT32 поддерживаются 8 файлов до 32 KiB с короткими ASCII-именами. Создание/изменение/удаление проверяют две FAT и корень, фиксированные непересекающиеся цепочки, границы и прочитанное содержимое. RAM-откат при ошибке, не журнал при выключении питания. Физические устройства только для чтения. Файлы и темы исчезают при перезагрузке.

## 0.15
VM LAB: специализированные две записи темы и ATA flush только для синтетического носителя. Обычная сборка остаётся read-only для внешних носителей, нет общего write API.

## 0.16
Два банка по 65 секторов: заголовок и данные. Восстановление только в пустой RAM; новая запись в неактивный банк; обычная сборка read-only.

## 0.20
Read-only поиск по абсолютному пути и вложенным каталогам на поддерживаемом FAT32; VFAT LFN UTF-16, короткие ASCII-имена и импорт в RAM. См. [PATHS.md](PATHS.md).

## 0.21
Короткие вложенные каталоги на изолированном RAM FAT32; VM-only двухбанковый снимок дерева. См. [TREE_LAB.md](TREE_LAB.md).

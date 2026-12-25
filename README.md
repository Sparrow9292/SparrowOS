# Sparrow OS 0.12 — Developer Preview
Независимая экспериментальная ОС для x86-64 с UEFI. Собственный загрузчик, ядро, физическая и виртуальная память, таблицы процессора, обработчики исключений, системный таймер, планировщик задач, первые пользовательские адресные пространства и системные вызовы, ранний терминал и графический вывод. Это настоящий загрузочный образ, не визуальный макет. Linux, BSD, Windows, macOS, чужие готовые системные библиотеки или драйверы в образ не включены. Встроенное ПО UEFI и внешние инструменты разработки не являются частью распространяемого образа. До полноценной дистрибуции необходим аудит прав, названия и безопасности.

## Реализовано в 0.12
- Собственный USB 2.0 EHCI: обнаружение PCI-контроллера, переход под управление ядра, сброс root-порта, стандартные управляющие запросы, чтение USB-дескрипторов, выбор конфигурации, очереди DMA и поллинг. Поддержка одного прямого high-speed устройства Mass Storage/Bulk-Only, LUN 0, 512-байтовые сектора. Сторонний USB-стек не импортирован.
- Собственный BOT/SCSI транспорт: CBW/CSW, проверка тега, статуса и остатка, синхронизация data toggle, INQUIRY, TEST UNIT READY, REQUEST SENSE, READ CAPACITY(10), READ(10). Через общий блочный интерфейс четыре виртуальных устройства читаются одновременно: SATA HDD, SATA SSD, NVMe SSD, USB mass storage. Никаких команд записи.
- Нативное чтение GPT/FAT32 с USB: USB.TXT с несмежными кластерами и отдельный USBAPP.SPX (не встроен в ядро). В F7 выбраны три дополнительных устройства, каждое запустило отдельное приложение на CPL3. В двух полных VM и отдельной загрузке UEFI с единственного USB тесты прошли. В каждой полной VM 289 динамических задач создано/освобождено; 6 постоянных физических аллокаций сохранены. Исходные образы неизменны по SHA-256.
- Первый шаг к дефрагментации: F7 F / F2 fragcheck анализирует FAT-цепочку выбранного тестового файла и считает кластеры и непрерывные области. Тестовый файл: 2 кластера, 2 области. Анализ исключительно read-only. [План форматирования, дефрагментации и TRIM](DISK_MANAGEMENT.md) с защитой данных.
- [Описание носителей и ограничений](STORAGE.md). F7: 1–4 — выбор устройства, R — тест чтения, A — запуск SPX, F — анализ фрагментации. F2: disks, disktest, diskrun, nvmerun, usbrun, fragcheck.
- Сохранены оригинальный Sparrow Dot и знак «Грани», многозадачность, изоляция, SPX1 и предыдущие механизмы. Интерактивное приветствие первого запуска — отдельно в репозитории interface/welcome; установщик пока не реализован.

## Запуск (только тестовая виртуальная машина)
Не устанавливать на рабочие диски. Secure Boot не настроен, образ не подписан. Использовать QEMU/OVMF с UEFI x86-64, NX, 4-уровневой трансляцией и совместимым legacy PIC/PIT. RAW и VDI идентичны по виртуальному содержимому. Проверка: `python3 tests/smoke.py`. При нестандартном расположении QEMU задать QEMU_BIN, OVMF_DIR, QEMU_DATA. Проверка VDI (четыре устройства):
`TEST_CPU=Nehalem TEST_RAM=512 DISK_FORMAT=vdi TEST_FAULT=gp python3 tests/smoke.py`.
Отдельные проверки UEFI-загрузки: `TEST_NVME_BOOT=1 python3 tests/smoke.py` или `TEST_USB_BOOT=1 python3 tests/smoke.py`.
F1 — основной экран, F2 — терминал, F3 — информация, F4 — живой монитор задач, F5 — менеджер процессов, F6 — центр приложений, F7 — накопители. Команды help, info, mem, memtest, break, vm, vmtest, isttest, calc 12+30, tasks, schedtest, taskpause, taskresume, users, usertest, procnew, procrun, procstop, proctest, procs, preempt, bgstart, bgstop, bgstat, bgfault, apphello, appcalc, apptest, appinfo, disks, disktest, diskrun, nvmerun, usbrun, fragcheck. faulttest и gpfaulttest вызывают намеренную аварийную остановку VM; не использовать вне тестового окружения.

## Сборка
Внешние GCC, GNU ld с PE x86-64, objdump, objcopy, Make и Python 3; `make`; `python3 tests/check_image.py`. Тест физической памяти на хосте: `gcc -Wall -Wextra -Werror -fsanitize=undefined tests/test_memory.c src/memory.c -o /tmp/sparrow-memory-test && /tmp/sparrow-memory-test`. Это внешние инструменты, не код внутри образа. Проверка SPX-парсера на хосте: `gcc -Wall -Wextra -Werror -fsanitize=undefined tests/test_app.c src/app.c -o /tmp/sparrow-app-test && /tmp/sparrow-app-test build/hello.spx`. Проверка файловой системы на хосте: `gcc -Wall -Wextra -Werror -fsanitize=undefined tests/test_fat.c src/fat.c -o /tmp/sparrow-fat-test && /tmp/sparrow-fat-test build/SparrowMedia-0.12.img`. Проверка общего блочного слоя: `gcc -Wall -Wextra -Werror -fsanitize=undefined tests/test_block.c src/disk.c -o /tmp/sparrow-block-test && /tmp/sparrow-block-test`. Проверка USB-парсера и BOT на хосте: `gcc -Wall -Wextra -Werror -fsanitize=undefined tests/test_usb.c src/usb_protocol.c -o /tmp/sparrow-usb-test && /tmp/sparrow-usb-test`. Реальные снимки из QEMU: build/*-amd.png, build/*-intel.png.

## Ограничения
Проверено только в виртуальных конфигурациях; физические ПК, VirtualBox и другие платформы ещё не испытаны. Нативные SATA AHCI, NVMe и EHCI USB 2.0 BOT читают 512-байтовые секторы, ограниченный GPT/FAT32, без записи. xHCI/USB3/UAS, USB hubs, hotplug, SD, ATAPI/CD/DVD, exFAT, NTFS, ext, 4Kn, форматирование, дефрагментация, TRIM и установщик пока не реализованы. Один CPU, фиксированные задачи CPL0 и два встроенных фоновых задания CPL3. SPX: встроенный read-only каталог или отдельные контролируемые тестовые файлы, одна страница кода/данных/стека и ограниченный таймером синхронный запуск. Не запускать произвольный или недоверенный пользовательский код. Тесты подтверждают отдельные механизмы чтения, проверки формата и изоляции; не доказывают промышленную безопасность.
Физический аллокатор управляет только ConventionalMemory, 8192 диапазона и 1024 активных выделения; старые страницы UEFI намеренно не освобождаются. Таблицы страниц ограничены статическим пулом 192 страниц и четырёхуровневой трансляцией. Полноценные драйверы, запись файлов, сеть, USB3/GPU и Windows/Linux/macOS-программы пока не реализованы. Никакой iOS-совместимости не планируется. Интерактивный макет интерфейса — отдельная демонстрация.

## Следующая стадия
Расширение USB-контроллеров, SD и ATAPI; безопасный блочный слой записи на тестовых образах, проверяемое форматирование и файловые операции. После этого установщик, анализ всей файловой системы, дефрагментация HDD и оптимизация SSD через TRIM. После этого — драйверы, дисковая система, оконная среда и собственные слои совместимости. Универсальная совместимость не гарантируется.

## Реальные тестовые снимки
[Все снимки и отчёты](docs/screenshots/README.md)

![Четыре носителя, USB и анализ фрагментации](docs/screenshots/v0.12/usb-app-intel.png)

## Макет первого запуска (не установщик)
[Интерактивный HTML](interface/welcome/SparrowOS_First_Start.html) · [24 проверки](interface/welcome/TEST_REPORT.txt)

![Приветствие](interface/welcome/screenshots/SparrowOS_Welcome_RU.png)

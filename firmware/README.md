# Prebuilt ESP32-C3 firmware 0.2.0

Built 27 November 2026 with ESP-IDF 5.4.2 and the pinned dependencies in ../dependencies.lock. These binaries have compiled successfully but have not been flashed or tested on physical hardware.

Use a 4 MB ESP32-C3 with the wiring in ../README.md. For different pins or console hardware, change the source/configuration and rebuild. Prepare the microSD card with ../tools/install_sd.ps1 and seed a complete HE-AAC recording for the offline test.

From an ESP-IDF PowerShell terminal, change into the extracted project directory. Replace COM7 with the actual port. First flash the offline test image:

```powershell
python -m esptool --chip esp32c3 --port COM7 --baud 460800 --before default_reset --after hard_reset write_flash --flash_mode dio --flash_size 4MB --flash_freq 80m 0x0 firmware/offline-bench/bootloader.bin 0x8000 firmware/offline-bench/partition-table.bin 0x10000 firmware/offline-bench/cutty_sark.bin
python -m serial.tools.miniterm COM7 115200
```

Exit miniterm using Ctrl+]. USB may reconnect after flashing; reopen the terminal if needed. Press and release the physical button to play; press again to stop. Follow the full-length audio tests in ../TESTING.md.

Once the offline tests pass, flash the everyday image:

```powershell
python -m esptool --chip esp32c3 --port COM7 --baud 460800 --before default_reset --after hard_reset write_flash --flash_mode dio --flash_size 4MB --flash_freq 80m 0x0 firmware/normal/bootloader.bin 0x8000 firmware/normal/partition-table.bin 0x10000 firmware/normal/cutty_sark.bin
python -m serial.tools.miniterm COM7 115200
```

These commands preserve the NVS region containing settings and the local access key. Each folder contains SHA-256 checksums and the exact sdkconfig used for that build. The normal image includes Wi-Fi provisioning; the offline image never starts Wi-Fi.

To reproduce the offline build in a fresh project from the project directory:

```powershell
idf.py -B build-bench -D SDKCONFIG=sdkconfig.bench.generated -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.bench" build
```

Third-party copyright and licence texts are collected in ../third-party-licenses. Espressif codec and radio libraries are restricted to Espressif products; retain their licence texts when redistributing firmware. Audio recordings are not included.

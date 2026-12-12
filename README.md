# Astra OS

A small, single-user operating system for a 32-bit x86 PC. Astra boots from a raw IDE disk, enters protected mode and runs native ELF programs in separate address spaces. The bootloader, kernel, drivers, filesystem, shell and apps are written in freestanding C and x86 assembly.

[Download the bootable image and Windows launcher](https://github.com/SamG-Coder/Astra6.3TestLimit-OS/raw/main/dist/Astra-x86.zip) · [Kernel and disk layout](docs/design.md) · [Tests](#testing)

![The Astra shell showing processes on four workspaces in QEMU](docs/desktop.png)

## Boot the image

### Windows with WSL

Extract [Astra-x86.zip](https://github.com/SamG-Coder/Astra6.3TestLimit-OS/raw/main/dist/Astra-x86.zip) to a writable folder and double-click **Start-Astra-WSL.cmd**. It runs Linux QEMU inside the default WSL distribution. If you already have a saved disk, copy only `Start-Astra-WSL.cmd` and `start-astra.sh` beside your existing `astra.img`.

Use Ubuntu or Debian with Bash. On first run the launcher uses apt to install missing Linux QEMU packages and may ask for your Linux password. The guest uses software emulation, so no KVM setup is required. With WSLg and a graphical QEMU backend, Astra opens in a window. Otherwise the terminal displays the serial console. Press Ctrl+T to cycle workspaces and type `poweroff` to exit.

From an open WSL terminal, run either command in the extracted folder or the source checkout.

```sh
bash start-astra.sh
bash start-astra.sh --headless
```

If your default WSL distribution is different, open Ubuntu and run the script there, or set `ASTRA_WSL_DISTRO` to an installed distribution name from `wsl -l -v`. If Ubuntu is missing, run `wsl --install -d Ubuntu` in an administrator PowerShell and finish Ubuntu setup first. The WSL and native launchers share the same disk. Run only one at a time.

### Windows with native QEMU

1. Download [Astra-x86.zip](https://github.com/SamG-Coder/Astra6.3TestLimit-OS/raw/main/dist/Astra-x86.zip), right-click it and select **Extract All**. Use a new writable folder to keep any existing disk.
2. Double-click **Start-Astra.cmd**. The launcher uses an existing QEMU installation when available. Otherwise it runs WinGet to install QEMU for Windows and then boots Astra. The first installation requires an internet connection and may prompt for administrator approval.
3. Type `help` inside Astra. Use `poweroff` to quit. Run the same launcher again to reopen your saved disk.

If WinGet is missing, install or update **App Installer** in Microsoft Store and rerun the launcher. With a source checkout, run **Start-Astra.cmd** at the repository root. It unpacks `astra.img` from the bundled ZIP only when the disk is missing. If you have a writable disk from an earlier ZIP, copy only the new launcher beside it.

**Already installed or no upgrade available?** WinGet code `0x8A15002B` means there is no applicable upgrade. The launcher checks standard QEMU folders and their `bin` subfolders, PATH, WinGet packages and the Windows registry. If detection still misses the executable, the file picker lets you select **qemu-system-x86_64.exe** or **qemu-system-i386.exe**. The launcher remembers your selection in `%LOCALAPPDATA%\AstraOS\qemu.path`.

You can also drag the executable or its containing folder onto **Start-Astra.cmd**. Run `Start-Astra.cmd --browse` to choose a different copy or set `ASTRA_QEMU` to an explicit path. If Windows lists QEMU but the system executables are actually missing, repair the installation before trying again.

### Manual launch

With QEMU on PATH, run this command in the extracted folder.

```sh
qemu-system-i386 -machine pc -cpu pentium3 -m 16 -vga std -nic none -drive file=astra.img,format=raw,if=ide,index=0 -boot c
```

The 8 MiB file includes the boot sectors, kernel, applications and writable filesystem. Use one VM per disk. Changes persist in the image. Back it up while the VM is off. Keep the disk virtual. The loader expects BIOS, an 8 MiB primary IDE master and PC-compatible peripherals.

## Try it

| Key | Workspace | Controls |
| --- | --- | --- |
| F1 | Terminal | Up and Down recall commands. Tab completes names. Ctrl+C stops a foreground program. |
| F2 | Files | Enter opens, Backspace goes up, N creates a text file, M creates a folder, R renames and D asks before deleting. |
| F3 | Monitor | View RAM, disk use, process state and CPU ticks. Q closes the app. |
| F4 | Notes | Ctrl+S saves, Ctrl+F finds text and Ctrl+Q closes. |

Click a workspace in the bottom bar or press Ctrl+T to cycle. Workspaces start on first use. Closing an app returns to its own shell. Run `files`, `top` or `edit notes.txt` to reopen it. The screen uses an 800 × 600 framebuffer with a VGA text fallback. COM1 also mirrors the active console.

```sh
help
mkdir work
cd work
echo 'Hello from Astra' | upper > message
cat message
seq 5000 | wc
edit message
sleep 30 &
ps
free
df
check
selftest
reboot
```

After the reboot, use `cat work/message` to verify persistence. Type `poweroff` to shut down. The self-test deliberately triggers two user page faults. Its parent process should print `All tests passed.`

The shell supports quoted arguments, pipelines, redirection with `<`, `>` or `>>`, background jobs, scripts with one command per line and explicit program paths. Try `echo 'ls /bin' > demo.sh` followed by `sh demo.sh`. Shell built-ins such as `cd` run as standalone commands. Filters process files of up to 256 KiB. The stream transport uses bounded pipes with blocking reads and writes.

Run `paint` for a mouse-driven 640 × 360 drawing canvas. Select a colour along the top, draw with the left button or erase with the right. Use + and - to size the brush, U to undo a stroke, C to clear, S to save and Q to close. The default file is `drawing.ast`. Open another drawing with `paint filename.ast`.

| Text editor | Process monitor |
| --- | --- |
| ![Editor showing quick start instructions](docs/editor.png) | ![Live process and memory display](docs/monitor.png) |

## Build from source

Use Linux or WSL with GNU Make, GCC supporting `-m32`, GNU binutils with `elf_i386` support and a native C compiler. Guest code uses no hosted C runtime, 32-bit system libraries or external bootloader. The host image builder and tests use the host C library. QEMU is needed for VM tests and running the disk. Packaging also uses Zip.

```sh
make -j4
make run
make headless MODE=text RAM=8
make test
make bundle
```

- `make` builds a clean master disk at `build/graphics/astra.img` and retains the symbol-bearing `kernel.elf`.
- `make run` copies that disk to `astra-graphics.img` on first use and reuses the writable copy. To try a new build without losing the old session, use `make run DISK=fresh.img` with an unused filename.
- `make headless` connects to the shell through standard input and output. `MODE=text` skips VBE mode setup and uses a separate volume.
- `make clean` removes only the build tree. `make bundle` packages the master disk, native Windows and WSL launchers, Linux script and quick start in `dist/Astra-x86.zip`.

## Testing

`make test` runs the filesystem fault tests and boots real machine code in QEMU. It uses disposable disks and an isolated socket pair. No external network access is needed.

| Test | Coverage |
| --- | --- |
| `make test-fs` | Interrupt each of 36 sector-write boundaries, fail both flush points, fill the directory, break checksums and test path and size limits |
| `make test-guest` | Ring 3, memory checks, context switching, pipes, script execution, editor saves, all workspaces, reboot and shutdown |
| `make test-guest MODE=text RAM=8` | VGA text and serial boot |
| `make test-guest RAM=4` | Low-memory graphics boot and the same application suite |
| `make test-input` | Boot without a UART, use emulated PS/2 keys to edit Notes and verify the disk write |
| `make test-lan` | Two virtual PCs exchanging UDP datagrams over an isolated Ethernet link |
| `tests\launcher.ps1` on Windows with Clang | Run the ZIP launcher in a directory with spaces using local stand-ins for QEMU and WinGet, including the already-current return code |

The supplied configuration uses 16 MiB. The graphics suite also passed with 4 MiB in QEMU. Available memory still limits how many applications and large documents can be open together. `bench` measures CRC32 throughput on the current VM using the guest timer. CPU ticks are approximate because kernel calls run with interrupts masked.

## Optional local networking

Networking is off in the normal launcher. An RTL8139 on PCI bus zero enables ARP, IPv4 and UDP for a single local subnet. The last MAC byte selects the last digit group of the 10.0.0.0/24 address. Use distinct values from 1 to 254. The following two commands create a private pair of disposable guests. Run the first and then the second in separate terminals.

```sh
qemu-system-i386 -m 16 -snapshot -drive file=build/graphics/astra.img,format=raw,if=ide -netdev socket,id=lan,listen=127.0.0.1:12345 -device rtl8139,netdev=lan,mac=52:54:00:12:34:01,romfile=
qemu-system-i386 -m 16 -snapshot -drive file=build/graphics/astra.img,format=raw,if=ide -netdev socket,id=lan,connect=127.0.0.1:12345 -device rtl8139,netdev=lan,mac=52:54:00:12:34:02,romfile=
```

On the second guest, run `net recv 7070`. On the first, run `net send 10.0.0.2 7070 hello`. Use `net` to see the adapter address and frame counters. Keep this experimental driver on isolated virtual links.

## Scope

Astra is a working hobby OS for a specific virtual PC. It supports a single CPU, up to 256 MiB of mapped physical RAM, 24 processes, four workspaces, 255 filesystem nodes and a 256 KiB limit per file. Its ABI is specific to Astra. The graphical interface presents one active workspace at a time.

There is no UEFI path, USB stack, SATA or NVMe driver, SMP, audio, TCP, DNS, browser, package manager or multi-user permission system. All applications share one user's authority, including power management. Process memory protection does not make arbitrary binaries trustworthy. Hardware testing has been limited to QEMU.

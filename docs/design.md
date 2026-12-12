# How Astra boots and runs

## Boot path

The BIOS loads sector zero at physical address `0x7c00`. The first stage accepts drive `0x80` and reads four sectors into `0x7e00` using INT 13h extensions. Stage two loads the kernel at `0x10000`, collects the BIOS E820 memory map, copies the firmware's 8 × 16 font and tries to select an 800 × 600, 32-bit linear framebuffer. It falls back to VGA mode 3 if the required mode is absent.

The loader enables A20, installs a flat GDT, enters protected mode, copies the image to 1 MiB and jumps to the kernel. The entry stub zeroes BSS. The kernel sets up a TSS, interrupt gates, remapped 8259 PICs, a 100 Hz PIT, COM1, PS/2 input and paging before starting the first shell.

| Disk sectors | Purpose |
| --- | --- |
| 0 | BIOS boot sector with the Astra disk tag |
| 1–4 | Second-stage loader |
| 5–1023 | Kernel and reserved space. The build limits the binary to 384 KiB to keep the real-mode staging buffer below the stack. |
| 1024–1055 | Filesystem snapshot A |
| 1056–1087 | Filesystem snapshot B |
| 1088–16383 | File extents in 512-byte sectors |

The ATA driver verifies the drive type, geometry and Astra disk tag. Its write path rejects sectors before the filesystem. Only the host builder contains the volume formatting code.

## Memory and execution

The kernel identity-maps the lowest 256 MiB for supervisor use and keeps virtual page zero absent. Only complete usable frames reported by E820 above the end of the kernel enter the allocator. A bitmap tracks these frames. The framebuffer has a separate supervisor mapping at `0xe0000000`. Process page directories share the kernel mappings.

Each process has one private 4 MiB window from `0x40000000` to `0x403fffff`. The loader validates ELF32 load segments, sizes, entry point and bounds before starting a process. It maps program text read-only and data writable. A 64 KiB stack sits above a guard page. Page allocations grow upward in zeroed 4 KiB units and are reclaimed at process exit. The non-PAE paging format provides no NX bit.

A timer IRQ can preempt a running user program. Interrupt and syscall entries use a shared kernel stack on one CPU. Each task retains the register image needed for IRET. On processors supporting FXSR and SSE, the kernel preserves x87, MMX and XMM state with FXSAVE and FXRSTOR. The kernel itself uses integer registers. Blocking reads, writes and waits retry their INT instruction after a wakeup. Sleepers use tick deadlines. An empty run queue executes STI and HLT. Disk calls use synchronous polling, so large transfers can delay other processes.

## Native programs

Add a C file such as `user/hello.c` and append `hello` to `PROGRAMS` in the Makefile. Rebuild and use a fresh disk name.

```c
#include "lib.h"

int main(int argc, char **argv) {
    printf("Hello %s from PID %d\n", argc > 1 ? argv[1] : "Astra", SC0(PID));
    return 0;
}
```

```sh
make run DISK=hello.img
```

Run `hello world` at the Astra prompt. The build links each user program separately, strips it, writes it under `/bin` and marks the system files read-only. The shared shell utilities dispatch on their first argument inside `/bin/tools`.

The user runtime passes the syscall number in EAX and up to five arguments in EBX, ECX, EDX, ESI and EDI. INT 0x80 enters the kernel. EAX carries the result or a negative error code. The definitions live in [abi.h](../include/abi.h) and the wrappers in [lib.h](../user/lib.h). User buffers and strings are checked against the current page table before use.

FD 0 and FD 1 start as the terminal. A process can spawn another ELF with chosen input and output descriptors. Pipes hold 4 KiB, count readers and writers separately, block on empty or full buffers, and report EOF after the final writer exits. A dead child keeps its status until the parent collects it. Parentless children are reaped when they exit.

## Storage and recovery

Astra uses two little-endian metadata snapshots, each 16 KiB. Each snapshot stores its generation number, CRC32, volume size and 255 fixed-size nodes including the root. A file node tracks its parent directory, name, length, contiguous extent and content CRC32. Names are case-sensitive ASCII up to 39 bytes. Paths fit in 192 bytes including the terminator.

An overwrite reserves a new extent, writes the content, flushes the drive, writes the inactive metadata snapshot and flushes again. Only then does the active generation change. On mount, both snapshots are checked for structure, bounds, duplicate names, cycles, overlapping extents and checksum errors. The newest valid one wins. An uncertain metadata write disables further commits until remount. File contents are checked when read and by the `check` command. Checksums detect corruption and cannot recreate lost data.

Free space is reconstructed from live extents. A save needs enough contiguous space for the entire replacement while the previous version remains live. The two snapshots are a crash-recovery mechanism. They do not provide a version history or a backup.

## Display and input

The active workspace renders 80 columns by 25 rows using the firmware font. Each workspace has a separate keyboard queue and ANSI state. Normal character output updates the affected cell. A write that scrolls repeatedly refreshes the final visible rows once. Graphics apps submit a 640 × 400 indexed buffer and palette. The kernel allocates backing pages when the first frame arrives and releases them on close. Only the active workspace is drawn.

A PS/2 mouse drives workspace selection, file navigation, editor placement and painting. Serial input recognises basic terminal escape sequences. The physical keyboard uses scan code set 1 with a US layout.

/* Strictly READ-ONLY ILCE-1 (gen-1) 4.00 Stage 0-Backup OSPI NOR Full Backup Launcher.
 *
 * Pure AArch64 Linux syscalls ONLY:
 * - Zero external symbol imports, zero dlsym, zero hooks, 0 RWX segments.
 * - ZERO OSPI NOR ERASE / WRITE COMMANDS: never invokes ud_cp_firmup.elf with -e/-f/-y/-w.
 * - Verifies /proc/self/exe == "/usr/bin/im.elf" and single-run lock in tmpfs.
 * - Writes strictly read-only backup orchestration script to /tmp_wbshd/run_nor_backup.sh,
 *   double-forks a detached session via clone(SIGCHLD)+setsid()+clone(SIGCHLD)+execve(/bin/busybox),
 *   and returns immediately (<5 ms) with STATUS=SPAWNED so host USB 0x4010 succeeds and cleans
 *   /tmp/jiritsu/libJit.so during the 3-second grace window before im.elf is stopped.
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;
typedef long i64;

enum {
    SYS_openat      = 56,
    SYS_close       = 57,
    SYS_write       = 64,
    SYS_readlinkat  = 78,
    SYS_exit        = 93,
    SYS_clock_get   = 113,
    SYS_setsid      = 157,
    SYS_getpid      = 172,
    SYS_clone       = 220,
    SYS_execve      = 221,
    SYS_wait4       = 260,
    AT_FDCWD        = -100,
    O_WRONLY        = 1,
    O_CREAT         = 0100,
    O_EXCL          = 0200,
    O_TRUNC         = 01000,
    SIGCHLD         = 17,
};

static inline i64 sc6(i64 n, i64 a0, i64 a1, i64 a2, i64 a3, i64 a4, i64 a5) {
    register i64 x0 __asm__("x0") = a0;
    register i64 x1 __asm__("x1") = a1;
    register i64 x2 __asm__("x2") = a2;
    register i64 x3 __asm__("x3") = a3;
    register i64 x4 __asm__("x4") = a4;
    register i64 x5 __asm__("x5") = a5;
    register i64 x8 __asm__("x8") = n;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
                     : "memory", "cc");
    return x0;
}

static u32 cstrlen(const char *s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

static int str_eq(const char *a, u32 alen, const char *b) {
    u32 blen = cstrlen(b);
    if (alen != blen) return 0;
    for (u32 i = 0; i < alen; ++i) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static i64 write_all(i64 fd, const char *buf, u32 len) {
    u32 off = 0;
    while (off < len) {
        i64 w = sc6(SYS_write, fd, (i64)(buf + off), (i64)(len - off), 0, 0, 0);
        if (w <= 0) return w;
        off += (u32)w;
    }
    return (i64)off;
}

static void write_ack(const char *status, const char *detail, i64 child_pid) {
    char out[512];
    u32 n = 0;
    const char *p;
    p = "A1-4.00-STAGE0-BACKUP-LAUNCHER v1 (strictly-read-only-nor)\nSTATUS=";
    while (*p && n < sizeof(out) - 1u) out[n++] = *p++;
    p = status;
    while (*p && n < sizeof(out) - 1u) out[n++] = *p++;
    p = "\nDETAIL=";
    while (*p && n < sizeof(out) - 1u) out[n++] = *p++;
    p = detail;
    while (*p && n < sizeof(out) - 1u) out[n++] = *p++;
    p = "\nCHILD_PID=";
    while (*p && n < sizeof(out) - 1u) out[n++] = *p++;
    if (child_pid < 0) {
        if (n < sizeof(out) - 1u) out[n++] = '-';
        child_pid = -child_pid;
    }
    char num[24];
    u32 k = 0;
    u64 v = (u64)child_pid;
    if (v == 0u) num[k++] = '0';
    else {
        while (v > 0u && k < sizeof(num)) {
            num[k++] = (char)('0' + (v % 10u));
            v /= 10u;
        }
    }
    while (k > 0u && n < sizeof(out) - 1u) out[n++] = num[--k];
    if (n < sizeof(out) - 1u) out[n++] = '\n';

    i64 fd = sc6(SYS_openat, AT_FDCWD,
                 (i64)"/tmp_wbshd/a1-cp-nor-backup.bin",
                 O_WRONLY | O_CREAT | O_TRUNC, 0644, 0, 0);
    if (fd >= 0) {
        write_all(fd, out, n);
        sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    }
}

/* Strictly READ-ONLY OSPI NOR backup script.
 * Zero erase (-e) and zero write (-f / -y) commands permitted.
 */
static const char BACKUP_SCRIPT[] =
"#!/bin/busybox sh\n"
"BB=/bin/busybox\n"
"DST=/log/a1_nor_backup\n"
"UD=/tmp_wbshd/udtr\n"
"LOG=$DST/backup.log\n"
"\n"
"$BB mkdir -p $DST $UD\n"
"echo '=== A1-4.00 STAGE0-BACKUP (STRICTLY READ-ONLY NOR) ===' > $LOG\n"
"exec >> $LOG 2>&1\n"
"echo '[step0] grace sleep 3s for host USB cleanup'\n"
"$BB sync\n"
"$BB sleep 3\n"
"\n"
"echo '[step1] prepare /dev/loop0 & mount /usr/bin/udtrbody.bin squashfs RO'\n"
"if [ ! -e /dev/loop0 ]; then $BB mknod /dev/loop0 b 7 0; fi\n"
"$BB mount -t squashfs -o loop,ro /usr/bin/udtrbody.bin $UD\n"
"RC=$?; echo \"mount_udtr rc=$RC\"\n"
"if [ $RC -ne 0 ] || [ ! -x $UD/bin/ud_cp_firmup.elf ] || [ ! -r $UD/cp/udtrcp.bin ]; then\n"
"  echo 'STATUS=FAIL_MOUNT_UDTR'\n"
"  $BB sync\n"
"  exit 1\n"
"fi\n"
"\n"
"echo '[step2] mount 8MiB tmpfs on /tmp_updater'\n"
"$BB mount -t tmpfs -o size=8M none /tmp_updater\n"
"RC=$?; echo \"mount_tmp_updater rc=$RC\"\n"
"if [ $RC -ne 0 ]; then\n"
"  echo 'STATUS=FAIL_MOUNT_TMP_UPDATER'\n"
"  $BB sync\n"
"  exit 2\n"
"fi\n"
"\n"
"echo '[step3] stop im.elf to release 0x410524000 and PCIe refs'\n"
"$BB killall -TERM im.elf\n"
"$BB sleep 2\n"
"$BB killall -KILL im.elf\n"
"$BB sleep 1\n"
"\n"
"echo '[step4] detach CP PCIe/IPC kmods (liro first to drop icdt refcnt 1->0)'\n"
"for m in liro osal_ulogio icdt pcie_if pci_ep_cp; do\n"
"  $BB rmmod $m\n"
"  echo \"rmmod $m rc=$?\"\n"
"done\n"
"$BB cat /proc/modules\n"
"if $BB grep -q '^pci_ep_cp ' /proc/modules; then\n"
"  echo 'STATUS=FAIL_RMMOD_PCI_EP_CP'\n"
"  $BB sync\n"
"  exit 2\n"
"fi\n"
"$BB sync\n"
"\n"
"echo '[step5] hardware switch CP to SPI BootROM & upload loader_spi.bin'\n"
"$UD/bin/ud_spicom_boot.elf -c\n"
"echo \"ud_spicom_boot rc=$?\"\n"
"$UD/bin/ud_init_spi_port_setting.elf 0\n"
"echo \"ud_init_spi_port rc=$?\"\n"
"$UD/bin/spicom.elf d 0xfe040000 /cp/nor_ldr.img\n"
"RC=$?; echo \"spicom_nor_ldr rc=$RC\"\n"
"if [ $RC -ne 0 ]; then echo 'STATUS=FAIL_SPICOM_NOR_LDR'; $BB sync; exit 3; fi\n"
"$UD/bin/spicom.elf d 0xfe049000 /cp/loader_spi.bin\n"
"RC=$?; echo \"spicom_loader_spi rc=$RC\"\n"
"if [ $RC -ne 0 ]; then echo 'STATUS=FAIL_SPICOM_LOADER'; $BB sync; exit 4; fi\n"
"$UD/bin/spicom.elf e 0xfe049000\n"
"RC=$?; echo \"spicom_exec rc=$RC\"\n"
"if [ $RC -ne 0 ]; then echo 'STATUS=FAIL_SPICOM_EXEC'; $BB sync; exit 5; fi\n"
"$BB sync\n"
"\n"
"echo '[step6] wait PCIe link-up, insmod pci_ep_cp.ko, verify STBY'\n"
"$UD/bin/ud_cp_firmup.elf -l\n"
"RC=$?; echo \"firmup_linkup rc=$RC\"\n"
"if [ $RC -ne 0 ]; then echo 'STATUS=FAIL_LINKUP'; $BB sync; exit 6; fi\n"
"$BB insmod /usr/kmod/pci_ep_cp.ko\n"
"RC=$?; echo \"insmod_pci_ep_cp rc=$RC\"\n"
"if [ $RC -ne 0 ]; then echo 'STATUS=FAIL_INSMOD_PCI_EP_CP'; $BB sync; exit 7; fi\n"
"$UD/bin/ud_cp_firmup.elf -c\n"
"RC=$?; echo \"firmup_stby rc=$RC\"\n"
"if [ $RC -ne 0 ]; then echo 'STATUS=FAIL_STBY'; $BB sync; exit 8; fi\n"
"$BB sync\n"
"\n"
"echo '[step7] upload official udtrcp.bin to CP RAM & jump'\n"
"$UD/bin/ud_cp_firmup.elf -u $UD/cp/tomco.txt -a 0x100000\n"
"echo \"upload_tomco rc=$?\"\n"
"$UD/bin/ud_cp_firmup.elf -u $UD/cp/udtrcp.bin -a 0x108000\n"
"RC=$?; echo \"upload_udtrcp rc=$RC\"\n"
"if [ $RC -ne 0 ]; then echo 'STATUS=FAIL_UPLOAD_UDTRCP'; $BB sync; exit 9; fi\n"
"$UD/bin/ud_cp_firmup.elf -u /setting/Backup.bin -a 0x4000000\n"
"echo \"upload_backup rc=$?\"\n"
"$UD/bin/ud_cp_firmup.elf -j\n"
"RC=$?; echo \"firmup_jump rc=$RC\"\n"
"if [ $RC -ne 0 ]; then echo 'STATUS=FAIL_JUMP'; $BB sync; exit 10; fi\n"
"$BB sync\n"
"\n"
"echo '[step8] init OSPI NOR (read-only) & sample 4KiB sectors in SPI mode'\n"
"$UD/bin/ud_cp_firmup.elf -i\n"
"FTYPE=$?; echo \"firmup_init FTYPE=$FTYPE\"\n"
"if [ $FTYPE -eq 255 ]; then echo 'STATUS=FAIL_NOR_INIT'; $BB sync; exit 11; fi\n"
"$UD/bin/ud_cp_firmup.elf -m 0\n"
"echo \"mode_spi rc=$?\"\n"
"$UD/bin/ud_cp_firmup.elf -r -a 0x0 -s 0x1000 && $BB cp /tmp_updater/nor.bin $DST/sec0_spi_4k.bin\n"
"echo \"read_sec0_spi rc=$?\"\n"
"$UD/bin/ud_cp_firmup.elf -r -a 0x200000 -s 0x1000 && $BB cp /tmp_updater/nor.bin $DST/cpapp_spi_4k.bin\n"
"echo \"read_cpapp_spi rc=$?\"\n"
"$UD/bin/ud_cp_firmup.elf -r -a 0x1039000 -s 0x1000 && $BB cp /tmp_updater/nor.bin $DST/rodata_spi_4k.bin\n"
"echo \"read_rodata_spi rc=$?\"\n"
"$BB sync\n"
"\n"
"echo '[step9] switch to Octal96 DTR (ddr=1) & sample + 18x1MiB read-only dump'\n"
"$UD/bin/ud_cp_firmup.elf -i\n"
"$UD/bin/ud_cp_firmup.elf -m 1\n"
"RC_M1=$?; echo \"mode_octal96 rc=$RC_M1\"\n"
"$UD/bin/ud_cp_firmup.elf -d 0\n"
"RC_D0=$?; echo \"mode_dtr0 rc=$RC_D0\"\n"
"USE_SPI=0\n"
"if [ $RC_M1 -eq 0 ] && [ $RC_D0 -eq 0 ]; then\n"
"  $UD/bin/ud_cp_firmup.elf -r -a 0x200000 -s 0x1000 && $BB cp /tmp_updater/nor.bin $DST/cpapp_octal_4k.bin\n"
"  RC_O1=$?; echo \"read_cpapp_octal rc=$RC_O1\"\n"
"  $UD/bin/ud_cp_firmup.elf -r -a 0x1039000 -s 0x1000 && $BB cp /tmp_updater/nor.bin $DST/rodata_octal_4k.bin\n"
"  RC_O2=$?; echo \"read_rodata_octal rc=$RC_O2\"\n"
"  if [ $RC_O1 -ne 0 ] || [ $RC_O2 -ne 0 ]; then USE_SPI=1; fi\n"
"else\n"
"  USE_SPI=1\n"
"fi\n"
"if [ $USE_SPI -ne 0 ]; then\n"
"  echo '[step9-fallback] falling back to SPI mode -m 0 for 18x1MiB dump'\n"
"  $UD/bin/ud_cp_firmup.elf -i\n"
"  $UD/bin/ud_cp_firmup.elf -m 0\n"
"fi\n"
"for pair in 00:0x000000 01:0x100000 02:0x200000 03:0x300000 04:0x400000 05:0x500000 06:0x600000 07:0x700000 08:0x800000 09:0x900000 10:0xa00000 11:0xb00000 12:0xc00000 13:0xd00000 14:0xe00000 15:0xf00000 16:0x1000000 17:0x1100000; do\n"
"  idx=${pair%%:*}\n"
"  addr=${pair#*:}\n"
"  $UD/bin/ud_cp_firmup.elf -r -a $addr -s 0x100000\n"
"  RC_P=$?\n"
"  echo \"read_part $idx $addr rc=$RC_P\"\n"
"  if [ $RC_P -ne 0 ]; then echo \"STATUS=FAIL_PART_$idx\"; $BB sync; exit 12; fi\n"
"  $BB cp /tmp_updater/nor.bin $DST/nor_p${idx}.bin\n"
"  $BB sync\n"
"done\n"
"$BB md5sum $DST/*.bin\n"
"$BB sync\n"
"echo 'STATUS=BACKUP_COMPLETE'\n"
"$BB sync\n"
"exit 0\n";

__attribute__((constructor))
static void a1_nor_backup_launcher(void) {
    char exebuf[128];
    i64 elen = sc6(SYS_readlinkat, AT_FDCWD, (i64)"/proc/self/exe", (i64)exebuf, (i64)sizeof(exebuf), 0, 0);
    if (elen <= 0 || !str_eq(exebuf, (u32)elen, "/usr/bin/im.elf")) {
        write_ack("REFUSED_EXE", "expected /usr/bin/im.elf", -1);
        return;
    }

    i64 lfd = sc6(SYS_openat, AT_FDCWD,
                  (i64)"/tmp_wbshd/a1-nor-backup.started",
                  O_WRONLY | O_CREAT | O_EXCL, 0644, 0, 0);
    if (lfd < 0) {
        write_ack("REFUSED_ALREADY_STARTED", "single-run lock exists", lfd);
        return;
    }
    sc6(SYS_close, lfd, 0, 0, 0, 0, 0);

    i64 sfd = sc6(SYS_openat, AT_FDCWD,
                  (i64)"/tmp_wbshd/run_nor_backup.sh",
                  O_WRONLY | O_CREAT | O_TRUNC, 0755, 0, 0);
    if (sfd < 0) {
        write_ack("ERR_SCRIPT_OPEN", "cannot write /tmp_wbshd/run_nor_backup.sh", sfd);
        return;
    }
    u32 slen = (u32)(sizeof(BACKUP_SCRIPT) - 1u);
    if (write_all(sfd, BACKUP_SCRIPT, slen) != (i64)slen) {
        sc6(SYS_close, sfd, 0, 0, 0, 0, 0);
        write_ack("ERR_SCRIPT_WRITE", "short write on script", -1);
        return;
    }
    sc6(SYS_close, sfd, 0, 0, 0, 0, 0);

    /* Double-fork detached session so worker survives im.elf exit without zombie. */
    i64 pid1 = sc6(SYS_clone, SIGCHLD, 0, 0, 0, 0, 0);
    if (pid1 < 0) {
        write_ack("ERR_CLONE1", "clone1 failed", pid1);
        return;
    }
    if (pid1 == 0) {
        sc6(SYS_setsid, 0, 0, 0, 0, 0, 0);
        i64 pid2 = sc6(SYS_clone, SIGCHLD, 0, 0, 0, 0, 0);
        if (pid2 == 0) {
            const char *argv[4] = {
                "/bin/busybox",
                "sh",
                "/tmp_wbshd/run_nor_backup.sh",
                (const char *)0
            };
            const char *envp[3] = {
                "PATH=/sbin:/bin:/usr/sbin:/usr/bin",
                "LD_LIBRARY_PATH=/lib:/usr/lib",
                (const char *)0
            };
            sc6(SYS_execve, (i64)"/bin/busybox", (i64)argv, (i64)envp, 0, 0, 0);
            sc6(SYS_exit, 127, 0, 0, 0, 0, 0);
        }
        sc6(SYS_exit, 0, 0, 0, 0, 0, 0);
    }

    int st = 0;
    sc6(SYS_wait4, pid1, (i64)&st, 0, 0, 0, 0);
    write_ack("SPAWNED", "detached read-only NOR backup worker started (3s grace)", pid1);
}

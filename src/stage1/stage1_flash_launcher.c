/* ILCE-1 (gen-1) 4.00 Stage 1 Minimal CP UIPC v4 Base — 3-Sector Flasher / Restorer (v1)
 *
 * Strictly touches ONLY 3 x 4 KiB OSPI NOR sectors inside cpapp-b.bin (NOR base 0x200000):
 *   S1: NOR 0x00200000 (idx 0x200) — file 0x0004EC: 1 B (0x0D -> 0x0F, .rodata XN=0)
 *   S2: NOR 0x00517000 (idx 0x517) — file 0x317000: 4 B (b.w #0x00f41b64 at VA 0x0041f000)
 *   S3: NOR 0x01039000 (idx 0x1039)— file 0xE39B64: 724 B CP UIPC v4 handler in rodata_gap
 *
 * Safe flash ordering:
 *   PATCH   order: S3 (inert rodata_gap) -> S1 (.rodata XN=0) -> S2 (install hook LAST!)
 *   RESTORE order: S2 (remove hook FIRST!) -> S1 (.rodata XN=1) -> S3 (restore stock zeros)
 *   ROLLBACK order (on PATCH error): clean hardware CP reload (ud_spicom_boot -c -> fresh udtrcp.bin)
 *                                    then S2 -> S1 -> S3 back to pure stock 4.00; aborts with 0 erases
 *                                    if any rollback pre-read fails!
 *
 * Inherits ALL Stage 0a v3.1 safety closures (Codex 7.411 & 7.422):
 *   - Unified cross-mode O_EXCL lock (/tmp_wbshd/a1-stage1.lock)
 *   - pipe2(O_CLOEXEC) + setsid + wait4 double-fork daemon confirmation
 *   - Fail-closed LED_NODE + led_set(blink) rc=0 BEFORE stopping im.elf / touching CP/NOR
 *   - /log >=64 KiB real write space probe + NEVER overwrites existing wbi2_orig_512.bin
 *   - Pre-flight check of ALL 3 sectors BEFORE erasing any sector (accepts Stage 0a 4 B on S3!)
 *   - Post-erase mandatory 4 KiB 0xFF readback (blocks 0x6db00 false-success erase)
 *   - Independent post-write 4 KiB MD5 readback per sector
 *   - Stock ud_wbi_drop.elf with embedded official 4.00 partinf.conf + 512 B zero readback
 *   - Double sync rc=0 BEFORE led_set(off); 3-state LED: blink=active/hung, off=complete, on=error
 *
 * Compile:
 *   -DSTAGE1_MODE=1 -> build/a1-stage1-patch.so
 *   -DSTAGE1_MODE=2 -> build/a1-stage1-restore.so
 */
#include "build/sector_blobs.h"

#ifndef STAGE1_MODE
#error "Define STAGE1_MODE=1 (patch) or STAGE1_MODE=2 (restore)"
#endif

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long u64;
typedef long i64;

enum {
    SYS_openat     = 56,
    SYS_close      = 57,
    SYS_pipe2      = 59,
    SYS_read       = 63,
    SYS_write      = 64,
    SYS_readlinkat = 78,
    SYS_exit       = 93,
    SYS_setsid     = 157,
    SYS_getpid     = 172,
    SYS_clone      = 220,
    SYS_execve     = 221,
    SYS_wait4      = 260,
    AT_FDCWD       = -100,
    O_WRONLY       = 1,
    O_CREAT        = 0100,
    O_EXCL         = 0200,
    O_TRUNC        = 01000,
    O_CLOEXEC      = 02000000,
    SIGCHLD        = 17,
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

static u32 str_len(const char *s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

static int str_eq(const char *a, const char *b) {
    u32 i = 0;
    while (a[i] && b[i]) {
        if (a[i] != b[i]) return 0;
        ++i;
    }
    return a[i] == b[i];
}

static int write_file_bytes(const char *path, const u8 *buf, u32 len, u32 mode) {
    i64 fd = sc6(SYS_openat, AT_FDCWD, (i64)path, O_WRONLY | O_CREAT | O_TRUNC, (i64)mode, 0, 0);
    if (fd < 0) return 0;
    u32 off = 0;
    while (off < len) {
        i64 w = sc6(SYS_write, fd, (i64)(buf + off), (i64)(len - off), 0, 0, 0);
        if (w <= 0) {
            sc6(SYS_close, fd, 0, 0, 0, 0, 0);
            return 0;
        }
        off += (u32)w;
    }
    sc6(SYS_close, fd, 0, 0, 0, 0, 0);
    return 1;
}

static void u64_to_dec(u64 v, char *out, u32 *out_len) {
    char tmp[24];
    u32 n = 0;
    if (v == 0u) { out[0] = '0'; *out_len = 1u; return; }
    while (v > 0u && n < sizeof(tmp)) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    for (u32 i = 0; i < n; ++i) out[i] = tmp[n - 1u - i];
    *out_len = n;
}

static void write_ack(const char *path, const char *status, i64 child_pid, i64 err_code) {
    char buf[512];
    u32 pos = 0;
    const char *p;
#if STAGE1_MODE == 1
    p = "A1-4.00-STAGE1-PATCH-LAUNCHER v1 (3-sector CP UIPC v4 base)\nSTATUS=";
#else
    p = "A1-4.00-STAGE1-RESTORE-LAUNCHER v1 (3-sector pure stock 4.00 restore)\nSTATUS=";
#endif
    while (*p && pos < sizeof(buf)) buf[pos++] = *p++;
    p = status;
    while (*p && pos < sizeof(buf)) buf[pos++] = *p++;
    p = "\nCHILD_PID=";
    while (*p && pos < sizeof(buf)) buf[pos++] = *p++;
    if (child_pid < 0) {
        if (pos < sizeof(buf)) buf[pos++] = '-';
        u32 dl = 0; u64_to_dec((u64)(-child_pid), buf + pos, &dl); pos += dl;
    } else {
        u32 dl = 0; u64_to_dec((u64)child_pid, buf + pos, &dl); pos += dl;
    }
    p = "\nERR=";
    while (*p && pos < sizeof(buf)) buf[pos++] = *p++;
    if (err_code < 0) {
        if (pos < sizeof(buf)) buf[pos++] = '-';
        u32 dl = 0; u64_to_dec((u64)(-err_code), buf + pos, &dl); pos += dl;
    } else {
        u32 dl = 0; u64_to_dec((u64)err_code, buf + pos, &dl); pos += dl;
    }
    if (pos < sizeof(buf)) buf[pos++] = '\n';
    write_file_bytes(path, (const u8 *)buf, pos, 0644);
}

#define LOCK_PATH       "/tmp_wbshd/a1-stage1.lock"
#define STAGED_S1_STOCK "/tmp_wbshd/stage1_s1_stock_4k.bin"
#define STAGED_S2_STOCK "/tmp_wbshd/stage1_s2_stock_4k.bin"
#define STAGED_S3_STOCK "/tmp_wbshd/stage1_s3_stock_4k.bin"
#define STAGED_S1_PATCH "/tmp_wbshd/stage1_s1_patch_4k.bin"
#define STAGED_S2_PATCH "/tmp_wbshd/stage1_s2_patch_4k.bin"
#define STAGED_S3_PATCH "/tmp_wbshd/stage1_s3_patch_4k.bin"
#define STAGED_PARTINF  "/tmp_wbshd/stage1_partinf.conf"

#if STAGE1_MODE == 1
#define SCRIPT_PATH "/tmp_wbshd/a1_stage1_patch.sh"
#define ACK_PATH    "/tmp_wbshd/a1-stage1-patch-ack.bin"
#define MODE_STR    "PATCH"
#define LOG_FILE    "/log/a1_stage1/patch.log"
#else
#define SCRIPT_PATH "/tmp_wbshd/a1_stage1_restore.sh"
#define ACK_PATH    "/tmp_wbshd/a1-stage1-restore-ack.bin"
#define MODE_STR    "RESTORE"
#define LOG_FILE    "/log/a1_stage1/restore.log"
#endif

static const char g_flash_script[] =
"#!/bin/sh\n"
"BB=/bin/busybox\n"
"OUT=/log/a1_stage1\n"
"LOG=" LOG_FILE "\n"
"UD=/tmp_wbshd/udtr_s1\n"
"S1_STOCK_BIN=" STAGED_S1_STOCK "\n"
"S2_STOCK_BIN=" STAGED_S2_STOCK "\n"
"S3_STOCK_BIN=" STAGED_S3_STOCK "\n"
"S1_PATCH_BIN=" STAGED_S1_PATCH "\n"
"S2_PATCH_BIN=" STAGED_S2_PATCH "\n"
"S3_PATCH_BIN=" STAGED_S3_PATCH "\n"
"PARTINF_CFG=" STAGED_PARTINF "\n"
"S1_STOCK_MD5=" STAGE1_S1_STOCK_MD5 "\n"
"S2_STOCK_MD5=" STAGE1_S2_STOCK_MD5 "\n"
"S3_STOCK_MD5=" STAGE1_S3_STOCK_MD5 "\n"
"S3_STAGE0A_MD5=" STAGE1_S3_STAGE0A_MD5 "\n"
"S1_PATCH_MD5=" STAGE1_S1_PATCH_MD5 "\n"
"S2_PATCH_MD5=" STAGE1_S2_PATCH_MD5 "\n"
"S3_PATCH_MD5=" STAGE1_S3_PATCH_MD5 "\n"
"PARTINF_MD5=" STAGE1_PARTINF_MD5 "\n"
"MD5_4K_FF=6ae59e64850377ee5470c854761551ea\n"
"MD5_ZERO_512=bf619eac0cdf3f68d496ea9344137e8b\n"
"MODE=" MODE_STR "\n"
"\n"
"$BB mkdir -p \"$OUT\"\n"
"exec >\"$LOG\" 2>&1\n"
"echo \"=== A1-4.00 STAGE1-$MODE v1 (3-SECTOR CP UIPC v4 BASE) ===\"\n"
"\n"
"LED_NODE=\"\"\n"
"if [ -w /proc/udm/indctr ]; then LED_NODE=/proc/udm/indctr; elif [ -w /proc/indctr ]; then LED_NODE=/proc/indctr; fi\n"
"echo \"led_node=$LED_NODE\"\n"
"led_set() {\n"
"  if [ -z \"$LED_NODE\" ]; then echo \"led_set($1) skipped (no LED_NODE)\"; return 1; fi\n"
"  echo \"2=$1\" >\"$LED_NODE\" 2>/dev/null\n"
"  LRC=$?\n"
"  echo \"led_set($1) rc=$LRC\"\n"
"  return $LRC\n"
"}\n"
"\n"
"fail_out() {\n"
"  echo \"STATUS=$1\"\n"
"  $BB sync; S1=$?\n"
"  echo \"fail_sync1 rc=$S1\"\n"
"  $BB sync; S2=$?\n"
"  echo \"fail_sync2 rc=$S2\"\n"
"  led_set on\n"
"  exit $2\n"
"}\n"
"\n"
"finish_ok() {\n"
"  $BB sync; S1=$?\n"
"  echo \"pre_complete_sync rc=$S1\"\n"
"  if [ $S1 -ne 0 ]; then fail_out FAIL_PRE_COMPLETE_SYNC 40; fi\n"
"  echo \"STATUS=$1\"\n"
"  $BB sync; S2=$?\n"
"  echo \"final_sync rc=$S2\"\n"
"  if [ $S2 -ne 0 ]; then fail_out FAIL_FINAL_SYNC 41; fi\n"
"  led_set off\n"
"  if [ $? -ne 0 ]; then fail_out FAIL_LED_OFF 42; fi\n"
"  exit 0\n"
"}\n"
"\n"
"verify_staged() {\n"
"  VFILE=\"$1\"; VEXP=\"$2\"; VTAG=\"$3\"\n"
"  VM=$($BB md5sum \"$VFILE\" 2>/dev/null | $BB cut -d' ' -f1)\n"
"  echo \"staged_${VTAG}_md5=$VM\"\n"
"  if [ \"$VM\" != \"$VEXP\" ]; then fail_out \"FAIL_STAGED_${VTAG}_MD5\" 2; fi\n"
"}\n"
"\n"
"boot_udtrcp() {\n"
"  TAG=\"$1\"\n"
"  echo \"[boot_udtrcp pass=$TAG] clean SPI BootROM -> fresh udtrcp.bin (sem3=1)\"\n"
"  $UD/bin/ud_spicom_boot.elf -c; R=$?; echo \"${TAG}_spicom_boot rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 11; fi\n"
"  $UD/bin/ud_init_spi_port_setting.elf 0; R=$?; echo \"${TAG}_init_spi rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 12; fi\n"
"  $UD/bin/spicom.elf d 0xfe040000 /cp/nor_ldr.img; R=$?; echo \"${TAG}_spicom_ldr rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 13; fi\n"
"  $UD/bin/spicom.elf d 0xfe049000 /cp/loader_spi.bin; R=$?; echo \"${TAG}_spicom_spi rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 14; fi\n"
"  $UD/bin/spicom.elf e 0xfe049000; R=$?; echo \"${TAG}_spicom_exec rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 15; fi\n"
"  $UD/bin/ud_cp_firmup.elf -l; R=$?; echo \"${TAG}_linkup rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 16; fi\n"
"  $BB insmod /usr/kmod/pci_ep_cp.ko; R=$?; echo \"${TAG}_insmod_pci_ep_cp rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 17; fi\n"
"  $UD/bin/ud_cp_firmup.elf -c; R=$?; echo \"${TAG}_stby rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 18; fi\n"
"  $UD/bin/ud_cp_firmup.elf -u $UD/cp/tomco.txt -a 0x100000; R=$?; echo \"${TAG}_up_tomco rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 19; fi\n"
"  $UD/bin/ud_cp_firmup.elf -u $UD/cp/udtrcp.bin -a 0x108000; R=$?; echo \"${TAG}_up_udtrcp rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 20; fi\n"
"  $UD/bin/ud_cp_firmup.elf -u /setting/Backup.bin -a 0x4000000; R=$?; echo \"${TAG}_up_backup rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 21; fi\n"
"  $UD/bin/ud_cp_firmup.elf -j; R=$?; echo \"${TAG}_jump rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 22; fi\n"
"  $UD/bin/ud_cp_firmup.elf -i; FTYPE=$?; echo \"${TAG}_init FTYPE=$FTYPE\"\n"
"  if [ $FTYPE -ne 0 ]; then return 23; fi\n"
"  $UD/bin/ud_cp_firmup.elf -m 1; R=$?; echo \"${TAG}_mode_octal96 rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 24; fi\n"
"  $UD/bin/ud_cp_firmup.elf -d 0; R=$?; echo \"${TAG}_mode_dtr0 rc=$R\"\n"
"  if [ $R -ne 0 ]; then return 25; fi\n"
"  return 0\n"
"}\n"
"\n"
"read_sector() {\n"
"  RTAG=\"$1\"; RADDR=\"$2\"\n"
"  $BB rm -f /tmp_updater/nor.bin\n"
"  $UD/bin/ud_cp_firmup.elf -r -a \"$RADDR\" -s 0x1000; RRC=$?; echo \"${RTAG}_read rc=$RRC\"\n"
"  if [ $RRC -ne 0 ]; then LAST_READ_MD5=\"\"; return 1; fi\n"
"  if [ ! -f /tmp_updater/nor.bin ]; then LAST_READ_MD5=\"\"; return 1; fi\n"
"  RSZ=$($BB wc -c < /tmp_updater/nor.bin 2>/dev/null)\n"
"  LAST_READ_MD5=$($BB md5sum /tmp_updater/nor.bin 2>/dev/null | $BB cut -d' ' -f1)\n"
"  echo \"${RTAG}_nor addr=$RADDR size=$RSZ md5=$LAST_READ_MD5\"\n"
"  if [ \"$RSZ\" != \"4096\" ] || [ -z \"$LAST_READ_MD5\" ]; then LAST_READ_MD5=\"\"; return 1; fi\n"
"  return 0\n"
"}\n"
"\n"
"flash_one_sector() {\n"
"  FTAG=\"$1\"; FIDX=\"$2\"; FADDR=\"$3\"; FBIN=\"$4\"; FEXP=\"$5\"\n"
"  echo \"[flash_one_sector $FTAG idx=$FIDX addr=$FADDR]\"\n"
"  $UD/bin/ud_cp_firmup.elf -e 2 -a \"$FIDX\" -s 1; ERC=$?; echo \"${FTAG}_erase rc=$ERC\"\n"
"  if [ $ERC -ne 0 ]; then return 1; fi\n"
"  read_sector \"${FTAG}_after_erase\" \"$FADDR\"\n"
"  if [ $? -ne 0 ] || [ \"$LAST_READ_MD5\" != \"$MD5_4K_FF\" ]; then\n"
"    echo \"${FTAG}_after_erase_ff_mismatch got=$LAST_READ_MD5\"\n"
"    return 2\n"
"  fi\n"
"  $UD/bin/ud_cp_firmup.elf -f \"$FBIN\" -a \"$FADDR\"; WRC=$?; echo \"${FTAG}_write rc=$WRC\"\n"
"  if [ $WRC -ne 0 ]; then return 3; fi\n"
"  read_sector \"${FTAG}_post\" \"$FADDR\"\n"
"  if [ $? -ne 0 ] || [ \"$LAST_READ_MD5\" != \"$FEXP\" ]; then\n"
"    echo \"${FTAG}_post_md5_mismatch got=$LAST_READ_MD5 exp=$FEXP\"\n"
"    return 4\n"
"  fi\n"
"  return 0\n"
"}\n"
"\n"
"module_check_unloaded() {\n"
"  $BB grep -q \"^$1 \" /proc/modules 2>/dev/null\n"
"  GRC=$?\n"
"  if [ $GRC -eq 1 ]; then return 0; fi\n"
"  echo \"module_check_unloaded($1) failed grep_rc=$GRC\"\n"
"  return 1\n"
"}\n"
"\n"
"rollback_one_sector() {\n"
"  RBTAG=\"$1\"; RBIDX=\"$2\"; RBADDR=\"$3\"; RBBIN=\"$4\"; RBSTOCK=\"$5\"\n"
"  read_sector \"rb_pre_${RBTAG}\" \"$RBADDR\"\n"
"  if [ $? -ne 0 ]; then\n"
"    echo \"ROLLBACK_ABORT_PRE_READ_FAILED_${RBTAG}\"\n"
"    return 1\n"
"  fi\n"
"  if [ \"$LAST_READ_MD5\" = \"$RBSTOCK\" ]; then\n"
"    echo \"rb_${RBTAG}_already_stock\"\n"
"    return 0\n"
"  fi\n"
"  flash_one_sector \"rb_${RBTAG}\" \"$RBIDX\" \"$RBADDR\" \"$RBBIN\" \"$RBSTOCK\"\n"
"  return $?\n"
"}\n"
"\n"
"rollback_to_stock() {\n"
"  REASON=\"$1\"\n"
"  echo \"[ROLLBACK] triggered by $REASON: clean CP reset -> fresh udtrcp.bin -> S2/S1/S3 pure stock\"\n"
"  $BB rmmod pci_ep_cp; RMR=$?; echo \"rb_rmmod_pci_ep_cp rc=$RMR\"\n"
"  module_check_unloaded pci_ep_cp\n"
"  if [ $? -ne 0 ]; then fail_out \"ROLLBACK_RMMOD_FAILED_$REASON\" 30; fi\n"
"  boot_udtrcp rb\n"
"  if [ $? -ne 0 ]; then fail_out \"ROLLBACK_CP_REBOOT_FAILED_$REASON\" 31; fi\n"
"  rollback_one_sector s2 0x517 0x00517000 \"$S2_STOCK_BIN\" \"$S2_STOCK_MD5\"\n"
"  if [ $? -ne 0 ]; then fail_out \"ROLLBACK_S2_FAILED_$REASON\" 32; fi\n"
"  rollback_one_sector s1 0x200 0x00200000 \"$S1_STOCK_BIN\" \"$S1_STOCK_MD5\"\n"
"  if [ $? -ne 0 ]; then fail_out \"ROLLBACK_S1_FAILED_$REASON\" 33; fi\n"
"  rollback_one_sector s3 0x1039 0x01039000 \"$S3_STOCK_BIN\" \"$S3_STOCK_MD5\"\n"
"  if [ $? -ne 0 ]; then fail_out \"ROLLBACK_S3_FAILED_$REASON\" 34; fi\n"
"  echo \"ROLLBACK_ALL_3_SECTORS_STOCK_VERIFIED=1\"\n"
"  fail_out \"ROLLBACK_STOCK_OK_AFTER_$REASON\" 35\n"
"}\n"
"\n"
"echo \"[step0] verify all 6 staged 4KiB blobs + official partinf.conf + fail-closed LED blink init\"\n"
"verify_staged \"$S1_STOCK_BIN\" \"$S1_STOCK_MD5\" s1_stock\n"
"verify_staged \"$S2_STOCK_BIN\" \"$S2_STOCK_MD5\" s2_stock\n"
"verify_staged \"$S3_STOCK_BIN\" \"$S3_STOCK_MD5\" s3_stock\n"
"verify_staged \"$S1_PATCH_BIN\" \"$S1_PATCH_MD5\" s1_patch\n"
"verify_staged \"$S2_PATCH_BIN\" \"$S2_PATCH_MD5\" s2_patch\n"
"verify_staged \"$S3_PATCH_BIN\" \"$S3_PATCH_MD5\" s3_patch\n"
"verify_staged \"$PARTINF_CFG\" \"$PARTINF_MD5\" partinf\n"
"if [ -z \"$LED_NODE\" ]; then fail_out FAIL_LED_NODE_MISSING 4; fi\n"
"led_set blink\n"
"if [ $? -ne 0 ]; then fail_out FAIL_LED_BLINK_INIT 4; fi\n"
"$BB sleep 3\n"
"\n"
"echo \"[step1] mount /usr/bin/udtrbody.bin squashfs RO & /tmp_updater tmpfs + verify stock tools\"\n"
"$BB mkdir -p \"$UD\" /tmp_updater\n"
"if [ ! -e /dev/loop0 ]; then $BB mknod /dev/loop0 b 7 0; fi\n"
"$BB mount -t squashfs -o ro,loop /usr/bin/udtrbody.bin \"$UD\"; R1=$?; echo \"mount_udtr rc=$R1\"\n"
"if [ $R1 -ne 0 ]; then fail_out FAIL_MOUNT_UDTR 5; fi\n"
"$BB mount -t tmpfs tmpfs /tmp_updater; R2=$?; echo \"mount_tmp_updater rc=$R2\"\n"
"if [ $R2 -ne 0 ]; then fail_out FAIL_MOUNT_TMP_UPDATER 6; fi\n"
"for f in $UD/bin/ud_spicom_boot.elf $UD/bin/ud_init_spi_port_setting.elf $UD/bin/spicom.elf $UD/bin/ud_cp_firmup.elf $UD/bin/ud_wbi_drop.elf $UD/cp/udtrcp.bin $UD/cp/tomco.txt /setting/Backup.bin /usr/kmod/pci_ep_cp.ko /cp/nor_ldr.img /cp/loader_spi.bin; do\n"
"  if [ ! -f \"$f\" ]; then echo \"MISSING=$f\"; fail_out FAIL_MISSING_TOOL 7; fi\n"
"done\n"
"\n"
"echo \"[step1b] verify /log >=64KiB writable space + PRE-NOR WBI2 backup (NEVER overwrite wbi2_orig_512.bin)\"\n"
"$BB dd if=/dev/zero of=\"$OUT/.space_probe\" bs=4096 count=16; SPRC=$?\n"
"SPSZ=$($BB wc -c < \"$OUT/.space_probe\" 2>/dev/null)\n"
"$BB sync; SPSC=$?\n"
"$BB rm -f \"$OUT/.space_probe\"\n"
"echo \"log_space_probe rc=$SPRC size=$SPSZ sync_rc=$SPSC\"\n"
"if [ $SPRC -ne 0 ] || [ \"$SPSZ\" != \"65536\" ] || [ $SPSC -ne 0 ]; then fail_out FAIL_LOG_NO_SPACE 8; fi\n"
"if [ -e \"$OUT/wbi2_orig_512.bin\" ]; then\n"
"  ORIG_SZ=$($BB wc -c < \"$OUT/wbi2_orig_512.bin\" 2>/dev/null)\n"
"  ORIG_MD5=$($BB md5sum \"$OUT/wbi2_orig_512.bin\" 2>/dev/null | $BB cut -d' ' -f1)\n"
"  echo \"wbi2_orig_preserved size=$ORIG_SZ md5=$ORIG_MD5\"\n"
"  if [ \"$ORIG_SZ\" != \"512\" ] || [ -z \"$ORIG_MD5\" ]; then fail_out FAIL_EXISTING_WBI2_ORIG_INVALID 8; fi\n"
"else\n"
"  $BB dd if=/dev/nflasha5 of=\"$OUT/wbi2_orig_512.bin.tmp\" bs=512 count=1; WBR=$?; echo \"wbi2_orig_backup rc=$WBR\"\n"
"  WBSZ=$($BB wc -c < \"$OUT/wbi2_orig_512.bin.tmp\" 2>/dev/null)\n"
"  WBM=$($BB md5sum \"$OUT/wbi2_orig_512.bin.tmp\" 2>/dev/null | $BB cut -d' ' -f1)\n"
"  if [ $WBR -ne 0 ] || [ \"$WBSZ\" != \"512\" ] || [ -z \"$WBM\" ]; then\n"
"    $BB rm -f \"$OUT/wbi2_orig_512.bin.tmp\"\n"
"    fail_out FAIL_PRE_WBI2_ORIG_BACKUP 8\n"
"  fi\n"
"  $BB mv \"$OUT/wbi2_orig_512.bin.tmp\" \"$OUT/wbi2_orig_512.bin\"; MVRC=$?\n"
"  if [ $MVRC -ne 0 ]; then fail_out FAIL_PRE_WBI2_ORIG_MV 8; fi\n"
"  echo \"wbi2_orig_512_md5=$WBM\"\n"
"fi\n"
"$BB dd if=/dev/nflasha5 of=\"$OUT/wbi2_pre_${MODE}_512.bin\" bs=512 count=1; WPR=$?; echo \"wbi2_pre_mode_backup rc=$WPR\"\n"
"WPSZ=$($BB wc -c < \"$OUT/wbi2_pre_${MODE}_512.bin\" 2>/dev/null)\n"
"WPM=$($BB md5sum \"$OUT/wbi2_pre_${MODE}_512.bin\" 2>/dev/null | $BB cut -d' ' -f1)\n"
"if [ $WPR -ne 0 ] || [ \"$WPSZ\" != \"512\" ] || [ -z \"$WPM\" ]; then fail_out FAIL_PRE_WBI2_MODE_BACKUP 8; fi\n"
"echo \"wbi2_pre_${MODE}_md5=$WPM\"\n"
"$BB sync; WSC=$?; echo \"pre_wbi2_sync rc=$WSC\"\n"
"if [ $WSC -ne 0 ]; then fail_out FAIL_PRE_WBI2_SYNC 8; fi\n"
"\n"
"echo \"[step2] stop im.elf (verified gone) & detach all 5 CP PCIe/IPC kmods (verified gone)\"\n"
"$BB killall -TERM im.elf 2>/dev/null\n"
"$BB sleep 2\n"
"PID_IM=$($BB pidof im.elf 2>/dev/null); PRC=$?\n"
"if [ $PRC -eq 0 ] && [ -n \"$PID_IM\" ]; then\n"
"  $BB killall -KILL im.elf 2>/dev/null\n"
"  for IM_WAIT in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do\n"
"    $BB sleep 1\n"
"    PID_IM=$($BB pidof im.elf 2>/dev/null); PRC=$?\n"
"    if [ $PRC -ne 0 ] || [ -z \"$PID_IM\" ]; then\n"
"      echo \"im.elf exited after SIGKILL wait=${IM_WAIT}s\"\n"
"      break\n"
"    fi\n"
"  done\n"
"  if [ $PRC -eq 0 ] && [ -n \"$PID_IM\" ]; then fail_out FAIL_IM_ELF_ALIVE 9; fi\n"
"fi\n"
"if [ $PRC -gt 1 ]; then fail_out FAIL_PIDOF_ERROR 9; fi\n"
"echo \"im.elf confirmed exited\"\n"
"for mod in liro osal_ulogio icdt pcie_if pci_ep_cp; do\n"
"  $BB rmmod \"$mod\" 2>/dev/null; MRC=$?; echo \"rmmod $mod rc=$MRC\"\n"
"  module_check_unloaded \"$mod\"\n"
"  if [ $? -ne 0 ]; then fail_out \"FAIL_RMMOD_$mod\" 10; fi\n"
"done\n"
"echo \"all 5 PCIe/CP kmods confirmed unloaded\"\n"
"\n"
"echo \"[step3] boot clean udtrcp.bin & pre-read ALL 3 target sectors BEFORE any erase\"\n"
"boot_udtrcp main; BRC=$?; echo \"boot_udtrcp_main rc=$BRC\"\n"
"if [ $BRC -ne 0 ]; then fail_out FAIL_BOOT_UDTRCP 11; fi\n"
"\n"
"read_sector pre_s1 0x00200000\n"
"if [ $? -ne 0 ]; then fail_out FAIL_PRE_READ_S1 20; fi\n"
"PRE_S1=\"$LAST_READ_MD5\"\n"
"$BB cp /tmp_updater/nor.bin /tmp_updater/pre_s1.bin\n"
"read_sector pre_s2 0x00517000\n"
"if [ $? -ne 0 ]; then fail_out FAIL_PRE_READ_S2 20; fi\n"
"PRE_S2=\"$LAST_READ_MD5\"\n"
"$BB cp /tmp_updater/nor.bin /tmp_updater/pre_s2.bin\n"
"read_sector pre_s3 0x01039000\n"
"if [ $? -ne 0 ]; then fail_out FAIL_PRE_READ_S3 20; fi\n"
"PRE_S3=\"$LAST_READ_MD5\"\n"
"$BB cp /tmp_updater/nor.bin /tmp_updater/pre_s3.bin\n"
"echo \"pre_summary s1=$PRE_S1 s2=$PRE_S2 s3=$PRE_S3\"\n"
"\n"
#if STAGE1_MODE == 1
"if [ \"$PRE_S1\" = \"$S1_PATCH_MD5\" ] && [ \"$PRE_S2\" = \"$S2_PATCH_MD5\" ] && [ \"$PRE_S3\" = \"$S3_PATCH_MD5\" ]; then\n"
"  echo \"all 3 sectors already match Stage 1 UIPC v4 base (0 erases)\"\n"
"  finish_ok ALREADY_PATCHED\n"
"fi\n"
"S3_OK=0\n"
"if [ \"$PRE_S3\" = \"$S3_STOCK_MD5\" ] || [ \"$PRE_S3\" = \"$S3_STAGE0A_MD5\" ]; then S3_OK=1; fi\n"
"if [ \"$PRE_S1\" != \"$S1_STOCK_MD5\" ] || [ \"$PRE_S2\" != \"$S2_STOCK_MD5\" ] || [ $S3_OK -ne 1 ]; then\n"
"  $BB cp /tmp_updater/pre_s1.bin \"$OUT/unexpected_s1_4k.bin\" 2>/dev/null\n"
"  $BB cp /tmp_updater/pre_s2.bin \"$OUT/unexpected_s2_4k.bin\" 2>/dev/null\n"
"  $BB cp /tmp_updater/pre_s3.bin \"$OUT/unexpected_s3_4k.bin\" 2>/dev/null\n"
"  fail_out ABORT_PRECHECK_MISMATCH 21\n"
"fi\n"
"\n"
"echo \"[step5] PATCH in safest order: S3 (0x01039000) -> S1 (0x00200000) -> S2 (0x00517000 LAST!)\"\n"
"flash_one_sector s3 0x1039 0x01039000 \"$S3_PATCH_BIN\" \"$S3_PATCH_MD5\"\n"
"if [ $? -ne 0 ]; then rollback_to_stock PATCH_S3; fi\n"
"flash_one_sector s1 0x200 0x00200000 \"$S1_PATCH_BIN\" \"$S1_PATCH_MD5\"\n"
"if [ $? -ne 0 ]; then rollback_to_stock PATCH_S1; fi\n"
"flash_one_sector s2 0x517 0x00517000 \"$S2_PATCH_BIN\" \"$S2_PATCH_MD5\"\n"
"if [ $? -ne 0 ]; then rollback_to_stock PATCH_S2; fi\n"
#else
"if [ \"$PRE_S1\" = \"$S1_STOCK_MD5\" ] && [ \"$PRE_S2\" = \"$S2_STOCK_MD5\" ] && [ \"$PRE_S3\" = \"$S3_STOCK_MD5\" ]; then\n"
"  echo \"all 3 sectors already pure stock 4.00 (0 erases)\"\n"
"  finish_ok ALREADY_STOCK\n"
"fi\n"
"S1_OK=0; S2_OK=0; S3_OK=0\n"
"if [ \"$PRE_S1\" = \"$S1_STOCK_MD5\" ] || [ \"$PRE_S1\" = \"$S1_PATCH_MD5\" ]; then S1_OK=1; fi\n"
"if [ \"$PRE_S2\" = \"$S2_STOCK_MD5\" ] || [ \"$PRE_S2\" = \"$S2_PATCH_MD5\" ]; then S2_OK=1; fi\n"
"if [ \"$PRE_S3\" = \"$S3_STOCK_MD5\" ] || [ \"$PRE_S3\" = \"$S3_STAGE0A_MD5\" ] || [ \"$PRE_S3\" = \"$S3_PATCH_MD5\" ]; then S3_OK=1; fi\n"
"if [ $S1_OK -ne 1 ] || [ $S2_OK -ne 1 ] || [ $S3_OK -ne 1 ]; then\n"
"  $BB cp /tmp_updater/pre_s1.bin \"$OUT/unexpected_s1_4k.bin\" 2>/dev/null\n"
"  $BB cp /tmp_updater/pre_s2.bin \"$OUT/unexpected_s2_4k.bin\" 2>/dev/null\n"
"  $BB cp /tmp_updater/pre_s3.bin \"$OUT/unexpected_s3_4k.bin\" 2>/dev/null\n"
"  fail_out ABORT_RESTORE_UNKNOWN_SECTOR 22\n"
"fi\n"
"\n"
"echo \"[step5] RESTORE in safest reverse order: S2 (0x00517000 FIRST!) -> S1 (0x00200000) -> S3 (0x01039000)\"\n"
"if [ \"$PRE_S2\" != \"$S2_STOCK_MD5\" ]; then\n"
"  flash_one_sector s2 0x517 0x00517000 \"$S2_STOCK_BIN\" \"$S2_STOCK_MD5\"\n"
"  if [ $? -ne 0 ]; then rollback_to_stock RESTORE_S2; fi\n"
"else echo \"s2_already_stock\"; fi\n"
"if [ \"$PRE_S1\" != \"$S1_STOCK_MD5\" ]; then\n"
"  flash_one_sector s1 0x200 0x00200000 \"$S1_STOCK_BIN\" \"$S1_STOCK_MD5\"\n"
"  if [ $? -ne 0 ]; then rollback_to_stock RESTORE_S1; fi\n"
"else echo \"s1_already_stock\"; fi\n"
"if [ \"$PRE_S3\" != \"$S3_STOCK_MD5\" ]; then\n"
"  flash_one_sector s3 0x1039 0x01039000 \"$S3_STOCK_BIN\" \"$S3_STOCK_MD5\"\n"
"  if [ $? -ne 0 ]; then rollback_to_stock RESTORE_S3; fi\n"
"else echo \"s3_already_stock\"; fi\n"
#endif
"\n"
"echo \"[step7] drop WBI2 via stock ud_wbi_drop.elf (O_RDWR|O_SYNC) + readback-verify 512B zero MD5\"\n"
"$UD/bin/ud_wbi_drop.elf \"$PARTINF_CFG\"; WRC=$?; echo \"ud_wbi_drop rc=$WRC\"\n"
"$BB sync; WDS=$?; echo \"wbi2_drop_sync rc=$WDS\"\n"
"if [ $WRC -ne 0 ] || [ $WDS -ne 0 ]; then fail_out FAIL_WBI2_AFTER_NOR_CHANGED 28; fi\n"
"$BB dd if=/dev/nflasha5 of=/tmp_updater/wbi2_after.bin bs=512 count=1; WRR=$?\n"
"WAM=$($BB md5sum /tmp_updater/wbi2_after.bin 2>/dev/null | $BB cut -d' ' -f1)\n"
"echo \"wbi2_after_md5=$WAM (expected $MD5_ZERO_512)\"\n"
"if [ $WRR -ne 0 ] || [ \"$WAM\" != \"$MD5_ZERO_512\" ]; then fail_out FAIL_WBI2_VERIFY_AFTER_NOR_CHANGED 29; fi\n"
"finish_ok STAGE1_" MODE_STR "_COMPLETE\n";

__attribute__((constructor))
static void a1_stage1_launcher_ctor(void) {
    char exe[64];
    for (u32 i = 0; i < sizeof(exe); ++i) exe[i] = 0;
    i64 rl = sc6(SYS_readlinkat, AT_FDCWD, (i64)"/proc/self/exe", (i64)exe, (i64)(sizeof(exe) - 1u), 0, 0);
    if (rl <= 0 || !str_eq(exe, "/usr/bin/im.elf")) {
        write_ack(ACK_PATH, "REFUSED_WRONG_PROCESS", 0, rl);
        return;
    }

    i64 lfd = sc6(SYS_openat, AT_FDCWD, (i64)LOCK_PATH, O_WRONLY | O_CREAT | O_EXCL, 0644, 0, 0);
    if (lfd < 0) {
        write_ack(ACK_PATH, "REFUSED_ALREADY_LOCKED", 0, lfd);
        return;
    }
    sc6(SYS_close, lfd, 0, 0, 0, 0, 0);

    if (!write_file_bytes(STAGED_S1_STOCK, g_stage1_s1_stock, 4096u, 0644) ||
        !write_file_bytes(STAGED_S2_STOCK, g_stage1_s2_stock, 4096u, 0644) ||
        !write_file_bytes(STAGED_S3_STOCK, g_stage1_s3_stock, 4096u, 0644) ||
        !write_file_bytes(STAGED_S1_PATCH, g_stage1_s1_patch, 4096u, 0644) ||
        !write_file_bytes(STAGED_S2_PATCH, g_stage1_s2_patch, 4096u, 0644) ||
        !write_file_bytes(STAGED_S3_PATCH, g_stage1_s3_patch, 4096u, 0644) ||
        !write_file_bytes(STAGED_PARTINF, g_stage1_partinf, STAGE1_PARTINF_LEN, 0644) ||
        !write_file_bytes(SCRIPT_PATH, (const u8 *)g_flash_script, str_len(g_flash_script), 0755)) {
        write_ack(ACK_PATH, "ERR_STAGE_FILES", 0, -1);
        return;
    }

    int pfd[2] = {-1, -1};
    i64 prc = sc6(SYS_pipe2, (i64)pfd, O_CLOEXEC, 0, 0, 0, 0);
    if (prc < 0) {
        write_ack(ACK_PATH, "ERR_PIPE2", 0, prc);
        return;
    }

    i64 pid1 = sc6(SYS_clone, SIGCHLD, 0, 0, 0, 0, 0);
    if (pid1 < 0) {
        sc6(SYS_close, pfd[0], 0, 0, 0, 0, 0);
        sc6(SYS_close, pfd[1], 0, 0, 0, 0, 0);
        write_ack(ACK_PATH, "ERR_CLONE1", 0, pid1);
        return;
    }

    if (pid1 == 0) {
        sc6(SYS_close, pfd[0], 0, 0, 0, 0, 0);
        i64 sid = sc6(SYS_setsid, 0, 0, 0, 0, 0, 0);
        if (sid < 0) {
            u8 eb = 'S';
            sc6(SYS_write, pfd[1], (i64)&eb, 1, 0, 0, 0);
            sc6(SYS_close, pfd[1], 0, 0, 0, 0, 0);
            sc6(SYS_exit, 125, 0, 0, 0, 0, 0);
        }
        i64 pid2 = sc6(SYS_clone, SIGCHLD, 0, 0, 0, 0, 0);
        if (pid2 < 0) {
            u8 eb = 'C';
            sc6(SYS_write, pfd[1], (i64)&eb, 1, 0, 0, 0);
            sc6(SYS_close, pfd[1], 0, 0, 0, 0, 0);
            sc6(SYS_exit, 126, 0, 0, 0, 0, 0);
        }
        if (pid2 > 0) {
            sc6(SYS_close, pfd[1], 0, 0, 0, 0, 0);
            sc6(SYS_exit, 0, 0, 0, 0, 0, 0);
        }
        const char *argv[4] = { "/bin/busybox", "sh", SCRIPT_PATH, (const char *)0 };
        const char *envp[2] = { "PATH=/bin:/sbin:/usr/bin:/usr/sbin", (const char *)0 };
        sc6(SYS_execve, (i64)"/bin/busybox", (i64)argv, (i64)envp, 0, 0, 0);
        u8 eb = 'E';
        sc6(SYS_write, pfd[1], (i64)&eb, 1, 0, 0, 0);
        sc6(SYS_close, pfd[1], 0, 0, 0, 0, 0);
        sc6(SYS_exit, 127, 0, 0, 0, 0, 0);
    }

    sc6(SYS_close, pfd[1], 0, 0, 0, 0, 0);
    int wstatus = 0;
    i64 wrc = sc6(SYS_wait4, pid1, (i64)&wstatus, 0, 0, 0, 0);
    u8 err_byte = 0;
    i64 rrc = sc6(SYS_read, pfd[0], (i64)&err_byte, 1, 0, 0, 0);
    sc6(SYS_close, pfd[0], 0, 0, 0, 0, 0);

    if (rrc > 0) {
        write_ack(ACK_PATH, "ERR_EXEC_FAILED", pid1, (i64)err_byte);
        return;
    }
    if (wrc < 0 || wstatus != 0) {
        write_ack(ACK_PATH, "ERR_WAIT4_OR_CHILD_EXIT", pid1, wrc < 0 ? wrc : (i64)wstatus);
        return;
    }
    write_ack(ACK_PATH, "SPAWNED", pid1, 0);
}

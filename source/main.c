/* gta6-true-1440p - native 2560x1440 rendering for GTA VI (PS5, PPSA38500 01.002.001).
 *
 * Send this payload to the ELF loader (port 9021) with the game CLOSED. It stays resident and, every time the game
 * starts, freezes it once at launch, checks every original byte, patches, and lets it run:
 *
 *  1. Video-out mode table: the game builds its display mode list from one read-only constant, {3840,2160,60,1} at
 *     RVA 0x9aaacc0 (read only by the static initializer 0x8504940 that fills the table at 0xe3bd480). That 4K entry
 *     becomes 2560x1440 (and the two filled table entries, SDR 0xe3bd4ac / HDR 0xe3bd504, if the initializer already ran).
 *     The device's display settings are picked from this table, so the whole renderer sees a 1440p display, the way it
 *     sees a 1080p TV, which the game supports natively. About 116 render-size computations read that device size
 *     directly; patching the source fixes all of them at once.
 *  2. Output size: the three loads of the device size in CSettingsManager::ApplySettings (RVA 0x3f73db4/0x3f73dc9/
 *     0x3f73dd7) become immediates 2560/1440/1440. Sites as published by HSgod (github.com/HSgod/ps5-fpsunlocker-gta6,
 *     output_res); no code from that project is included.
 *  3. Scene scale: TAA2U::Update (RVA 0x62eadc0) becomes a fixed scale of 1.0 (the game's default is 2/3), so the 3D
 *     scene renders at the full 2560x1440. Fits in the game's stock 728 MB transient render budget.
 *  4. Screen viewports (fixes the loading screen): the 2D screen viewports take their pixel window from a size pair at
 *     0xe7bbaa4 that the game fills with the TV's 3840x2160 at run time. Its 12 unconditional readers (vmovsd in the
 *     viewport setup 0x853eba0/0x853ee79/0x853f60c and the device-reset path 0x44a2e60) are pointed at the patched mode
 *     constant (patch 1, now {2560,1440}) instead: only the rel32 of each load changes.
 *  5. HUD and menus at the right size: the UI is authored in 4K pixels and the game has no other UI size (even a 1080p
 *     PS5 output gets a 4K frame scaled down by the console). At 1440p the UI roots took the 2560x1440 screen size and
 *     the UI drew 1:1, so every HUD element was 1.5x too big. Three changes restore the 4K design space and scale it to
 *     the screen with the UI's own render scale:
 *     a. the default UI screen's GetWidth/GetHeight (RVA 0x1963f30/0x1963f40) return 3840/2160;
 *     b. the UI root update (0x1c8abc0) lays the 15 UI roots out at 3840x2160 (four loads of the post/UI size become
 *        immediates: 0x1c8ac97, 0x1c8acb2, 0x1c8b12a, 0x1c8b145);
 *     c. the root measure (0x1c8a3f0) sets each root's render scale (root+0x108) to 2/3 instead of 1.0 on every layout
 *        pass: its vbroadcastss at 0x1c8a400 reads the game's own 2/3 constant (0x9c7b9ec) instead of 1.0 (0x9c7a2dc).
 *     HUD, pause menu, map, loading screen and waypoints were checked on the console at 2560x1440.
 *
 * Every site is written only if all its bytes are the expected originals; if anything differs (other game version, another
 * patch already there) nothing is written and the game runs stock. Nothing is written to disk except the log.
 * Log: /data/true1440p/log.txt.
 *
 * Derived from LPZ Framegen's boot3 (github.com/Lilpez/LPZ-Framegen, GPL-3.0): process lookup, freeze-at-launch and
 * checked code writes. GPL-3.0-or-later. */
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <time.h>
#include <ps5/kernel.h>

#ifndef T1440_VERSION
#define T1440_VERSION "dev"
#endif
#define BASE          0x400000UL
#define HEAP_IMM      (BASE + 0x3e0fb70)   /* game version check: b8 50350000 (Pro) bb 802d0000 (base) */
#define HEAP_CREATED  (BASE + 0xe3d1f20)   /* qword: transient heap pages, 0 until created (= "still early in start-up") */
#define OUT_W 2560u
#define OUT_H 1440u
static const uint8_t HEAP_STOCK[10] = {0xb8, 0x50, 0x35, 0x00, 0x00, 0xbb, 0x80, 0x2d, 0x00, 0x00};

typedef struct { uint32_t app_id; uint64_t u1; uint32_t app_type; char title_id[10]; char u2[0x3c]; } app_info_t;
int sceKernelGetAppInfo(pid_t pid, app_info_t *info);
int sceNotificationSend(int userId, bool isLogged, const char *payload);

static FILE *g_log;
static void notify(const char *msg) {
  char buf[512];
  snprintf(buf, sizeof buf, "{\"rawData\":{\"viewTemplateType\":\"InteractiveToastTemplateB\",\"channelType\":\"Downloads\",\"useCaseId\":\"IDC\",\"toastOverwriteType\":\"No\",\"isImmediate\":true,\"priority\":100,\"viewData\":{\"message\":{\"body\":\"%s\"}},\"platformViews\":{}},\"createdDateTime\":\"2026-01-01T00:00:00.000Z\",\"expirationDuration\":0,\"queueType\":\"NotificationQueue\",\"viewTemplateType\":\"InteractiveToastTemplateB\",\"localNotificationId\":\"true1440p\"}", msg);
  sceNotificationSend(0xFE, true, buf);
}
static void logf2(const char *fmt, const char *a) { if (g_log) { fprintf(g_log, fmt, a); fflush(g_log); } }

static pid_t find_game(void) {   /* eboot.bin of title PPSA38500 */
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t sz = 0; pid_t found = -1;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return -1;
  sz += 16 * 1024;
  void *buf = malloc(sz); if (!buf) return -1;
  if (sysctl(mib, 4, buf, &sz, NULL, 0)) { free(buf); return -1; }
  for (char *p = buf; p < (char *)buf + sz;) {
    struct kinfo_proc *ki = (struct kinfo_proc *)p; if (ki->ki_structsize <= 0) break; p += ki->ki_structsize;
    if (strcmp(ki->ki_comm, "eboot.bin")) continue;
    app_info_t ai; memset(&ai, 0, sizeof ai);
    if (!sceKernelGetAppInfo(ki->ki_pid, &ai) && strstr(ai.title_id, "38500")) { found = ki->ki_pid; break; }
  }
  free(buf); return found;
}

static int write_code(pid_t pid, intptr_t addr, const void *buf, size_t len) {
  if (!kernel_proc_copyin(pid, buf, addr, len)) return 0;
  uint8_t probe;   /* process gone or address not mapped: do not touch its memory map */
  if (kernel_proc_copyout(pid, addr, &probe, 1)) return -1;
  intptr_t pg = addr & ~0x3fffL; size_t n = ((addr + len + 0x3fff) & ~0x3fffL) - pg;
  int old = kernel_get_vmem_protection(pid, pg, n);
  if (kernel_mprotect(pid, pg, n, PROT_READ | PROT_WRITE | PROT_EXEC)) return -1;
  int rc = kernel_proc_copyin(pid, buf, addr, len);
  kernel_mprotect(pid, pg, n, old);
  return rc;
}
static int write_checked(pid_t pid, intptr_t addr, const void *buf, size_t len) {
  uint8_t chk[32];
  if (len > sizeof chk || write_code(pid, addr, buf, len)) return -1;
  if (kernel_proc_copyout(pid, addr, chk, len) || memcmp(chk, buf, len)) return -1;
  return 0;
}

/* sites (RVA = game address - 0x400000) */
static const uint32_t OUT_RVA[3] = {0x3f73db4u, 0x3f73dc9u, 0x3f73dd7u};   /* mov eax,[rbx+0xe10] / mov eax,[rbx+0xe14] / mov ecx,[rbx+0xe14] */
static const uint8_t OUT_ORIG[3][6] = {{0x8b, 0x83, 0x10, 0x0e, 0, 0}, {0x8b, 0x83, 0x14, 0x0e, 0, 0}, {0x8b, 0x8b, 0x14, 0x0e, 0, 0}};
#define MODE_CONST_RVA 0x9aaacc0u
static const uint32_t MODE_ENT_RVA[2] = {0xe3bd4acu, 0xe3bd504u};            /* filled 4K table entries: SDR, HDR */
static const uint8_t K4[16] = {0x00, 0x0f, 0, 0, 0x70, 0x08, 0, 0, 0x3c, 0, 0, 0, 0x01, 0, 0, 0};   /* {3840,2160,60,1} */
#define TAA_RVA 0x62eadc0u
static const uint8_t TAA_ORIG[18] = {0xc4, 0xe2, 0x79, 0x18, 0x05, 0x23, 0x0c, 0x99, 0x03, 0xc5, 0xf8, 0x13, 0x87, 0x90, 0x00, 0x00, 0x00, 0xc3};
/* the 12 vmovsd xmm, qword [rip -> 0xe7bbaa4] (screen viewport size): address, first 4 bytes, stock rel32, new rel32 (-> 0x9aaacc0) */
static const struct { uint32_t rva; uint8_t op[4]; uint32_t old, neu; } VP[] = {
  {0x44a3343u, {0xc5,0xfb,0x10,0x05}, 0x0a318759u, 0x05607975u}, {0x44a3552u, {0xc5,0xfb,0x10,0x05}, 0x0a31854au, 0x05607766u},
  {0x44a3768u, {0xc5,0xfb,0x10,0x05}, 0x0a318334u, 0x05607550u}, {0x44a397eu, {0xc5,0xfb,0x10,0x05}, 0x0a31811eu, 0x0560733au},
  {0x44a3b94u, {0xc5,0xfb,0x10,0x05}, 0x0a317f08u, 0x05607124u}, {0x44a3daau, {0xc5,0xfb,0x10,0x05}, 0x0a317cf2u, 0x05606f0eu},
  {0x853ec26u, {0xc5,0xfb,0x10,0x0d}, 0x0627ce76u, 0x0156c092u}, {0x853ee73u, {0xc5,0xfb,0x10,0x0d}, 0x0627cc29u, 0x0156be45u},
  {0x853f0c0u, {0xc5,0xfb,0x10,0x0d}, 0x0627c9dcu, 0x0156bbf8u}, {0x853f30du, {0xc5,0xfb,0x10,0x0d}, 0x0627c78fu, 0x0156b9abu},
  {0x853f55au, {0xc5,0xfb,0x10,0x0d}, 0x0627c542u, 0x0156b75eu}, {0x853f7a7u, {0xc5,0xfb,0x10,0x0d}, 0x0627c2f5u, 0x0156b511u},
};
#define NVP ((int)(sizeof VP / sizeof VP[0]))
/* 5a. default UI screen GetWidth/GetHeight: mov eax,[post/UI W/H] -> mov eax,3840/2160; ret */
static const struct { uint32_t rva; uint8_t old[6], neu[6]; } UIG[] = {
  {0x1963f30u, {0x8b, 0x05, 0x2a, 0xa3, 0x3e, 0x0b}, {0xb8, 0x00, 0x0f, 0x00, 0x00, 0xc3}},
  {0x1963f40u, {0x8b, 0x05, 0x1e, 0xa3, 0x3e, 0x0b}, {0xb8, 0x70, 0x08, 0x00, 0x00, 0xc3}},
};
/* 5b. UI root update: the four loads of the post/UI size -> immediates 3840/2160 (+ nop) */
static const struct { uint32_t rva; int len; uint8_t old[7], neu[7]; } UIR[] = {
  {0x1c8ac97u, 7, {0x44, 0x8b, 0x2d, 0xc2, 0x35, 0x0c, 0x0b}, {0x41, 0xbd, 0x00, 0x0f, 0x00, 0x00, 0x90}},   /* mov r13d,3840 */
  {0x1c8acb2u, 6, {0x8b, 0x05, 0xac, 0x35, 0x0c, 0x0b},       {0xb8, 0x70, 0x08, 0x00, 0x00, 0x90}},         /* mov eax,2160 */
  {0x1c8b12au, 7, {0x44, 0x8b, 0x25, 0x2f, 0x31, 0x0c, 0x0b}, {0x41, 0xbc, 0x00, 0x0f, 0x00, 0x00, 0x90}},   /* mov r12d,3840 */
  {0x1c8b145u, 6, {0x8b, 0x05, 0x19, 0x31, 0x0c, 0x0b},       {0xb8, 0x70, 0x08, 0x00, 0x00, 0x90}},         /* mov eax,2160 */
};
/* 5c. root measure: vbroadcastss xmm0,[1.0] -> [2/3] (rel32 only); the store to root+0x108 follows at 0x1c8a41d */
#define UIS_RVA 0x1c8a400u
#define UIS_K23_RVA 0x9c7b9ecu   /* rodata 0x3f2aaaab = 2/3 */
static const uint8_t UIS_OLD[9] = {0xc4, 0xe2, 0x79, 0x18, 0x05, 0xd3, 0xfe, 0xfe, 0x07};
static const uint8_t UIS_NEU[4] = {0xe3, 0x15, 0xff, 0x07};

/* the process is frozen: 1 = applied, 0 = not far enough yet (try again), <0 = give up (game runs stock) */
static int try_patch(pid_t pid) {
  uint8_t cur[18]; uint64_t created = 0;
  if (kernel_proc_copyout(pid, HEAP_IMM, cur, 10)) return 0;
  if (cur[0] == 0 && cur[5] == 0) return 0;
  if (memcmp(cur, HEAP_STOCK, 10)) { logf2("%s\n", "unknown game version (start-up bytes differ): nothing patched"); return -1; }
  if (kernel_proc_copyout(pid, HEAP_CREATED, &created, 8)) return 0;
  if (created) { logf2("%s\n", "too late: the game was already past start-up; nothing patched (send the payload before starting the game)"); return -2; }

  /* check everything first, write nothing until all of it matches */
  for (int i = 0; i < 3; i++)
    if (kernel_proc_copyout(pid, BASE + OUT_RVA[i], cur, 6) || memcmp(cur, OUT_ORIG[i], 6)) {
      logf2("%s\n", "output size site differs (another resolution patch running?): nothing patched"); return -3; }
  if (kernel_proc_copyout(pid, BASE + MODE_CONST_RVA, cur, 16) || memcmp(cur, K4, 16)) {
    logf2("%s\n", "mode table constant differs: nothing patched"); return -4; }
  int filled[2];
  for (int i = 0; i < 2; i++) {   /* all zero (not filled yet) or exactly the 4K entry */
    uint32_t t[4];
    if (kernel_proc_copyout(pid, BASE + MODE_ENT_RVA[i], t, 16)) return 0;
    filled[i] = !memcmp(t, K4, 16);
    if (!filled[i] && (t[0] | t[1] | t[2] | t[3])) { logf2("%s\n", "mode table entry differs: nothing patched"); return -5; }
  }
  if (kernel_proc_copyout(pid, BASE + TAA_RVA, cur, 18) || memcmp(cur, TAA_ORIG, 18)) {
    logf2("%s\n", "scene scale function differs (another resolution patch running?): nothing patched"); return -6; }
  for (int i = 0; i < NVP; i++) {
    uint32_t rel;
    if (kernel_proc_copyout(pid, BASE + VP[i].rva, cur, 8) || memcmp(cur, VP[i].op, 4) || (memcpy(&rel, cur + 4, 4), rel != VP[i].old)) {
      logf2("%s\n", "screen viewport site differs: nothing patched"); return -11; }
  }
  for (int i = 0; i < 2; i++)
    if (kernel_proc_copyout(pid, BASE + UIG[i].rva, cur, 6) || memcmp(cur, UIG[i].old, 6)) {
      logf2("%s\n", "UI screen size site differs: nothing patched"); return -13; }
  for (int i = 0; i < 4; i++)
    if (kernel_proc_copyout(pid, BASE + UIR[i].rva, cur, UIR[i].len) || memcmp(cur, UIR[i].old, UIR[i].len)) {
      logf2("%s\n", "UI root layout site differs: nothing patched"); return -14; }
  uint32_t k23 = 0;
  if (kernel_proc_copyout(pid, BASE + UIS_K23_RVA, &k23, 4) || k23 != 0x3f2aaaabu ||
      kernel_proc_copyout(pid, BASE + UIS_RVA, cur, 9) || memcmp(cur, UIS_OLD, 9)) {
    logf2("%s\n", "UI render scale site differs: nothing patched"); return -15; }

  /* 1. mode table */
  uint32_t wh[2] = {OUT_W, OUT_H};
  if (write_checked(pid, BASE + MODE_CONST_RVA, wh, 8)) { logf2("%s\n", "mode table constant write failed"); return -7; }
  for (int i = 0; i < 2; i++)
    if (filled[i] && write_checked(pid, BASE + MODE_ENT_RVA[i], wh, 8)) { logf2("%s\n", "mode table entry write failed"); return -8; }
  /* 2. output size: mov eax/eax/ecx, imm32; nop */
  for (int i = 0; i < 3; i++) {
    uint32_t v = i == 0 ? OUT_W : OUT_H; uint8_t p[6] = {(uint8_t)(i == 2 ? 0xb9 : 0xb8), 0, 0, 0, 0, 0x90}; memcpy(p + 1, &v, 4);
    if (write_checked(pid, BASE + OUT_RVA[i], p, 6)) { logf2("%s\n", "output size write failed"); return -9; }
  }
  /* 3. scene scale 1.0: mov eax,1.0f; mov [rdi+0x90],eax; mov [rdi+0x94],eax; ret */
  float one = 1.0f; uint8_t taa[18] = {0xb8, 0, 0, 0, 0, 0x89, 0x87, 0x90, 0, 0, 0, 0x89, 0x87, 0x94, 0, 0, 0, 0xc3};
  memcpy(taa + 1, &one, 4);
  if (write_checked(pid, BASE + TAA_RVA, taa, 18)) { logf2("%s\n", "scene scale write failed"); return -10; }
  /* 4. screen viewport size loads -> the patched mode constant (rel32 only) */
  for (int i = 0; i < NVP; i++)
    if (write_checked(pid, BASE + VP[i].rva + 4, &VP[i].neu, 4)) { logf2("%s\n", "screen viewport write failed"); return -12; }
  /* 5. UI: 4K design space (screen getters + root layout), drawn at render scale 2/3 */
  for (int i = 0; i < 2; i++)
    if (write_checked(pid, BASE + UIG[i].rva, UIG[i].neu, 6)) { logf2("%s\n", "UI screen size write failed"); return -16; }
  for (int i = 0; i < 4; i++)
    if (write_checked(pid, BASE + UIR[i].rva, UIR[i].neu, UIR[i].len)) { logf2("%s\n", "UI root layout write failed"); return -17; }
  if (write_checked(pid, BASE + UIS_RVA + 5, UIS_NEU, 4)) { logf2("%s\n", "UI render scale write failed"); return -18; }
  if (g_log) { fprintf(g_log, "patched: display mode 4K -> %ux%u (filled entries: SDR %s, HDR %s), output %ux%u, scene scale 1.0, 12 screen viewport loads, UI 3840x2160 at scale 2/3\n",
                       OUT_W, OUT_H, filled[0] ? "yes" : "not yet", filled[1] ? "yes" : "not yet", OUT_W, OUT_H); fflush(g_log); }
  return 1;
}

int main(void) {
  /* one copy at a time: a second one (sent again without a restart) would fight over the same launch */
  int lock = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(9144); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (lock < 0 || bind(lock, (struct sockaddr *)&a, sizeof a)) { notify("True 1440p: already running"); return 1; }

  mkdir("/data/true1440p", 0777);
  g_log = fopen("/data/true1440p/log.txt", "w");
  logf2("gta6-true-1440p %s: waiting for GTA VI\n", T1440_VERSION);
  notify("True 1440p " T1440_VERSION ": ready, start GTA VI");
  for (;;) {
    while (find_game() > 0) sleep(2);              /* (sent with the game open: wait for it to close) */
    pid_t pid;
    for (;;) { pid = find_game(); if (pid > 0) break; usleep(2000); }
    int r = 0, tries = 0;
    for (; tries < 5000; tries++) {                /* about 5 s */
      /* while the game is still loading (code not mapped yet) only look: freeze it once, when the patch can go in */
      uint8_t pr[10];
      if (kernel_proc_copyout(pid, HEAP_IMM, pr, sizeof pr) || (pr[0] == 0 && pr[5] == 0)) { usleep(1000); continue; }
      int frozen = !kill(pid, SIGSTOP);
      r = try_patch(pid);
      if (frozen) kill(pid, SIGCONT);
      if (r != 0) break;
      usleep(1000);
    }
    if (r == 1) notify("True 1440p: native 2560x1440 on");
    else { logf2("%s\n", "not patched this launch: the game runs stock"); notify("True 1440p: not applied this launch (see /data/true1440p/log.txt)"); }
    while (find_game() == pid) sleep(2);          /* next launch */
  }
}

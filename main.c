/*
 * novenc - One-shot PS5 payload to disable background video recording
 * Based on hush by disco-trooper (https://github.com/disco-trooper/hush)
 * Licensed under GNU GPL-3.0 (see LICENSE)
 */
#include <stdint.h>
#include <string.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <time.h>
#include <unistd.h>
#include <ps5/kernel.h>

#define TARGET "SceAvCapture"
#define VENC_LIB "libSceVenc.sprx"
#define VENC_SYM "sceVencStartEncode"
#define MAIN_MOD "eboot.bin"
#define PID_MAX_SCAN 99999
#define MAX_SLOTS 32
#define GADGET_LEN 3
#define GADGET_WINDOW 0x80000
#define DATA_SCAN 0x800000
#define INTERVAL_S 20

typedef struct notify_request {
    char useless1[45];
    char message[3075];
} notify_request_t;

int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);

static struct {
    int pid;
    intptr_t base;
    intptr_t real;
    intptr_t gadget;
    intptr_t slots[MAX_SLOTS];
    int nslots;
} g;

static int g_state = -1;
static time_t g_last_notify;

static void x_memset(void *d, int c, size_t n) {
    unsigned char *p = d;
    while (n--) *p++ = (unsigned char)c;
}

static void x_memcpy(void *d, const void *s, size_t n) {
    unsigned char *dp= d;
    const unsigned char *sp = s;
    while (n--) *dp++ = *sp++;
}

static int x_strncmp(const char *a, const char *b, size_t n) {
    while (n--) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) return 0;
        a++; b++;
    }
    return 0;
}

static void notify(const char *msg) {
    notify_request_t req;
    time_t now = time(NULL);
    if (now - g_last_notify < 5) return;
    g_last_notify = now;
    x_memset(&req, 0, sizeof(req));
    for (size_t i = 0; i < sizeof(req.message) - 1 && msg[i]; i++)
        req.message[i] = msg[i];
    sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

static int proc_info(int pid, struct kinfo_proc *out) {
    unsigned char raw[1400];
    int mib[4] = {CTL_KERN, KERN_PROC, 1, pid};
    size_t len = sizeof(raw);
    x_memset(raw, 0, sizeof(raw));
    if (sysctl(mib, 4, raw, &len, NULL, 0) != 0 || len < sizeof(*out)) return -1;
    x_memcpy(out, raw, sizeof(*out));
    return out->ki_pid == pid ? 0 : -1;
}

static int find_pid(const char *name) {
    struct kinfo_proc kp;
    for (int pid = 1; pid <= PID_MAX_SCAN; pid++) {
        if (proc_info(pid, &kp) == 0 && x_strncmp(kp.ki_comm, name, COMMLEN) == 0)
            return pid;
    }
    return -1;
}

static intptr_t find_gadget(int pid, intptr_t base, intptr_t entry) {
    intptr_t lo = entry - GADGET_WINDOW / 2;
    intptr_t hi = entry + GADGET_WINDOW / 2;
    if (lo < base) lo = base;
    for (intptr_t addr = lo; addr + GADGET_LEN <= hi; addr += 0x1000) {
        unsigned char page[4096];
        size_t want = sizeof(page);
        if (addr + (intptr_t)want > hi) want = (size_t)(hi - addr);
        if (kernel_proc_copyout(pid, addr, page, want) != 0) continue;
        for (size_t i = 0; i + GADGET_LEN <= want; i++) {
            if (page[i] == 0x31 && page[i + 1] == 0xc0 && page[i + 2] == 0xc3)
                return addr + (intptr_t)i;
        }
    }
    return 0;
}

static int find_slots(int pid, intptr_t base, intptr_t end, intptr_t want, intptr_t *out, int max) {
    int found = 0;
    for (intptr_t addr = base; addr + 8 <= end; addr += 0x1000) {
        unsigned char page[4096];
        size_t len = (size_t)(end - addr);
        if (len > sizeof(page)) len = sizeof(page);
        if (kernel_proc_copyout(pid, addr, page, len) != 0) continue;
        for (size_t i = 0; i + 8 <= len; i += 8) {
            intptr_t v;
            x_memcpy(&v, page + i, 8);
            if (v != want) continue;
            if (found < max) out[found] = addr + (intptr_t)i;
            found++;
        }
    }
    return found;
}

static int resolve(int pid) {
    uint32_t lib_handle = 0, main_handle = 0;
    if (kernel_dynlib_handle(pid, VENC_LIB, &lib_handle) != 0) return -1;
    g.real = kernel_dynlib_dlsym(pid, lib_handle, VENC_SYM);
    if (g.real == 0) return -1;
    if (kernel_dynlib_handle(pid, MAIN_MOD, &main_handle) != 0) return -1;
    g.base = kernel_dynlib_mapbase_addr(pid, main_handle);
    if (g.base == 0) return -1;
    intptr_t entry = kernel_dynlib_entry_addr(pid, main_handle);
    if (entry == 0) return -1;
    g.gadget = find_gadget(pid, g.base, entry);
    if (g.gadget == 0) return -1;
    int n = find_slots(pid, g.base + 0x1000, g.base + DATA_SCAN, g.real, g.slots, MAX_SLOTS);
    if (n > MAX_SLOTS) n = MAX_SLOTS;
    g.pid = pid;
    g.nslots = n;
    return 0;
}

static int apply(int pid) {
    if (resolve(pid) != 0) return -1;
    if (g.nslots == 0) {
        int n = find_slots(pid, g.base + 0x1000, g.base + DATA_SCAN, g.gadget, g.slots, MAX_SLOTS);
        if (n > 0) {
            g.nslots = n > MAX_SLOTS ? MAX_SLOTS : n;
            return 0;
        }
        return 1;
    }
    for (int i = 0; i < g.nslots; i++) {
        intptr_t cur = 0;
        if (kernel_proc_copyin(pid, &g.gadget, g.slots[i], 8) != 0) return -2;
        if (kernel_proc_copyout(pid, g.slots[i], &cur, 8) != 0 || cur != g.gadget) return -2;
    }
    intptr_t tmp[MAX_SLOTS];
    if (find_slots(pid, g.base + 0x1000, g.base + DATA_SCAN, g.real, tmp, MAX_SLOTS) != 0) return -2;
    g.nslots = find_slots(pid, g.base + 0x1000, g.base + DATA_SCAN, g.gadget, g.slots, MAX_SLOTS);
    if (g.nslots > MAX_SLOTS) g.nslots = MAX_SLOTS;
    return 0;
}

int main(void) {
    syscall(464, -1, "novenc.elf");

    for (;;) {
        int pid = find_pid(TARGET);
        if (pid <= 1) {
            if (g_state != -2) g_state = -2;
            sleep(INTERVAL_S);
            continue;
        }
        int rc = apply(pid);
        if (rc == 0) {
            if (g_state != g.nslots) {
                g_state = g.nslots;
                if (g.nslots == 1)      notify("novenc: video capture off (1/4 slots)");
                else if (g.nslots == 2) notify("novenc: video capture off (2/4 slots)");
                else if (g.nslots == 3) notify("novenc: video capture off (3/4 slots)");
                else if (g.nslots == 4) {
                    notify("novenc: video capture off (4/4 slots), exiting");
                    return 0;
                } else if (g.nslots > 4) {
                    notify("novenc: video capture off (>4 slots), exiting");
                    return 0;
                }
            }
        } else if (rc != 1) {
            if (g_state != -2) {
                notify("novenc: failed, still retrying");
                g_state = -2;
            }
        }
        sleep(INTERVAL_S);
    }
}

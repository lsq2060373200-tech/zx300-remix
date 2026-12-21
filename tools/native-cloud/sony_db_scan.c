/* SPDX-License-Identifier: MIT
 * Trigger Sony's MediaStoreService MediaScanner without restarting the
 * Sony service framework. Uses the installed Sony client library directly.
 */
#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>
#include <pthread.h>

static volatile int scan_finished = -1;
static volatile int scan_cur = -1, scan_total = -1;

static void listener_finished(void *self, int status) {
    (void)self;
    scan_finished = status;
}
static void listener_progress(void *self, int cur, int total) {
    (void)self;
    scan_cur = cur;
    scan_total = total;
}
static void listener_noop(void) { }

/* IMediaScannerListener's virtuals, as consumed by MediaScanner::OnFinished
 * (offset 8) and MediaScanner::OnProgress (offset 12). */
static void *listener_vtable[4] = {
    (void *)listener_noop, (void *)listener_noop,
    (void *)listener_finished, (void *)listener_progress
};
struct listener_object { void **vptr; };
static struct listener_object listener = { listener_vtable };

struct shared_ptr_words { void *ptr; void *control; };

static int (*start_application_fn)(void *);
static void *framework_thread(void *arg) {
    int rc = start_application_fn(arg);
    fprintf(stderr, "framework_loop_exit rc=%d\n", rc);
    return NULL;
}

int main(int argc, char **argv) {
    int language = argc > 1 ? atoi(argv[1]) : 12;
    int lock = open("/tmp/sony-db-scan.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) {
        fprintf(stderr, "already_running\n");
        return 5;
    }
    void *core = dlopen("/system/vendor/sony/lib/libpstcore.so", RTLD_NOW | RTLD_GLOBAL);
    if (!core) {
        fprintf(stderr, "dlopen_core_failed: %s\n", dlerror());
        return 1;
    }
    void *(*get_reference)(void) = (void *(*)(void))dlsym(core, "_ZN3pst4core9Framework12GetReferenceEv");
    int (*start_application)(void *) = (int (*)(void *))dlsym(core, "_ZN3pst4core9Framework27StartForApplicationTestOnlyEv");
    if (!get_reference || !start_application) {
        fprintf(stderr, "dlsym_core_failed: %s\n", dlerror());
        return 2;
    }
    void *framework = get_reference();
    if (!framework) {
        fprintf(stderr, "no_framework\n");
        return 3;
    }
    start_application_fn = start_application;
    pthread_t thread;
    if (pthread_create(&thread, NULL, framework_thread, framework)) {
        fprintf(stderr, "framework_thread_failed\n");
        return 4;
    }
    pthread_detach(thread);
    usleep(1200 * 1000);
    fprintf(stderr, "framework_running\n");
    void *h = dlopen("/system/vendor/sony/lib/libMediaStoreServiceClient.so", RTLD_NOW | RTLD_GLOBAL);
    if (!h) {
        fprintf(stderr, "dlopen_failed: %s\n", dlerror());
        return 1;
    }
    void *(*get_instance)(void) = (void *(*)(void))dlsym(h,
        "_ZN3pst8services10mediastore17MediaStoreService11GetInstanceEv");
    void (*get_scanner)(struct shared_ptr_words *, void *) =
        (void (*)(struct shared_ptr_words *, void *))dlsym(h,
        "_ZN3pst8services10mediastore17MediaStoreService15GetMediaScannerEv");
    int (*scan)(void *, void *, int) = (int (*)(void *, void *, int))dlsym(h,
        "_ZN3pst8services12mediascanner12MediaScanner4ScanEPNS1_21IMediaScannerListenerENS_12mediascanner10language_tE");
    if (!get_instance || !get_scanner || !scan) {
        fprintf(stderr, "dlsym_failed: %s\n", dlerror());
        return 2;
    }
    void *service = get_instance();
    if (!service) {
        fprintf(stderr, "no_service\n");
        return 3;
    }
    struct shared_ptr_words scanner = { 0, 0 };
    get_scanner(&scanner, service);
    if (!scanner.ptr) {
        fprintf(stderr, "no_scanner\n");
        return 4;
    }
    fprintf(stderr, "scan_request language=%d\n", language);
    int rc = scan(scanner.ptr, &listener, language);
    fprintf(stderr, "scan_start rc=%d\n", rc);
    if (rc != 0) {
        fprintf(stderr, "scan_start_failed rc=%d\n", rc);
        _exit(1);
    }
    long waited = 0;
    int last_cur = -2, last_total = -2;
    while (scan_finished < 0 && waited < 1800) {
        if (scan_cur != last_cur || scan_total != last_total) {
            fprintf(stderr, "scan_progress %d/%d\n", scan_cur, scan_total);
            last_cur = scan_cur;
            last_total = scan_total;
        }
        sleep(1);
        waited++;
    }
    if (scan_finished >= 0)
        fprintf(stderr, "scan_finished status=%d\n", scan_finished);
    else
        fprintf(stderr, "scan_timeout\n");
    /* The pst framework crashes in its C++ teardown on this firmware. The
     * scan is already complete; skip destructors and let init reap us. */
    _exit(scan_finished >= 0 ? 0 : 1);
}

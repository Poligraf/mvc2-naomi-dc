/* device_shim.c  Preloaded under qemu: a FIFO in /dev/input says it is the cabinet's button device: "gpio-keys", the cabinet's
 * keys and no Enter. device_test.sh */
#include <linux/input.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
int ioctl(int fd, unsigned long rq, ...) {
    static const unsigned char cab[] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_1, KEY_5, KEY_2,
        KEY_6, KEY_PAGEUP, KEY_PAGEDOWN, KEY_HOME, KEY_END, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P };
    va_list a; void* p; struct stat st; unsigned i, len = _IOC_SIZE(rq);
    va_start(a, rq); p = va_arg(a, void*); va_end(a);
    if (_IOC_TYPE(rq) == 'E' && fstat(fd, &st) == 0 && S_ISFIFO(st.st_mode)) {
        memset(p, 0, len);
        if (_IOC_NR(rq) == _IOC_NR(EVIOCGNAME(0))) { strncpy(p, "gpio-keys", len - 1); return 9; }
        if (_IOC_NR(rq) == _IOC_NR(EVIOCGBIT(EV_KEY, 0)))
            for (i = 0; i < sizeof cab; i++) ((unsigned char*)p)[cab[i] / 8] |= 1 << cab[i] % 8;
        return (int)len;
    }
    return (int)syscall(SYS_ioctl, fd, rq, p);
}

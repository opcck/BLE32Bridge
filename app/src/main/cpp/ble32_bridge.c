#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <unistd.h>

#define TARGET_VID 0x2717
#define TARGET_PID 0x32B9

#define BITS_PER_LONG (sizeof(unsigned long) * 8)
#define NBITS(x) ((((x) - 1) / BITS_PER_LONG) + 1)
#define TEST_BIT(bit, array) ((array[(bit) / BITS_PER_LONG] >> ((bit) % BITS_PER_LONG)) & 1UL)

static volatile sig_atomic_t g_running = 1;

static void on_signal(int sig) {
    (void)sig;
    g_running = 0;
}

static void log_msg(const char *msg) {
    printf("%s\n", msg);
    fflush(stdout);
}

static int create_uinput_keyboard(void) {
    int ufd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (ufd < 0) {
        ufd = open("/dev/input/uinput", O_WRONLY | O_NONBLOCK);
    }
    if (ufd < 0) {
        printf("[错误] 无法打开 /dev/uinput: %s\n", strerror(errno));
        fflush(stdout);
        return -1;
    }

    ioctl(ufd, UI_SET_EVBIT, EV_KEY);
    ioctl(ufd, UI_SET_EVBIT, EV_SYN);

    const int keys[] = {BTN_0, BTN_1, BTN_2, BTN_3, BTN_4};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        ioctl(ufd, UI_SET_KEYBIT, keys[i]);
    }

    struct uinput_user_dev uud;
    memset(&uud, 0, sizeof(uud));
    snprintf(uud.name, UINPUT_MAX_NAME_SIZE, "BLE-3-2 Virtual Keys");
    uud.id.bustype = BUS_VIRTUAL;
    uud.id.vendor = 0x1234;
    uud.id.product = 0x5678;
    uud.id.version = 1;

    if (write(ufd, &uud, sizeof(uud)) < 0) {
        printf("[错误] 写入 uinput_user_dev 失败: %s\n", strerror(errno));
        fflush(stdout);
        close(ufd);
        return -1;
    }

    if (ioctl(ufd, UI_DEV_CREATE) < 0) {
        printf("[错误] UI_DEV_CREATE 失败: %s\n", strerror(errno));
        fflush(stdout);
        close(ufd);
        return -1;
    }

    log_msg("[就绪] 已创建虚拟按键设备: BLE-3-2 Virtual Keys (BUTTON_1~BUTTON_5)");
    return ufd;
}

static void emit_key(int ufd, int keycode, const char *label) {
    struct input_event ev;
    memset(&ev, 0, sizeof(ev));

    ev.type = EV_KEY;
    ev.code = (uint16_t)keycode;
    ev.value = 1;
    write(ufd, &ev, sizeof(ev));

    memset(&ev, 0, sizeof(ev));
    ev.type = EV_SYN;
    ev.code = SYN_REPORT;
    ev.value = 0;
    write(ufd, &ev, sizeof(ev));

    usleep(50000);

    memset(&ev, 0, sizeof(ev));
    ev.type = EV_KEY;
    ev.code = (uint16_t)keycode;
    ev.value = 0;
    write(ufd, &ev, sizeof(ev));

    memset(&ev, 0, sizeof(ev));
    ev.type = EV_SYN;
    ev.code = SYN_REPORT;
    ev.value = 0;
    write(ufd, &ev, sizeof(ev));

    printf("[按键] %s\n", label);
    fflush(stdout);
}

static bool is_target_touch_device(int fd, char *out_name, size_t name_len) {
    struct input_id id;
    memset(&id, 0, sizeof(id));
    if (ioctl(fd, EVIOCGID, &id) < 0) {
        return false;
    }

    char name[128] = {0};
    ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);

    bool id_match = (id.vendor == TARGET_VID && id.product == TARGET_PID);
    bool name_match = (strstr(name, "BLE-3-2") != NULL);
    if (!id_match && !name_match) {
        return false;
    }

    unsigned long evbit[NBITS(EV_MAX)] = {0};
    unsigned long absbit[NBITS(ABS_MAX)] = {0};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(evbit)), evbit) < 0) {
        return false;
    }
    if (!TEST_BIT(EV_ABS, evbit)) {
        return false;
    }
    if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(absbit)), absbit) < 0) {
        return false;
    }

    bool has_abs_xy = TEST_BIT(ABS_X, absbit) && TEST_BIT(ABS_Y, absbit);
    bool has_mt_xy = TEST_BIT(ABS_MT_POSITION_X, absbit) && TEST_BIT(ABS_MT_POSITION_Y, absbit);
    if (!has_abs_xy && !has_mt_xy) {
        return false;
    }

    snprintf(out_name, name_len, "%s (VID=%04x PID=%04x)", name, id.vendor, id.product);
    return true;
}

static int find_target_device(char *out_path, size_t path_len, char *out_name, size_t name_len) {
    for (int i = 0; i < 64; i++) {
        char path[64];
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) {
            continue;
        }
        if (is_target_touch_device(fd, out_name, name_len)) {
            snprintf(out_path, path_len, "%s", path);
            return fd;
        }
        close(fd);
    }
    return -1;
}

static int get_axis_range(int fd, int axis1, int axis2) {
    struct input_absinfo info;
    memset(&info, 0, sizeof(info));
    if (ioctl(fd, EVIOCGABS(axis1), &info) == 0 && info.maximum > info.minimum) {
        return info.maximum - info.minimum;
    }
    memset(&info, 0, sizeof(info));
    if (ioctl(fd, EVIOCGABS(axis2), &info) == 0 && info.maximum > info.minimum) {
        return info.maximum - info.minimum;
    }
    return 1000;
}

static void dispatch_gesture(int ufd, int dx, int dy, int thresh_x, int thresh_y) {
    int adx = dx < 0 ? -dx : dx;
    int ady = dy < 0 ? -dy : dy;

    if (adx < thresh_x && ady < thresh_y) {
        emit_key(ufd, BTN_4, "中键点击 -> BUTTON_5");
    } else if (ady >= adx) {
        if (dy < 0) {
            emit_key(ufd, BTN_0, "短按上滑 (Y减小) -> BUTTON_1");
        } else {
            emit_key(ufd, BTN_1, "短按下滑 (Y增大) -> BUTTON_2");
        }
    } else {
        if (dx < 0) {
            emit_key(ufd, BTN_2, "短按左滑 (X减小) -> BUTTON_3");
        } else {
            emit_key(ufd, BTN_3, "短按右滑 (X增大) -> BUTTON_4");
        }
    }
}

int main(void) {
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);

    log_msg("[启动] BLE-3-2 虚拟按键桥接引擎已启动");

    int ufd = create_uinput_keyboard();
    if (ufd < 0) {
        return 1;
    }

    bool waiting_logged = false;

    while (g_running) {
        char dev_path[64] = {0};
        char dev_name[160] = {0};
        int fd = find_target_device(dev_path, sizeof(dev_path), dev_name, sizeof(dev_name));
        if (fd < 0) {
            if (!waiting_logged) {
                log_msg("[等待] 未检测到 BLE-3-2 触摸通道，请确认蓝牙已连接...");
                waiting_logged = true;
            }
            usleep(1200000);
            continue;
        }

        waiting_logged = false;
        if (ioctl(fd, EVIOCGRAB, 1) < 0) {
            printf("[警告] EVIOCGRAB 独占拦截失败 (%s): %s\n", dev_path, strerror(errno));
            fflush(stdout);
            close(fd);
            usleep(1500000);
            continue;
        }

        int range_x = get_axis_range(fd, ABS_MT_POSITION_X, ABS_X);
        int range_y = get_axis_range(fd, ABS_MT_POSITION_Y, ABS_Y);
        int thresh_x = range_x / 18;
        int thresh_y = range_y / 18;
        if (thresh_x < 10) thresh_x = 10;
        if (thresh_y < 10) thresh_y = 10;

        printf("[已接管] %s -> %s (范围 %dx%d)\n", dev_name, dev_path, range_x, range_y);
        fflush(stdout);

        bool touching = false;
        bool has_start_x = false;
        bool has_start_y = false;
        int start_x = 0, start_y = 0;
        int cur_x = 0, cur_y = 0;

        while (g_running) {
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(fd, &rfds);
            struct timeval tv;
            tv.tv_sec = 0;
            tv.tv_usec = 300000;

            int ret = select(fd + 1, &rfds, NULL, NULL, &tv);
            if (ret < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (ret == 0) {
                continue;
            }

            struct input_event ev;
            ssize_t n = read(fd, &ev, sizeof(ev));
            if (n <= 0) {
                if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
                    continue;
                }
                log_msg("[断开] BLE-3-2 已断开连接，等待重新连接...");
                break;
            }
            if (n != (ssize_t)sizeof(ev)) {
                continue;
            }

            if (ev.type == EV_ABS) {
                if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) {
                    cur_x = ev.value;
                    if (!has_start_x) {
                        start_x = cur_x;
                        has_start_x = true;
                    }
                } else if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) {
                    cur_y = ev.value;
                    if (!has_start_y) {
                        start_y = cur_y;
                        has_start_y = true;
                    }
                } else if (ev.code == ABS_MT_TRACKING_ID) {
                    if (ev.value >= 0) {
                        touching = true;
                    } else if (ev.value == -1 && touching) {
                        dispatch_gesture(ufd, cur_x - start_x, cur_y - start_y, thresh_x, thresh_y);
                        touching = false;
                        has_start_x = false;
                        has_start_y = false;
                    }
                }
            } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
                if (ev.value == 1) {
                    touching = true;
                } else if (ev.value == 0 && touching) {
                    dispatch_gesture(ufd, cur_x - start_x, cur_y - start_y, thresh_x, thresh_y);
                    touching = false;
                    has_start_x = false;
                    has_start_y = false;
                }
            }
        }

        ioctl(fd, EVIOCGRAB, 0);
        close(fd);
    }

    ioctl(ufd, UI_DEV_DESTROY);
    close(ufd);
    log_msg("[停止] 引擎已安全退出，遥控器恢复默认功能");
    return 0;
}

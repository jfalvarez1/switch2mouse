/* switch2mouse: Switch 2 Pro Controller or Switch 1 Pro Controller (USB) as a mouse.
   Default: left stick = cursor, right stick = scroll, B = left click, A = right click,
   R = middle click, left stick click = Ctrl+click, Capture = toggle mouse/controller mode.
   Settings and button mapping are read from switch2mouse.ini next to the exe.
   USB init byte sequences and report layouts follow SDL's src/joystick/hidapi/SDL_hidapi_switch2.c
   and SDL_hidapi_switch.c (zlib license). */
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <setupapi.h>
#include <winusb.h>
#include <hidsdi.h>
#include <mmsystem.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* Defaults, used when switch2mouse.ini is missing or leaves a setting out. */
#define DEF_SPEED          1600.0 /* cursor pixels per second at full tilt */
#define DEF_CURVE          2.0    /* 1 = linear, higher = finer control near center */
#define DEF_DEADZONE       0.12   /* fraction of stick travel ignored around center */
#define DEF_SCROLL_SPEED   1200.0 /* wheel units per second at full tilt (120 = one notch) */
#define DEF_SCROLL_STEP    30     /* smallest wheel delta sent at once */
#define DEF_LED_MOUSE      0x0f   /* all four LEDs in mouse mode */
#define DEF_LED_CONTROLLER 0x01   /* one LED in controller mode */

/* Button = (report byte << 8) | bit, per SDL's HandleSwitchProState.
   Face buttons are named from SDL's positions (bottom = B, right = A, left = Y, top = X). */
#define BTN_B       0x0301
#define BTN_A       0x0302
#define BTN_Y       0x0304
#define BTN_X       0x0308
#define BTN_R       0x0310
#define BTN_ZR      0x0320
#define BTN_PLUS    0x0340
#define BTN_RSTICK  0x0380
#define BTN_DOWN    0x0401
#define BTN_RIGHT   0x0402
#define BTN_LEFT    0x0404
#define BTN_UP      0x0408
#define BTN_L       0x0410
#define BTN_ZL      0x0420
#define BTN_MINUS   0x0440
#define BTN_LSTICK  0x0480
#define BTN_HOME    0x0501
#define BTN_CAPTURE 0x0502
#define BTN_GR      0x0504
#define BTN_GL      0x0508
#define BTN_C       0x0510

#define REPORT_PRO     0x09 /* the format switch2mouse asks for */
#define REPORT_UNIFIED 0x05 /* the format SDL-based programs (e.g. Dolphin) switch the controller to */

/* Switch 1 Pro Controller: everything goes through its HID interface. */
#define REPORT_SW1_FULL  0x30 /* buttons and sticks */
#define REPORT_SW1_REPLY 0x21 /* answer to a command */
#define REPORT_SW1_USB   0x81 /* answer to a USB setup command */
#define SW1_USB_HANDSHAKE 0x02
#define SW1_USB_FASTER    0x03
#define SW1_USB_ONLY      0x04 /* stay on USB and send reports; this one gets no answer */
#define SW1_SET_REPORT    0x03
#define SW1_READ_FLASH    0x10
#define SW1_SET_LIGHTS    0x30

#define TASK_NAME    L"switch2mouse"

#define WM_TRAY  (WM_APP + 1)
#define WM_MODE  (WM_APP + 2)
#define ID_EXIT  1
#define ID_EDIT  2
#define ID_AUTOSTART 3
#define TIMER_INI 1

/* Icons in switch2mouse.rc, drawn by icon/make_icons.ps1. */
#define IDI_TRAY_MOUSE      2
#define IDI_TRAY_CONTROLLER 3
#define IDI_TRAY_OFF        4
#define TIMER_OSD 2
#define TIMER_GAME 3
#define GAME_MS     50 /* time between two looks at the front window */
#define LEAVE_LOOKS 10 /* looks in a row without the game before it counts as left */
#define KNOWN_MS  1000 /* how long an answer of known_game is used again */
#define HABIT_MS  2000 /* the toggle button does nothing this long after the mode changed by itself */
#define TIMER_ANTI_CHEAT 4
#define ANTI_CHEAT_MS 1000
#define NOTICE_MS 4000 /* how long the notice about closing for an anti-cheat stays */

static const struct { const char *name; int code; } BUTTONS[] = {
    {"A", BTN_A}, {"B", BTN_B}, {"X", BTN_X}, {"Y", BTN_Y},
    {"L", BTN_L}, {"R", BTN_R}, {"ZL", BTN_ZL}, {"ZR", BTN_ZR},
    {"PLUS", BTN_PLUS}, {"MINUS", BTN_MINUS}, {"HOME", BTN_HOME}, {"CAPTURE", BTN_CAPTURE},
    {"C", BTN_C}, {"GL", BTN_GL}, {"GR", BTN_GR}, {"LSTICK", BTN_LSTICK}, {"RSTICK", BTN_RSTICK},
    {"UP", BTN_UP}, {"DOWN", BTN_DOWN}, {"LEFT", BTN_LEFT}, {"RIGHT", BTN_RIGHT},
};
#define NBUTTONS ((int)(sizeof BUTTONS / sizeof BUTTONS[0]))

static const struct { const char *button, *action; } DEFAULT_BINDS[] = {
    {"B", "left_click"}, {"A", "right_click"}, {"R", "middle_click"},
    {"LSTICK", "ctrl+left_click"}, {"CAPTURE", "toggle"},
};

static const struct { const char *name; DWORD down, up, data; } MOUSE_ACTIONS[] = {
    {"", 0, 0, 0},
    {"left_click", MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP, 0},
    {"right_click", MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP, 0},
    {"middle_click", MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_MIDDLEUP, 0},
    {"mouse_back", MOUSEEVENTF_XDOWN, MOUSEEVENTF_XUP, XBUTTON1},
    {"mouse_forward", MOUSEEVENTF_XDOWN, MOUSEEVENTF_XUP, XBUTTON2},
};
#define NMOUSE ((int)(sizeof MOUSE_ACTIONS / sizeof MOUSE_ACTIONS[0]))

static const struct { const char *name; WORD vk; } KEYS[] = {
    {"ctrl", VK_CONTROL}, {"shift", VK_SHIFT}, {"alt", VK_MENU}, {"win", VK_LWIN},
    {"enter", VK_RETURN}, {"esc", VK_ESCAPE}, {"escape", VK_ESCAPE}, {"tab", VK_TAB},
    {"space", VK_SPACE}, {"backspace", VK_BACK}, {"delete", VK_DELETE}, {"insert", VK_INSERT},
    {"home", VK_HOME}, {"end", VK_END}, {"pageup", VK_PRIOR}, {"pagedown", VK_NEXT},
    {"up", VK_UP}, {"down", VK_DOWN}, {"left", VK_LEFT}, {"right", VK_RIGHT},
    {"printscreen", VK_SNAPSHOT}, {"menu", VK_APPS},
    {"volume_up", VK_VOLUME_UP}, {"volume_down", VK_VOLUME_DOWN}, {"mute", VK_VOLUME_MUTE},
    {"play_pause", VK_MEDIA_PLAY_PAUSE}, {"next_track", VK_MEDIA_NEXT_TRACK},
    {"prev_track", VK_MEDIA_PREV_TRACK}, {"browser_back", VK_BROWSER_BACK},
    {"browser_forward", VK_BROWSER_FORWARD}, {"browser_refresh", VK_BROWSER_REFRESH},
};
#define NKEYS ((int)(sizeof KEYS / sizeof KEYS[0]))

#define MAX_KEYS 4
typedef struct {
    int toggle;
    int mouse;
    int nkeys;
    WORD keys[MAX_KEYS];
} Action;

typedef struct {
    double speed, curve, deadzone, scroll_speed;
    int scroll_step, start_in_mouse_mode;
    int cursor_stick, scroll_stick; /* 0 = left, 1 = right, -1 = none */
    UCHAR led_mouse, led_controller;
    int toggle_sound;
    int auto_game;          /* controller mode while a game is in front */
    int close_for_anti_cheat;
    int overlay;            /* 0 = off, 1 = briefly after a toggle, 2 = always */
    double overlay_seconds;
    int overlay_pos;        /* index into OVERLAY_POSITIONS */
    int overlay_font;       /* points */
    Action bind[NBUTTONS];
} Settings;

static const char *OVERLAY_POSITIONS[] = {
    "bottom-right", "bottom-left", "top-right", "top-left", "bottom-center", "top-center",
};
#define NPOSITIONS ((int)(sizeof OVERLAY_POSITIONS / sizeof OVERLAY_POSITIONS[0]))

static const GUID SW2_WINUSB_GUID = {0x6F13725E, 0xEF0E, 0x4FD3, {0xAE, 0x5F, 0xB2, 0xDE, 0x98, 0x9E, 0xC8, 0x25}};
static const wchar_t *MATCH_SW2 = L"vid_057e&pid_2069";
static const wchar_t *MATCH_SW1 = L"vid_057e&pid_2009";

static volatile LONG g_mouse_mode = 1;
static volatile LONG g_quit = 0;
static HWND g_wnd;
static NOTIFYICONDATAW g_nid;
static HICON g_icon_mouse, g_icon_controller, g_icon_off; /* tray: green, blue, grey */
static UINT g_taskbar_created;

static wchar_t g_ini[MAX_PATH];
static FILETIME g_ini_time;
static CRITICAL_SECTION g_cfg_lock;
static Settings g_cfg_new;
static volatile LONG g_cfg_ready;
static Settings w_cfg;    /* worker thread's copy */
static Settings g_ui_cfg; /* UI thread's copy */
static volatile LONG g_connected;

/* UI thread: what auto_mode knows about the front window. */
static struct {
    DWORD game; /* process ID of the game in front, 0 = none */
    int away;   /* looks in a row without it */
    int ours;   /* controller mode was set for the game, so undo it afterwards */
} g_auto;

/* UI thread: the latest answer of known_game, and the latest program it took for a game. */
static struct {
    DWORD pid, at;
    int game;
    DWORD last;
    wchar_t last_exe[MAX_PATH];
} g_known;

static volatile LONG64 g_switched_at; /* GetTickCount64 when the mode last changed by itself */
static const wchar_t *g_closing_for;  /* name of the anti-cheat switch2mouse closes for */

static HWND g_osd;
static HFONT g_osd_font;
static int g_osd_font_pt;
static wchar_t g_osd_text[64];
static COLORREF g_osd_accent;
static void osd_refresh(int toggled);

typedef struct {
    int neutral_x, neutral_y, max_x, max_y, min_x, min_y;
} StickCal;

typedef struct {
    StickCal left, right;
} PadCal;

typedef struct {
    HANDLE file;
    WINUSB_INTERFACE_HANDLE usb;
    UCHAR in, out;
} Bulk;

/* The connected controller: model 1 = Switch 1 Pro, 2 = Switch 2 Pro. */
typedef struct {
    int model;
    HANDLE h;             /* HID interface, opened for overlapped I/O */
    USHORT inlen, outlen; /* report sizes including the ID byte */
    UCHAR counter;        /* number of the next Switch 1 command */
} Pad;

static int find_path(const GUID *g, const wchar_t *match, wchar_t *out, size_t outlen)
{
    HDEVINFO di = SetupDiGetClassDevsW(g, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA ifd;
    int ok = 0;

    if (di == INVALID_HANDLE_VALUE)
        return 0;
    ifd.cbSize = sizeof ifd;
    for (DWORD i = 0; !ok && SetupDiEnumDeviceInterfaces(di, NULL, g, i, &ifd); i++) {
        DWORD need = 0;
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *d;
        SetupDiGetDeviceInterfaceDetailW(di, &ifd, NULL, 0, &need, NULL);
        d = malloc(need);
        if (!d)
            break;
        d->cbSize = sizeof *d;
        if (SetupDiGetDeviceInterfaceDetailW(di, &ifd, d, need, NULL, NULL)) {
            wchar_t low[512];
            wcsncpy(low, d->DevicePath, 511);
            low[511] = 0;
            _wcslwr(low);
            if (wcsstr(low, match)) {
                wcsncpy(out, d->DevicePath, outlen - 1);
                out[outlen - 1] = 0;
                ok = 1;
            }
        }
        free(d);
    }
    SetupDiDestroyDeviceInfoList(di);
    return ok;
}

static void bulk_close(Bulk *b)
{
    if (b->usb)
        WinUsb_Free(b->usb);
    if (b->file && b->file != INVALID_HANDLE_VALUE)
        CloseHandle(b->file);
    memset(b, 0, sizeof *b);
}

static int bulk_open(Bulk *b)
{
    wchar_t path[512];
    USB_INTERFACE_DESCRIPTOR id;
    ULONG to_out = 1000, to_in = 100;

    memset(b, 0, sizeof *b);
    if (!find_path(&SW2_WINUSB_GUID, MATCH_SW2, path, 512))
        return 0;
    b->file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
    if (b->file == INVALID_HANDLE_VALUE) {
        b->file = NULL;
        return 0;
    }
    if (!WinUsb_Initialize(b->file, &b->usb) || !WinUsb_QueryInterfaceSettings(b->usb, 0, &id)) {
        bulk_close(b);
        return 0;
    }
    for (UCHAR i = 0; i < id.bNumEndpoints; i++) {
        WINUSB_PIPE_INFORMATION pi;
        if (WinUsb_QueryPipe(b->usb, 0, i, &pi) && pi.PipeType == UsbdPipeTypeBulk) {
            if (USB_ENDPOINT_DIRECTION_IN(pi.PipeId))
                b->in = pi.PipeId;
            else
                b->out = pi.PipeId;
        }
    }
    if (!b->in || !b->out) {
        bulk_close(b);
        return 0;
    }
    WinUsb_SetPipePolicy(b->usb, b->out, PIPE_TRANSFER_TIMEOUT, sizeof to_out, &to_out);
    WinUsb_SetPipePolicy(b->usb, b->in, PIPE_TRANSFER_TIMEOUT, sizeof to_in, &to_in);
    return 1;
}

static int bulk_send(Bulk *b, const UCHAR *data, ULONG len)
{
    ULONG done = 0;
    return WinUsb_WritePipe(b->usb, b->out, (PUCHAR)data, len, &done, NULL) ? (int)done : -1;
}

static int bulk_recv(Bulk *b, UCHAR *data, ULONG len)
{
    ULONG total = 0;
    while (len > 0) {
        ULONG want = len > 64 ? 64 : len, got = 0;
        if (!WinUsb_ReadPipe(b->usb, b->in, data, want, &got, NULL))
            return total ? (int)total : -1;
        total += got;
        len -= got;
        data += got;
        if (got < want)
            break;
    }
    return (int)total;
}

static int command(Bulk *b, const UCHAR *data, ULONG len)
{
    UCHAR reply[0x40];
    if (bulk_send(b, data, len) < 0)
        return 0;
    bulk_recv(b, reply, sizeof reply);
    return 1;
}

static int read_flash(Bulk *b, ULONG addr, UCHAR out[0x40])
{
    UCHAR cmd[16] = {0x02, 0x91, 0x00, 0x01, 0x00, 0x08, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
    UCHAR buf[0x50] = {0};
    cmd[12] = (UCHAR)addr;
    cmd[13] = (UCHAR)(addr >> 8);
    cmd[14] = (UCHAR)(addr >> 16);
    cmd[15] = (UCHAR)(addr >> 24);
    if (bulk_send(b, cmd, sizeof cmd) < 0 || bulk_recv(b, buf, sizeof buf) < (int)sizeof buf)
        return 0;
    memcpy(out, buf + 0x10, 0x40);
    return 1;
}

static void parse_cal(StickCal *c, const UCHAR *d)
{
    c->neutral_x = d[0] | ((d[1] & 0x0F) << 8);
    c->neutral_y = (d[1] >> 4) | (d[2] << 4);
    c->max_x = d[3] | ((d[4] & 0x0F) << 8);
    c->max_y = (d[4] >> 4) | (d[5] << 4);
    c->min_x = d[6] | ((d[7] & 0x0F) << 8);
    c->min_y = (d[7] >> 4) | (d[8] << 4);
}

static int set_led(UCHAR pattern)
{
    UCHAR led[16] = {0x09, 0x91, 0x00, 0x07, 0x00, 0x08, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0, 0};
    Bulk b;
    int ok;
    if (!bulk_open(&b))
        return 0;
    led[8] = pattern;
    ok = command(&b, led, sizeof led);
    bulk_close(&b);
    return ok;
}

static int controller_init(PadCal *cal)
{
    static const UCHAR s0[] = {0x07, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};
    static const UCHAR s1[] = {0x0c, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00};
    static const UCHAR s2[] = {0x11, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};
    static const UCHAR s3[] = {0x0a, 0x91, 0x00, 0x08, 0x00, 0x14, 0x00, 0x00,
                               0x01, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                               0xff, 0x35, 0x00, 0x46, 0x00, 0x00, 0x00, 0x00,
                               0x00, 0x00, 0x00, 0x00};
    static const UCHAR s4[] = {0x0c, 0x91, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x27, 0x00, 0x00, 0x00};
    static const UCHAR s5[] = {0x01, 0x91, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x00};
    static const UCHAR s6[] = {0x01, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00};
    static const UCHAR s7[] = {0x08, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
    static const UCHAR fmt[] = {0x03, 0x91, 0x00, 0x0a, 0x00, 0x04, 0x00, 0x00, REPORT_PRO, 0x00, 0x00, 0x00};
    static const UCHAR start[] = {0x03, 0x91, 0x00, 0x0d, 0x00, 0x08, 0x00, 0x00,
                                  0x01, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    const UCHAR *seq[] = {s0, s1, s2, s3, s4, s5, s6, s7, fmt, start};
    const ULONG len[] = {sizeof s0, sizeof s1, sizeof s2, sizeof s3, sizeof s4,
                         sizeof s5, sizeof s6, sizeof s7, sizeof fmt, sizeof start};
    UCHAR block[0x40];
    Bulk b;

    if (!bulk_open(&b))
        return 0;
    if (read_flash(&b, 0x13080, block))
        parse_cal(&cal->left, block + 0x28);
    if (read_flash(&b, 0x130C0, block))
        parse_cal(&cal->right, block + 0x28);
    if (read_flash(&b, 0x1FC040, block) && block[0] == 0xb2 && block[1] == 0xa1)
        parse_cal(&cal->left, block + 2);
    if (read_flash(&b, 0x1FC080, block) && block[0] == 0xb2 && block[1] == 0xa1)
        parse_cal(&cal->right, block + 2);
    for (int i = 0; i < 10; i++) {
        if (!command(&b, seq[i], len[i])) {
            bulk_close(&b);
            return 0;
        }
    }
    bulk_close(&b);
    return 1;
}

/* One HID read or write. Returns the bytes transferred, 0 on timeout, -1 on error. */
static int hid_io(const Pad *p, int write, UCHAR *buf, DWORD len, DWORD ms)
{
    OVERLAPPED ov;
    DWORD done = 0;
    int r = -1;

    memset(&ov, 0, sizeof ov);
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent)
        return -1;
    if ((write ? WriteFile(p->h, buf, len, NULL, &ov) : ReadFile(p->h, buf, len, NULL, &ov)) ||
        GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ov.hEvent, ms) != WAIT_OBJECT_0)
            CancelIoEx(p->h, &ov);
        if (GetOverlappedResult(p->h, &ov, &done, TRUE))
            r = (int)done;
        else if (GetLastError() == ERROR_OPERATION_ABORTED)
            r = 0;
    }
    CloseHandle(ov.hEvent);
    return r;
}

/* Command packet: ID, counter, 8 bytes that keep the rumble motors still, command, arguments. */
static void switch1_command(UCHAR *out, size_t len, UCHAR counter, UCHAR cmd, const UCHAR *arg, size_t arglen)
{
    static const UCHAR still[8] = {0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40};
    memset(out, 0, len);
    out[0] = 0x01;
    out[1] = counter & 0x0F;
    memcpy(out + 2, still, sizeof still);
    out[10] = cmd;
    memcpy(out + 11, arg, arglen);
}

/* A memory read is answered with its address (4 bytes) and size (1 byte), then the data from byte 20 on. */
static int switch1_is_reply(const UCHAR *in, int got, UCHAR cmd, const UCHAR *arg)
{
    if (got < 20 || in[0] != REPORT_SW1_REPLY || !(in[13] & 0x80) || in[14] != cmd)
        return 0;
    return cmd != SW1_READ_FLASH || (!memcmp(in + 15, arg, 5) && got >= 20 + arg[4]);
}

#define SW1_MAX_REPORT 256
#define SW1_TRIES      3
#define SW1_REPLY_MS   100

static int switch1_ask(Pad *p, UCHAR cmd, const UCHAR *arg, size_t arglen, UCHAR in[SW1_MAX_REPORT])
{
    UCHAR out[SW1_MAX_REPORT];
    for (int i = 0; i < SW1_TRIES; i++) {
        DWORD start;
        switch1_command(out, p->outlen, p->counter++, cmd, arg, arglen);
        if (hid_io(p, 1, out, p->outlen, 200) <= 0)
            continue;
        start = GetTickCount();
        do {
            int got = hid_io(p, 0, in, p->inlen, SW1_REPLY_MS);
            if (got < 0)
                return 0;
            if (switch1_is_reply(in, got, cmd, arg))
                return 1;
        } while (GetTickCount() - start < SW1_REPLY_MS);
    }
    return 0;
}

static int switch1_usb(Pad *p, UCHAR cmd, int wait_reply)
{
    UCHAR out[SW1_MAX_REPORT], in[SW1_MAX_REPORT];
    for (int i = 0; i < SW1_TRIES; i++) {
        DWORD start;
        memset(out, 0, sizeof out);
        out[0] = 0x80;
        out[1] = cmd;
        if (hid_io(p, 1, out, p->outlen, 200) <= 0)
            continue;
        if (!wait_reply)
            return 1;
        start = GetTickCount();
        do {
            int got = hid_io(p, 0, in, p->inlen, SW1_REPLY_MS);
            if (got < 0)
                return 0;
            if (got >= 2 && in[0] == REPORT_SW1_USB && in[1] == cmd)
                return 1;
        } while (GetTickCount() - start < SW1_REPLY_MS);
    }
    return 0;
}

static int switch1_read_flash(Pad *p, ULONG addr, UCHAR *out, UCHAR len)
{
    UCHAR arg[5] = {(UCHAR)addr, (UCHAR)(addr >> 8), (UCHAR)(addr >> 16), (UCHAR)(addr >> 24), len};
    UCHAR in[SW1_MAX_REPORT];
    if (!switch1_ask(p, SW1_READ_FLASH, arg, sizeof arg, in))
        return 0;
    memcpy(out, in + 20, len);
    return 1;
}

/* Unset memory reads as 0xFFF; SDL then uses 2048 for the center and 70 percent of the center for the travel. */
static void switch1_fill_cal(StickCal *c)
{
    if (c->neutral_x == 0xFFF)
        c->neutral_x = 2048;
    if (c->neutral_y == 0xFFF)
        c->neutral_y = 2048;
    if (c->max_x == 0xFFF)
        c->max_x = c->neutral_x * 7 / 10;
    if (c->max_y == 0xFFF)
        c->max_y = c->neutral_y * 7 / 10;
    if (c->min_x == 0xFFF)
        c->min_x = c->neutral_x * 7 / 10;
    if (c->min_y == 0xFFF)
        c->min_y = c->neutral_y * 7 / 10;
}

/* factory: 9 bytes left, 9 bytes right. user: the same, each after the mark B2 A1 if it was ever set.
   Either may be NULL. Left is stored as max, center, min; right as center, min, max. */
static void switch1_parse_cal(PadCal *cal, const UCHAR *factory, const UCHAR *user)
{
    UCHAR l[9], r[9], d[9];

    memset(l, 0xFF, sizeof l);
    memset(r, 0xFF, sizeof r);
    if (factory) {
        memcpy(l, factory, 9);
        memcpy(r, factory + 9, 9);
    }
    if (user && user[0] == 0xB2 && user[1] == 0xA1)
        memcpy(l, user + 2, 9);
    if (user && user[11] == 0xB2 && user[12] == 0xA1)
        memcpy(r, user + 13, 9);
    /* parse_cal wants center, max, min */
    memcpy(d, l + 3, 3);
    memcpy(d + 3, l, 3);
    memcpy(d + 6, l + 6, 3);
    parse_cal(&cal->left, d);
    memcpy(d, r, 3);
    memcpy(d + 3, r + 6, 3);
    memcpy(d + 6, r + 3, 3);
    parse_cal(&cal->right, d);
    switch1_fill_cal(&cal->left);
    switch1_fill_cal(&cal->right);
}

static int switch1_init(Pad *p, PadCal *cal)
{
    static const UCHAR full = REPORT_SW1_FULL;
    UCHAR factory[18], user[22], in[SW1_MAX_REPORT];
    int have_factory, have_user;

    if (p->inlen > SW1_MAX_REPORT || p->outlen > SW1_MAX_REPORT || p->outlen < 16)
        return 0;
    if (!switch1_usb(p, SW1_USB_HANDSHAKE, 1))
        return 0;
    switch1_usb(p, SW1_USB_FASTER, 1);
    switch1_usb(p, SW1_USB_HANDSHAKE, 1);
    switch1_usb(p, SW1_USB_ONLY, 0);
    have_user = switch1_read_flash(p, 0x8010, user, sizeof user);
    have_factory = switch1_read_flash(p, 0x603D, factory, sizeof factory);
    switch1_parse_cal(cal, have_factory ? factory : NULL, have_user ? user : NULL);
    switch1_ask(p, SW1_SET_REPORT, &full, 1, in);
    return switch1_usb(p, SW1_USB_ONLY, 0);
}

/* Player lights: the four lowest bits of pattern, on both controllers. */
static int pad_led(Pad *p, UCHAR pattern)
{
    UCHAR out[SW1_MAX_REPORT];
    if (p->model == 2)
        return set_led(pattern);
    if (p->outlen > sizeof out || p->outlen < 16)
        return 0;
    switch1_command(out, p->outlen, p->counter++, SW1_SET_LIGHTS, &pattern, 1);
    return hid_io(p, 1, out, p->outlen, 200) > 0;
}

static double axis(int raw, int neutral, int span_pos, int span_neg)
{
    double v = raw - neutral;
    v /= v < 0 ? (span_neg > 0 ? span_neg : 1600) : (span_pos > 0 ? span_pos : 1600);
    return v < -1 ? -1 : v > 1 ? 1 : v;
}

static double stick(const UCHAR *p, const StickCal *c, double *x, double *y)
{
    *x = axis(p[0] | ((p[1] & 0x0F) << 8), c->neutral_x, c->max_x, c->min_x);
    *y = axis((p[1] >> 4) | (p[2] << 4), c->neutral_y, c->max_y, c->min_y);
    return sqrt(*x * *x + *y * *y);
}

static double shape(double mag, const Settings *c)
{
    if (mag > 1)
        mag = 1;
    return pow((mag - c->deadzone) / (1 - c->deadzone), c->curve);
}

static WORD key_from_name(const char *t)
{
    size_t n = strlen(t);
    if (n == 1 && t[0] >= 'a' && t[0] <= 'z')
        return (WORD)('A' + (t[0] - 'a'));
    if (n == 1 && t[0] >= '0' && t[0] <= '9')
        return (WORD)t[0];
    if ((n == 2 || n == 3) && t[0] == 'f' && t[1] >= '1' && t[1] <= '9') {
        int f = atoi(t + 1);
        if (f >= 1 && f <= 24 && (n == 2 || (t[2] >= '0' && t[2] <= '9')))
            return (WORD)(VK_F1 + f - 1);
    }
    for (int i = 0; i < NKEYS; i++)
        if (!strcmp(t, KEYS[i].name))
            return KEYS[i].vk;
    return 0;
}

static int parse_action(const char *text, Action *a)
{
    char buf[128], *p = buf;

    memset(a, 0, sizeof *a);
    snprintf(buf, sizeof buf, "%s", text);
    _strlwr(buf);
    while (*p == ' ' || *p == '\t')
        p++;
    if (!*p)
        return 1;
    for (;;) {
        char *end = strchr(p, '+'), *e;
        WORD vk;
        int i, found = 0;
        if (end)
            *end = 0;
        while (*p == ' ' || *p == '\t')
            p++;
        e = p + strlen(p);
        while (e > p && (e[-1] == ' ' || e[-1] == '\t'))
            *--e = 0;
        if (!*p)
            return 0;
        if (!strcmp(p, "toggle")) {
            a->toggle = 1;
            found = 1;
        }
        for (i = 1; !found && i < NMOUSE; i++) {
            if (!strcmp(p, MOUSE_ACTIONS[i].name)) {
                if (a->mouse)
                    return 0;
                a->mouse = i;
                found = 1;
            }
        }
        if (!found) {
            vk = key_from_name(p);
            if (!vk || a->nkeys >= MAX_KEYS)
                return 0;
            a->keys[a->nkeys++] = vk;
        }
        if (!end)
            break;
        p = end + 1;
    }
    return !(a->toggle && (a->mouse || a->nkeys));
}

static int button_index(const char *name)
{
    for (int i = 0; i < NBUTTONS; i++)
        if (!_stricmp(name, BUTTONS[i].name))
            return i;
    return -1;
}

static void settings_defaults(Settings *s)
{
    memset(s, 0, sizeof *s);
    s->speed = DEF_SPEED;
    s->curve = DEF_CURVE;
    s->deadzone = DEF_DEADZONE;
    s->scroll_speed = DEF_SCROLL_SPEED;
    s->scroll_step = DEF_SCROLL_STEP;
    s->start_in_mouse_mode = 1;
    s->cursor_stick = 0;
    s->scroll_stick = 1;
    s->led_mouse = DEF_LED_MOUSE;
    s->led_controller = DEF_LED_CONTROLLER;
    s->toggle_sound = 1;
    s->auto_game = 1;
    s->close_for_anti_cheat = 1;
    s->overlay = 1;
    s->overlay_seconds = 2.0;
    s->overlay_pos = 0;
    s->overlay_font = 12;
    for (size_t i = 0; i < sizeof DEFAULT_BINDS / sizeof DEFAULT_BINDS[0]; i++)
        parse_action(DEFAULT_BINDS[i].action, &s->bind[button_index(DEFAULT_BINDS[i].button)]);
}

static const char *read_number(const char *val, double lo, double hi, double *out)
{
    char *end;
    double v = strtod(val, &end);
    if (end == val || *end)
        return "not a number";
    if (v < lo || v > hi)
        return "number out of range";
    *out = v;
    return NULL;
}

static const char *read_stick(const char *val, int *out)
{
    if (!_stricmp(val, "left"))
        *out = 0;
    else if (!_stricmp(val, "right"))
        *out = 1;
    else if (!_stricmp(val, "none"))
        *out = -1;
    else
        return "use left, right or none";
    return NULL;
}

static const char *apply_setting(Settings *s, const char *sec, const char *key, const char *val)
{
    double v;
    const char *e;

    if (!_stricmp(sec, "mouse")) {
        if (!_stricmp(key, "cursor_speed"))
            return read_number(val, 1, 20000, &s->speed);
        if (!_stricmp(key, "curve"))
            return read_number(val, 0.2, 5, &s->curve);
        if (!_stricmp(key, "deadzone"))
            return read_number(val, 0, 0.9, &s->deadzone);
        if (!_stricmp(key, "scroll_speed"))
            return read_number(val, 0, 20000, &s->scroll_speed);
        if (!_stricmp(key, "scroll_step")) {
            if (!(e = read_number(val, 1, 120, &v)))
                s->scroll_step = (int)v;
            return e;
        }
        if (!_stricmp(key, "start_in_mouse_mode")) {
            if (!(e = read_number(val, 0, 1, &v)))
                s->start_in_mouse_mode = v != 0;
            return e;
        }
        return "unknown setting";
    }
    if (!_stricmp(sec, "sticks")) {
        if (!_stricmp(key, "cursor"))
            return read_stick(val, &s->cursor_stick);
        if (!_stricmp(key, "scroll"))
            return read_stick(val, &s->scroll_stick);
        return "unknown setting";
    }
    if (!_stricmp(sec, "lights")) {
        char *end;
        long n = strtol(val, &end, 0);
        if (end == val || *end || n < 0 || n > 15)
            return "use a value from 0x0 to 0xf";
        if (!_stricmp(key, "mouse_mode"))
            s->led_mouse = (UCHAR)n;
        else if (!_stricmp(key, "controller_mode"))
            s->led_controller = (UCHAR)n;
        else
            return "unknown setting";
        return NULL;
    }
    if (!_stricmp(sec, "overlay")) {
        if (!_stricmp(key, "show")) {
            if (!_stricmp(val, "off"))
                s->overlay = 0;
            else if (!_stricmp(val, "toggle"))
                s->overlay = 1;
            else if (!_stricmp(val, "always"))
                s->overlay = 2;
            else
                return "use off, toggle or always";
            return NULL;
        }
        if (!_stricmp(key, "seconds"))
            return read_number(val, 0.5, 30, &s->overlay_seconds);
        if (!_stricmp(key, "position")) {
            for (int i = 0; i < NPOSITIONS; i++) {
                if (!_stricmp(val, OVERLAY_POSITIONS[i])) {
                    s->overlay_pos = i;
                    return NULL;
                }
            }
            return "use bottom-right, bottom-left, top-right, top-left, bottom-center or top-center";
        }
        if (!_stricmp(key, "font_size")) {
            if (!(e = read_number(val, 8, 48, &v)))
                s->overlay_font = (int)v;
            return e;
        }
        return "unknown setting";
    }
    if (!_stricmp(sec, "sound")) {
        if (!_stricmp(key, "toggle")) {
            if (!(e = read_number(val, 0, 1, &v)))
                s->toggle_sound = v != 0;
            return e;
        }
        return "unknown setting";
    }
    if (!_stricmp(sec, "games")) {
        if (!_stricmp(key, "auto_controller_mode")) {
            if (!(e = read_number(val, 0, 1, &v)))
                s->auto_game = v != 0;
            return e;
        }
        if (!_stricmp(key, "close_for_anti_cheat")) {
            if (!(e = read_number(val, 0, 1, &v)))
                s->close_for_anti_cheat = v != 0;
            return e;
        }
        return "unknown setting";
    }
    if (!_stricmp(sec, "buttons")) {
        int i = button_index(key);
        if (i < 0)
            return "unknown button name";
        return parse_action(val, &s->bind[i]) ? NULL : "unknown action";
    }
    return "unknown section";
}

static char *read_text_file(const wchar_t *path)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size;
    DWORD got = 0;
    char *buf;

    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    if (!GetFileSizeEx(f, &size) || size.QuadPart > 65536) {
        CloseHandle(f);
        return NULL;
    }
    buf = malloc((size_t)size.QuadPart + 2);
    if (!buf || !ReadFile(f, buf, (DWORD)size.QuadPart, &got, NULL)) {
        CloseHandle(f);
        free(buf);
        return NULL;
    }
    CloseHandle(f);
    buf[got] = 0;
    buf[got + 1] = 0;
    if (got >= 2 && (UCHAR)buf[0] == 0xFF && (UCHAR)buf[1] == 0xFE) {
        int wn = (int)(got - 2) / 2;
        int n = WideCharToMultiByte(CP_UTF8, 0, (wchar_t *)(buf + 2), wn, NULL, 0, NULL, NULL);
        char *u = malloc((size_t)n + 1);
        if (u) {
            WideCharToMultiByte(CP_UTF8, 0, (wchar_t *)(buf + 2), wn, u, n, NULL, NULL);
            u[n] = 0;
        }
        free(buf);
        return u;
    }
    if (got >= 3 && (UCHAR)buf[0] == 0xEF && (UCHAR)buf[1] == 0xBB && (UCHAR)buf[2] == 0xBF)
        memmove(buf, buf + 3, got - 2);
    return buf;
}

static void trim(char **s)
{
    char *e;
    while (**s == ' ' || **s == '\t')
        (*s)++;
    e = *s + strlen(*s);
    while (e > *s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'))
        *--e = 0;
}

/* Loads switch2mouse.ini over the defaults. Returns problems as text in err (empty if none). */
static void settings_load(Settings *s, char *err, size_t errlen)
{
    char *text, *line, *next, section[32] = "";
    int lineno = 0, cleared = 0;
    size_t used = 0;

    settings_defaults(s);
    err[0] = 0;
    text = read_text_file(g_ini);
    if (!text)
        return;
    for (line = text; line; line = next) {
        char *eq, *key, *val, *semi;
        const char *why = NULL;

        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        lineno++;
        trim(&line);
        if (!*line || *line == ';' || *line == '#')
            continue;
        if (*line == '[') {
            char *end = strchr(line, ']');
            if (end) {
                *end = 0;
                snprintf(section, sizeof section, "%s", line + 1);
                if (!_stricmp(section, "buttons") && !cleared) {
                    memset(s->bind, 0, sizeof s->bind);
                    cleared = 1;
                }
                continue;
            }
            why = "missing ]";
        } else if (!(eq = strchr(line, '='))) {
            why = "expected name = value";
        } else {
            *eq = 0;
            key = line;
            val = eq + 1;
            semi = strchr(val, ';');
            if (semi)
                *semi = 0;
            trim(&key);
            trim(&val);
            why = apply_setting(s, section, key, val);
        }
        if (why && used + 1 < errlen) {
            int n = snprintf(err + used, errlen - used, "line %d: %s\n", lineno, why);
            if (n > 0)
                used += (size_t)n < errlen - used ? (size_t)n : errlen - used - 1;
        }
    }
    free(text);
}

static int ini_changed(void)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    FILETIME t = {0, 0};
    if (GetFileAttributesExW(g_ini, GetFileExInfoStandard, &a))
        t = a.ftLastWriteTime;
    if (CompareFileTime(&t, &g_ini_time) == 0)
        return 0;
    g_ini_time = t;
    return 1;
}

/* UI thread: load the file and hand the result to the worker. */
static void settings_reload(int show_errors, int only_if_changed)
{
    static int busy;
    static Settings s;
    char err[1024];

    if (busy || (only_if_changed && !ini_changed()))
        return;
    busy = 1;
    settings_load(&s, err, sizeof err);
    EnterCriticalSection(&g_cfg_lock);
    g_cfg_new = s;
    g_cfg_ready = 1;
    LeaveCriticalSection(&g_cfg_lock);
    g_ui_cfg = s;
    osd_refresh(0);
    if (show_errors && err[0]) {
        char msg[1200];
        snprintf(msg, sizeof msg, "switch2mouse.ini has problems; those lines were ignored:\n\n%s", err);
        MessageBoxA(g_wnd, msg, "switch2mouse", MB_ICONWARNING);
    }
    busy = 0;
}

/* Worker thread: pick up new settings if the UI thread loaded some. */
static int settings_take(void)
{
    if (!g_cfg_ready)
        return 0;
    EnterCriticalSection(&g_cfg_lock);
    w_cfg = g_cfg_new;
    g_cfg_ready = 0;
    LeaveCriticalSection(&g_cfg_lock);
    return 1;
}

static void send_move(int dx, int dy)
{
    INPUT in;
    memset(&in, 0, sizeof in);
    in.type = INPUT_MOUSE;
    in.mi.dx = dx;
    in.mi.dy = dy;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &in, sizeof in);
}

static void send_wheel(DWORD flag, int delta)
{
    INPUT in;
    memset(&in, 0, sizeof in);
    in.type = INPUT_MOUSE;
    in.mi.mouseData = (DWORD)delta;
    in.mi.dwFlags = flag;
    SendInput(1, &in, sizeof in);
}

static void send_key(WORD vk, int up)
{
    INPUT in;
    int ext = vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END ||
              vk == VK_PRIOR || vk == VK_NEXT || vk == VK_UP || vk == VK_DOWN ||
              vk == VK_LEFT || vk == VK_RIGHT || vk == VK_LWIN || vk == VK_APPS ||
              vk == VK_SNAPSHOT || (vk >= VK_BROWSER_BACK && vk <= VK_LAUNCH_APP2);
    memset(&in, 0, sizeof in);
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    in.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (ext ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &in, sizeof in);
}

static void send_mouse_action(int m, int up)
{
    INPUT in;
    memset(&in, 0, sizeof in);
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = up ? MOUSE_ACTIONS[m].up : MOUSE_ACTIONS[m].down;
    in.mi.mouseData = MOUSE_ACTIONS[m].data;
    SendInput(1, &in, sizeof in);
}

static void action_down(const Action *a)
{
    for (int i = 0; i < a->nkeys; i++)
        send_key(a->keys[i], 0);
    if (a->mouse)
        send_mouse_action(a->mouse, 0);
}

static void action_up(const Action *a)
{
    if (a->mouse)
        send_mouse_action(a->mouse, 1);
    for (int i = a->nkeys - 1; i >= 0; i--)
        send_key(a->keys[i], 1);
}

typedef struct {
    int down[NBUTTONS], held[NBUTTONS];
    Action held_action[NBUTTONS];
    double frac_x, frac_y, wheel_x, wheel_y;
    LARGE_INTEGER last;
    int moving; /* a stick is moving the cursor or scrolling */
} PadState;

static void release_all(PadState *s)
{
    for (int i = 0; i < NBUTTONS; i++) {
        if (s->held[i])
            action_up(&s->held_action[i]);
        s->held[i] = 0;
    }
}

static int pressed(const UCHAR *d, int btn)
{
    return (d[btn >> 8] & (btn & 0xFF)) != 0;
}

/* Unified (0x05) report byte/bit for each button, per SDL's HandleSwitchProUnifiedState. */
static const struct { int btn; UCHAR byte, bit; } UNIFIED_BUTTONS[] = {
    {BTN_Y, 5, 0x01}, {BTN_X, 5, 0x02}, {BTN_B, 5, 0x04}, {BTN_A, 5, 0x08},
    {BTN_R, 5, 0x40}, {BTN_ZR, 5, 0x80},
    {BTN_MINUS, 6, 0x01}, {BTN_PLUS, 6, 0x02}, {BTN_RSTICK, 6, 0x04}, {BTN_LSTICK, 6, 0x08},
    {BTN_HOME, 6, 0x10}, {BTN_CAPTURE, 6, 0x20}, {BTN_C, 6, 0x40},
    {BTN_DOWN, 7, 0x01}, {BTN_UP, 7, 0x02}, {BTN_RIGHT, 7, 0x04}, {BTN_LEFT, 7, 0x08},
    {BTN_L, 7, 0x40}, {BTN_ZL, 7, 0x80},
    {BTN_GR, 8, 0x01}, {BTN_GL, 8, 0x02},
};

/* Rewrites a unified (0x05) report into the 0x09 layout the rest of switch2mouse reads. */
static void unified_to_pro(const UCHAR *u, UCHAR *p)
{
    memset(p, 0, 12);
    p[0] = REPORT_PRO;
    for (size_t i = 0; i < sizeof UNIFIED_BUTTONS / sizeof UNIFIED_BUTTONS[0]; i++)
        if (u[UNIFIED_BUTTONS[i].byte] & UNIFIED_BUTTONS[i].bit)
            p[UNIFIED_BUTTONS[i].btn >> 8] |= (UCHAR)(UNIFIED_BUTTONS[i].btn & 0xFF);
    memcpy(p + 6, u + 11, 6);
}

/* Rewrites a Switch 1 full (0x30) report into the 0x09 layout. Its buttons are the same bits as in the
   unified report, two bytes earlier; C, GL and GR do not exist, and the bits in their place mean other things. */
static void switch1_to_pro(const UCHAR *r, UCHAR *p)
{
    memset(p, 0, 12);
    p[0] = REPORT_PRO;
    for (size_t i = 0; i < sizeof UNIFIED_BUTTONS / sizeof UNIFIED_BUTTONS[0]; i++) {
        int btn = UNIFIED_BUTTONS[i].btn;
        if (btn != BTN_C && btn != BTN_GL && btn != BTN_GR && (r[UNIFIED_BUTTONS[i].byte - 2] & UNIFIED_BUTTONS[i].bit))
            p[btn >> 8] |= (UCHAR)(btn & 0xFF);
    }
    memcpy(p + 6, r + 6, 6);
}

/* Stick 0 = left (report bytes 6-8), 1 = right (bytes 9-11). */
static double read_stick_pos(const UCHAR *d, const PadCal *cal, int which, double *x, double *y)
{
    return which ? stick(d + 9, &cal->right, x, y) : stick(d + 6, &cal->left, x, y);
}

static int stick_click_held(const UCHAR *d, const Settings *c, int which)
{
    int i = button_index(which ? "RSTICK" : "LSTICK");
    const Action *a = &c->bind[i];
    return (a->mouse || a->nkeys) && pressed(d, BUTTONS[i].code);
}

/* Moves the cursor and scrolls by the time passed since the last call, with the sticks as in report d. */
static void move_pointer(PadState *s, const UCHAR *d, const PadCal *cal, double freq)
{
    const Settings *c = &w_cfg;
    LARGE_INTEGER now;
    double dt, x, y, mag;

    QueryPerformanceCounter(&now);
    dt = s->last.QuadPart ? (now.QuadPart - s->last.QuadPart) / freq : 0;
    s->last = now;
    if (dt > 0.05)
        dt = 0.05;

    s->moving = 0;
    if (!g_mouse_mode)
        return;

    if (c->cursor_stick >= 0 && !stick_click_held(d, c, c->cursor_stick)) {
        mag = read_stick_pos(d, cal, c->cursor_stick, &x, &y);
        if (mag > c->deadzone) {
            double k = c->speed * shape(mag, c) * dt / mag;
            int ix, iy;
            s->moving = 1;
            s->frac_x += x * k;
            s->frac_y -= y * k;
            ix = (int)s->frac_x;
            iy = (int)s->frac_y;
            s->frac_x -= ix;
            s->frac_y -= iy;
            if (ix || iy)
                send_move(ix, iy);
        } else {
            s->frac_x = s->frac_y = 0;
        }
    }

    if (c->scroll_stick >= 0 && !stick_click_held(d, c, c->scroll_stick)) {
        mag = read_stick_pos(d, cal, c->scroll_stick, &x, &y);
        if (mag > c->deadzone) {
            double k = c->scroll_speed * shape(mag, c) * dt / mag;
            s->moving = 1;
            s->wheel_x += x * k;
            s->wheel_y += y * k;
        } else {
            s->wheel_x = s->wheel_y = 0;
        }
        if (fabs(s->wheel_y) >= c->scroll_step) {
            int n = (int)s->wheel_y;
            send_wheel(MOUSEEVENTF_WHEEL, n);
            s->wheel_y -= n;
        }
        if (fabs(s->wheel_x) >= c->scroll_step) {
            int n = (int)s->wheel_x;
            send_wheel(MOUSEEVENTF_HWHEEL, n);
            s->wheel_x -= n;
        }
    }
}

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#define TICK_MS  4  /* time between two steps of the cursor, as with the Switch 2 controller's reports */
#define STALE_MS 50 /* stop gliding when no report has come for this long */

/* A timer that keeps to a few milliseconds without speeding up the clock of the whole PC. */
static HANDLE tick_timer(void)
{
    return CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
}

/* Waits up to 200 ms for a report; returns 1 when it is there. With a timer, and a stick held as in the last
   report, the cursor and the scrolling keep going in small steps meanwhile. */
static int wait_report(HANDLE ready, HANDLE timer, PadState *s, const UCHAR *last, const PadCal *cal,
                       double freq, DWORD last_report)
{
    HANDLE h[2] = {ready, timer};
    LARGE_INTEGER due;

    due.QuadPart = -10000LL * TICK_MS;
    while (timer && s->moving && GetTickCount() - last_report < STALE_MS &&
           SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
        if (WaitForMultipleObjects(2, h, FALSE, 200) != WAIT_OBJECT_0 + 1)
            break;
        move_pointer(s, last, cal, freq);
    }
    return WaitForSingleObject(ready, 200) == WAIT_OBJECT_0;
}

/* The toggle button right after the mode changed by itself is most likely a habit, and would undo the change. */
static int toggle_allowed(void)
{
    return GetTickCount64() - (ULONGLONG)g_switched_at >= HABIT_MS;
}

static void handle_report(PadState *s, const UCHAR *d, const PadCal *cal, double freq)
{
    const Settings *c = &w_cfg;

    for (int i = 0; i < NBUTTONS; i++) {
        int down = pressed(d, BUTTONS[i].code);
        const Action *a = &c->bind[i];
        if (down && !s->down[i]) {
            if (a->toggle) {
                LONG mode = g_mouse_mode; /* read first: a change by itself after this makes the exchange fail */
                if (toggle_allowed())
                    InterlockedCompareExchange(&g_mouse_mode, !mode, mode);
            } else if (g_mouse_mode && (a->mouse || a->nkeys)) {
                action_down(a);
                s->held_action[i] = *a;
                s->held[i] = 1;
            }
        } else if (!down && s->down[i] && s->held[i]) {
            action_up(&s->held_action[i]);
            s->held[i] = 0;
        }
        s->down[i] = down;
    }
    move_pointer(s, d, cal, freq);
}

/* Two 50 ms notes as an in-memory WAV: rising for mouse mode, falling for controller mode. */
static BYTE *g_sound[2];

static void put16(BYTE *p, unsigned v) { p[0] = (BYTE)v; p[1] = (BYTE)(v >> 8); }
static void put32(BYTE *p, unsigned v) { put16(p, v & 0xFFFF); put16(p + 2, v >> 16); }

static BYTE *make_chirp(double f1, double f2)
{
    const int rate = 22050, half = rate / 20, n = 2 * half, ramp = rate / 400;
    unsigned data = (unsigned)n * 2;
    BYTE *w = malloc(44 + data);
    short *smp;

    if (!w)
        return NULL;
    memcpy(w, "RIFF", 4);
    put32(w + 4, 36 + data);
    memcpy(w + 8, "WAVEfmt ", 8);
    put32(w + 16, 16);
    put16(w + 20, 1);
    put16(w + 22, 1);
    put32(w + 24, (unsigned)rate);
    put32(w + 28, (unsigned)rate * 2);
    put16(w + 32, 2);
    put16(w + 34, 16);
    memcpy(w + 36, "data", 4);
    put32(w + 40, data);
    smp = (short *)(w + 44);
    for (int i = 0; i < n; i++) {
        int k = i % half;
        double env = k < ramp ? (double)k / ramp : k > half - ramp ? (double)(half - k) / ramp : 1.0;
        double f = i < half ? f1 : f2;
        smp[i] = (short)(sin(2 * 3.14159265358979 * f * i / rate) * env * 0.25 * 32767);
    }
    return w;
}

static void play_mode_sound(LONG mode)
{
    if (g_sound[mode ? 1 : 0])
        PlaySoundW((LPCWSTR)g_sound[mode ? 1 : 0], NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

static LONG w_sounded_mode = -1; /* last mode a sound was played for; -1 = none yet */

static void read_reports(Pad *p, const PadCal *cal)
{
    HANDLE h = p->h;
    USHORT inlen = p->inlen;
    UCHAR *buf = calloc(1, inlen < 64 ? 64 : inlen);
    UCHAR last[12] = {0}; /* the Switch 1 controller's latest report, in the 0x09 layout */
    HANDLE timer = p->model == 1 ? tick_timer() : NULL; /* the Switch 2 one reports often enough by itself */
    OVERLAPPED ov;
    PadState s;
    LARGE_INTEGER f;
    LONG shown_mode = -1;
    DWORD last_report = GetTickCount();
    int led_ok = 1;
    DWORD led_try = 0;

    if (!buf) {
        if (timer)
            CloseHandle(timer);
        return;
    }
    memset(&ov, 0, sizeof ov);
    memset(&s, 0, sizeof s);
    QueryPerformanceFrequency(&f);
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    while (!g_quit) {
        DWORD got = 0;
        LONG mode;

        if (settings_take())
            shown_mode = -1;
        mode = g_mouse_mode;
        if (mode != shown_mode) {
            if (!mode)
                release_all(&s);
            int toggled = w_sounded_mode != -1 && mode != w_sounded_mode;
            if (toggled && w_cfg.toggle_sound)
                play_mode_sound(mode);
            w_sounded_mode = mode;
            led_ok = pad_led(p, mode ? w_cfg.led_mouse : w_cfg.led_controller);
            led_try = GetTickCount();
            PostMessageW(g_wnd, WM_MODE, (WPARAM)toggled, 0);
            shown_mode = mode;
        } else if (!led_ok && GetTickCount() - led_try > 1000) {
            /* another program (e.g. Dolphin) holds the controller's USB channel; retry until it lets go */
            led_ok = pad_led(p, mode ? w_cfg.led_mouse : w_cfg.led_controller);
            led_try = GetTickCount();
        }

        ResetEvent(ov.hEvent);
        if (!ReadFile(h, buf, inlen, NULL, &ov) && GetLastError() != ERROR_IO_PENDING)
            break;
        if (!wait_report(ov.hEvent, timer, &s, last, cal, (double)f.QuadPart, last_report)) {
            CancelIo(h);
            GetOverlappedResult(h, &ov, &got, TRUE);
            if (GetTickCount() - last_report > 1500)
                break;
            continue;
        }
        if (!GetOverlappedResult(h, &ov, &got, FALSE))
            break;
        if (got >= 12 && buf[0] == REPORT_PRO) {
            last_report = GetTickCount();
            handle_report(&s, buf, cal, (double)f.QuadPart);
        } else if (got >= 17 && buf[0] == REPORT_UNIFIED) {
            UCHAR pro[12];
            last_report = GetTickCount();
            unified_to_pro(buf, pro);
            handle_report(&s, pro, cal, (double)f.QuadPart);
        } else if (got >= 12 && buf[0] == REPORT_SW1_FULL) {
            last_report = GetTickCount();
            switch1_to_pro(buf, last);
            handle_report(&s, last, cal, (double)f.QuadPart);
        } else if (GetTickCount() - last_report > 1500) {
            break; /* reports in a format switch2mouse does not know: wake the controller up again */
        } else {
            continue;
        }
        if (!g_connected) {
            g_connected = 1;
            PostMessageW(g_wnd, WM_MODE, 0, 0);
        }
    }
    if (g_connected) {
        g_connected = 0;
        PostMessageW(g_wnd, WM_MODE, 0, 0);
    }
    release_all(&s);
    if (g_quit)
        pad_led(p, w_cfg.led_controller);
    if (timer)
        CloseHandle(timer);
    CloseHandle(ov.hEvent);
    free(buf);
}

static DWORD WINAPI worker(LPVOID arg)
{
    (void)arg;
    settings_take();
    while (!g_quit) {
        PadCal cal = {{2048, 2048, 1600, 1600, 1600, 1600}, {2048, 2048, 1600, 1600, 1600, 1600}};
        wchar_t path[512];
        GUID hidguid;
        Pad p;
        PHIDP_PREPARSED_DATA pp;
        HIDP_CAPS caps;

        memset(&p, 0, sizeof p);
        HidD_GetHidGuid(&hidguid);
        if (find_path(&hidguid, MATCH_SW2, path, 512)) {
            p.model = 2;
            controller_init(&cal);
        } else if (find_path(&hidguid, MATCH_SW1, path, 512)) {
            p.model = 1;
        } else {
            Sleep(1000);
            continue;
        }
        p.h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (p.h == INVALID_HANDLE_VALUE) {
            Sleep(1000);
            continue;
        }
        if (HidD_GetPreparsedData(p.h, &pp)) {
            if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
                p.inlen = caps.InputReportByteLength;
                p.outlen = caps.OutputReportByteLength;
                if (p.model == 1)
                    switch1_init(&p, &cal);
                read_reports(&p, &cal);
            }
            HidD_FreePreparsedData(pp);
        }
        CloseHandle(p.h);
        if (!g_quit)
            Sleep(500);
    }
    return 0;
}

/* Small icon at the screen's scale (16 px at 100 %, 24 px at 150 % ...); falls back to the generic one. */
static HICON tray_icon(HINSTANCE inst, int id)
{
    HICON i = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(id), IMAGE_ICON,
                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    return i ? i : LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
}

static void tray_update(int add)
{
    g_nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    g_nid.hIcon = !g_connected ? g_icon_off : g_mouse_mode ? g_icon_mouse : g_icon_controller;
    wcscpy(g_nid.szTip, !g_connected ? L"switch2mouse: controller not connected"
                        : g_mouse_mode ? L"switch2mouse: MOUSE mode" : L"switch2mouse: controller mode");
    Shell_NotifyIconW(add ? NIM_ADD : NIM_MODIFY, &g_nid);
}

static int screen_dpi(void)
{
    HDC dc = GetDC(NULL);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    if (dc)
        ReleaseDC(NULL, dc);
    return dpi > 0 ? dpi : 96;
}

static LRESULT CALLBACK osd_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT r, bar;
        HBRUSH bg = CreateSolidBrush(RGB(24, 24, 28)), accent = CreateSolidBrush(g_osd_accent);
        GetClientRect(w, &r);
        FillRect(dc, &r, bg);
        bar = r;
        bar.right = bar.left + MulDiv(4, screen_dpi(), 96);
        FillRect(dc, &bar, accent);
        DeleteObject(bg);
        DeleteObject(accent);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(240, 240, 240));
        if (g_osd_font)
            SelectObject(dc, g_osd_font);
        r.left = bar.right;
        DrawTextW(dc, g_osd_text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(w, &ps);
        return 0;
    }
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    return DefWindowProcW(w, msg, wp, lp);
}

/* Shows, updates or hides the status label according to the [overlay] settings. */
static void osd_refresh(int toggled)
{
    const Settings *c = &g_ui_cfg;
    int dpi, pad, x, y, w, h, m;
    HDC dc;
    SIZE sz;
    RECT wa;
    HRGN rgn;

    if (!g_osd)
        return;
    if (c->overlay == 0 || g_auto.game) { /* never draw over a game */
        ShowWindow(g_osd, SW_HIDE);
        return;
    }
    if (c->overlay == 1 && !toggled)
        return;

    dpi = screen_dpi();
    if (!g_osd_font || g_osd_font_pt != c->overlay_font) {
        if (g_osd_font)
            DeleteObject(g_osd_font);
        g_osd_font = CreateFontW(-MulDiv(c->overlay_font, dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH, L"Segoe UI");
        g_osd_font_pt = c->overlay_font;
    }
    if (!g_connected) {
        wcscpy(g_osd_text, L"Controller not connected");
        g_osd_accent = RGB(140, 140, 140);
    } else if (g_mouse_mode) {
        wcscpy(g_osd_text, L"Mouse mode");
        g_osd_accent = RGB(80, 200, 120);
    } else {
        wcscpy(g_osd_text, L"Controller mode");
        g_osd_accent = RGB(90, 150, 255);
    }

    dc = GetDC(g_osd);
    SelectObject(dc, g_osd_font);
    GetTextExtentPoint32W(dc, g_osd_text, (int)wcslen(g_osd_text), &sz);
    ReleaseDC(g_osd, dc);
    pad = MulDiv(10, dpi, 96);
    m = MulDiv(16, dpi, 96);
    w = sz.cx + 2 * pad + MulDiv(4, dpi, 96);
    h = sz.cy + pad;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    switch (c->overlay_pos) {
    case 1:  x = wa.left + m;                       y = wa.bottom - h - m; break;
    case 2:  x = wa.right - w - m;                  y = wa.top + m;        break;
    case 3:  x = wa.left + m;                       y = wa.top + m;        break;
    case 4:  x = (wa.left + wa.right - w) / 2;      y = wa.bottom - h - m; break;
    case 5:  x = (wa.left + wa.right - w) / 2;      y = wa.top + m;        break;
    default: x = wa.right - w - m;                  y = wa.bottom - h - m; break;
    }
    SetWindowPos(g_osd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, pad, pad);
    SetWindowRgn(g_osd, rgn, TRUE);
    InvalidateRect(g_osd, NULL, TRUE);
    if (c->overlay == 1)
        SetTimer(g_wnd, TIMER_OSD, (UINT)(c->overlay_seconds * 1000), NULL);
    else
        KillTimer(g_wnd, TIMER_OSD);
}

static void edit_settings(void)
{
    wchar_t sys[MAX_PATH], line[2 * MAX_PATH + 32];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    UINT n = GetSystemDirectoryW(sys, MAX_PATH);

    if (GetFileAttributesW(g_ini) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(g_wnd, L"switch2mouse.ini was not found next to switch2mouse.exe, so the built-in defaults are in use.\n\n"
                           L"Copy switch2mouse.ini from the switch2mouse download next to switch2mouse.exe, or run install.cmd again.",
                    L"switch2mouse", MB_ICONINFORMATION);
        return;
    }
    if (n == 0 || n >= MAX_PATH)
        return;
    _snwprintf(line, sizeof line / sizeof line[0], L"\"%ls\\notepad.exe\" \"%ls\"", sys, g_ini);
    line[sizeof line / sizeof line[0] - 1] = 0;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (CreateProcessW(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

/* Start at sign-in is a value in the user's Run key, which Windows also lists, with an on/off switch,
   in Settings > Apps > Startup and in Task Manager's Startup apps. The copy Windows starts at sign-in
   hands over to the scheduled task (see wWinMain), so it still ends up with administrator rights.
   The keys are variables so the tests can point them somewhere harmless. */
static const wchar_t *g_run_key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t *g_approved_key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
#define RUN_VALUE L"switch2mouse"

static int autostart_get(void)
{
    BYTE flags[32];
    DWORD size = sizeof flags;

    if (RegGetValueW(HKEY_CURRENT_USER, g_run_key, RUN_VALUE, RRF_RT_REG_SZ, NULL, NULL, NULL) != ERROR_SUCCESS)
        return 0;
    /* Switched off in Settings or Task Manager: Windows keeps the Run value and marks it here
       with an odd first byte. */
    if (RegGetValueW(HKEY_CURRENT_USER, g_approved_key, RUN_VALUE, RRF_RT_REG_BINARY, NULL, flags, &size) ==
            ERROR_SUCCESS && size >= 1 && (flags[0] & 1))
        return 0;
    return 1;
}

static int autostart_set(int on)
{
    wchar_t exe[MAX_PATH + 2];
    DWORD n;
    LSTATUS r;

    RegDeleteKeyValueW(HKEY_CURRENT_USER, g_approved_key, RUN_VALUE);
    if (!on) {
        r = RegDeleteKeyValueW(HKEY_CURRENT_USER, g_run_key, RUN_VALUE);
        return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
    }
    exe[0] = L'"';
    n = GetModuleFileNameW(NULL, exe + 1, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return 0;
    wcscpy(exe + 1 + n, L"\"");
    return RegSetKeyValueW(HKEY_CURRENT_USER, g_run_key, RUN_VALUE, REG_SZ, exe,
                           (DWORD)((wcslen(exe) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

/* Window types that can fill the screen without being a game. */
static const wchar_t *NOT_GAMES[] = {
    L"Progman", L"WorkerW", L"Windows.UI.Core.CoreWindow", L"XamlExplorerHostIslandWindow", /* desktop, Start, Task View */
    L"WindowsScreenSaverClass", L"D3DSaverWndClass", L"Blank Screen Saver", /* the ones that come with Windows */
    L"CabinetWClass", L"CASCADIA_HOSTING_WINDOW_CLASS", L"ConsoleWindowClass", /* File Explorer, Terminal, old console */
    L"WinUIDesktopWin32WindowClass", L"#32770", /* newer Windows apps such as Photos; dialogs, also JPEGView */
    L"Chrome_WidgetWin_1", L"MozillaWindowClass", /* browsers and apps built on them */
    L"MediaPlayerClassicW", L"SUMATRA_PDF_FRAME", L"Zed::Window",
    L"screenClass", L"TscShellContainerClass", /* PowerPoint slide show, Remote Desktop */
};

/* state: what SHQueryUserNotificationState says about the PC as a whole, not about this window. */
static int looks_like_game(const wchar_t *cls, LONG style, const RECT *win, const RECT *screen,
                           QUERY_USER_NOTIFICATION_STATE state)
{
    const LONG maximized = WS_MAXIMIZE | WS_THICKFRAME;

    for (size_t i = 0; i < sizeof NOT_GAMES / sizeof NOT_GAMES[0]; i++)
        if (!wcscmp(cls, NOT_GAMES[i]))
            return 0;
    if (state == QUNS_NOT_PRESENT) /* a screen saver */
        return 0;
    if (win->left > screen->left || win->top > screen->top || win->right < screen->right || win->bottom < screen->bottom)
        return 0;
    if (state == QUNS_RUNNING_D3D_FULL_SCREEN)
        return 1;
    /* a maximized window covers the screen too when the taskbar hides itself */
    return (style & WS_CAPTION) != WS_CAPTION && (style & maximized) != maximized;
}

static const wchar_t *g_games_key = L"System\\GameConfigStore\\Children"; /* games Windows has recognized */
static const wchar_t *g_steam_key = L"Software\\Valve\\Steam";

/* Finds a program in a snapshot of the running ones. The snapshot only has their names and numbers; nothing is
   opened. */
static int find_program(HANDLE snap, DWORD pid, PROCESSENTRY32W *e)
{
    e->dwSize = sizeof *e;
    for (BOOL ok = Process32FirstW(snap, e); ok; ok = Process32NextW(snap, e))
        if (e->th32ProcessID == pid)
            return 1;
    return 0;
}

/* Windows keeps the path of each game it has recognized and run. */
static int windows_knows(const wchar_t *exe)
{
    wchar_t sub[256], path[1024];
    DWORD len = 256;
    HKEY k;
    int found = 0;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_games_key, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return 0;
    for (DWORD i = 0; !found && RegEnumKeyExW(k, i, sub, &len, NULL, NULL, NULL, NULL) == ERROR_SUCCESS; i++, len = 256) {
        DWORD size = sizeof path;
        if (RegGetValueW(k, sub, L"MatchedExeFullPath", RRF_RT_REG_SZ, NULL, path, &size) == ERROR_SUCCESS) {
            const wchar_t *name = wcsrchr(path, L'\\');
            found = !_wcsicmp(name ? name + 1 : path, exe);
        }
    }
    RegCloseKey(k);
    return found;
}

/* While Steam says that a game runs: whether Steam started this program, itself or through a launcher. */
static int from_steam(HANDLE snap, PROCESSENTRY32W e)
{
    static const wchar_t *OWN[] = {L"steam.exe", L"steamwebhelper.exe", L"gameoverlayui.exe", L"gameoverlayui64.exe"};
    DWORD app = 0, size = sizeof app;

    if (RegGetValueW(HKEY_CURRENT_USER, g_steam_key, L"RunningAppID", RRF_RT_REG_DWORD, NULL, &app, &size) !=
            ERROR_SUCCESS || !app)
        return 0;
    for (size_t i = 0; i < sizeof OWN / sizeof OWN[0]; i++)
        if (!_wcsicmp(e.szExeFile, OWN[i]))
            return 0;
    for (int i = 0; i < 8 && find_program(snap, e.th32ParentProcessID, &e); i++)
        if (!_wcsicmp(e.szExeFile, L"steam.exe"))
            return 1;
    return 0;
}

/* Whether a program is a game by Windows' or Steam's own records, whatever its window looks like. It stays one until
   it closes: the launcher that leads to Steam may close while the game goes on. */
static int known_game(DWORD pid)
{
    if (pid != g_known.pid || GetTickCount() - g_known.at >= KNOWN_MS) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W e;
        g_known.pid = pid;
        g_known.at = GetTickCount();
        g_known.game = 0;
        if (snap != INVALID_HANDLE_VALUE) {
            if (find_program(snap, pid, &e) && ((pid == g_known.last && !wcscmp(e.szExeFile, g_known.last_exe)) ||
                                                windows_knows(e.szExeFile) || from_steam(snap, e))) {
                g_known.game = 1;
                g_known.last = pid;
                wcscpy(g_known.last_exe, e.szExeFile);
            }
            CloseHandle(snap);
        }
    }
    return g_known.game;
}

/* Programs that run next to a game that is protected by an anti-cheat, by how their names start. */
static const struct { const wchar_t *program, *name; } ANTI_CHEATS[] = {
    {L"EasyAntiCheat.exe", L"Easy Anti-Cheat"}, {L"EasyAntiCheat_EOS.exe", L"Easy Anti-Cheat"},
    {L"BEService", L"BattlEye"}, {L"EAAntiCheat.GameService", L"EA Javelin Anticheat"}, {L"vgc.exe", L"Riot Vanguard"},
    {L"faceitclient.exe", L"FACEIT Anti-Cheat"}, {L"faceitservice.exe", L"FACEIT Anti-Cheat"},
};

/* The name of an anti-cheat that is running now, or NULL. */
static const wchar_t *anti_cheat_running(void)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    const wchar_t *found = NULL;
    PROCESSENTRY32W e;

    if (snap == INVALID_HANDLE_VALUE)
        return NULL;
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
        for (size_t i = 0; i < sizeof ANTI_CHEATS / sizeof ANTI_CHEATS[0]; i++)
            if (!_wcsnicmp(e.szExeFile, ANTI_CHEATS[i].program, wcslen(ANTI_CHEATS[i].program)))
                found = ANTI_CHEATS[i].name;
    CloseHandle(snap);
    return found;
}

#define CANNOT_TELL ((DWORD)-1)

/* The process ID of the game in front, 0 = there is none, CANNOT_TELL = for example while a permission prompt
   is open. Only looks at the window and at records; never opens the program it belongs to. */
static DWORD game_in_front(void)
{
    HWND w = GetForegroundWindow();
    QUERY_USER_NOTIFICATION_STATE state;
    MONITORINFO mi;
    wchar_t cls[64];
    DWORD pid = 0;
    RECT r;

    mi.cbSize = sizeof mi;
    if (!w || !GetClassNameW(w, cls, 64) || !GetWindowRect(w, &r) || !GetWindowThreadProcessId(w, &pid) || !pid ||
        !GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi))
        return CANNOT_TELL;
    if (FAILED(SHQueryUserNotificationState(&state)))
        state = QUNS_ACCEPTS_NOTIFICATIONS;
    return looks_like_game(cls, GetWindowLongW(w, GWL_STYLE), &r, &mi.rcMonitor, state) || known_game(pid) ? pid : 0;
}

static void note_switch(void)
{
    InterlockedExchange64(&g_switched_at, (LONG64)GetTickCount64());
}

/* Takes one look's answer. With change, switches to controller mode as soon as a game is in front, and back once
   it has been away for a moment, unless the mode was changed by hand meanwhile. */
static void auto_mode(DWORD game, int change)
{
    if (game == CANNOT_TELL)
        return;
    if (g_mouse_mode || !change)
        g_auto.ours = 0;
    if (game) {
        g_auto.away = 0;
        if (game == g_auto.game)
            return;
        g_auto.game = game;
        if (change) {
            note_switch();
            if (InterlockedExchange(&g_mouse_mode, 0))
                g_auto.ours = 1;
        }
    } else if (g_auto.game && ++g_auto.away >= LEAVE_LOOKS) {
        g_auto.game = 0;
        if (g_auto.ours) {
            note_switch();
            InterlockedExchange(&g_mouse_mode, 1);
        }
    }
}

static LRESULT CALLBACK wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_TRAY) {
        if (LOWORD(lp) == WM_LBUTTONUP) {
            InterlockedXor(&g_mouse_mode, 1);
        } else if (LOWORD(lp) == WM_RBUTTONUP) {
            POINT p;
            HMENU m = CreatePopupMenu();
            int cmd;
            AppendMenuW(m, MF_STRING, ID_EDIT, L"Edit settings");
            AppendMenuW(m, MF_STRING | (autostart_get() ? MF_CHECKED : MF_UNCHECKED), ID_AUTOSTART,
                        L"Start at sign-in");
            AppendMenuW(m, MF_SEPARATOR, 0, NULL);
            AppendMenuW(m, MF_STRING, ID_EXIT, L"Exit switch2mouse");
            GetCursorPos(&p);
            SetForegroundWindow(w);
            cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, w, NULL);
            DestroyMenu(m);
            if (cmd == ID_EDIT)
                edit_settings();
            else if (cmd == ID_AUTOSTART && !autostart_set(!autostart_get()))
                MessageBoxW(w, L"Could not change Start at sign-in.", L"switch2mouse", MB_ICONWARNING);
            else if (cmd == ID_EXIT)
                PostQuitMessage(0);
        }
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_INI) {
        settings_reload(1, 1);
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_ANTI_CHEAT) {
        if (g_ui_cfg.close_for_anti_cheat && (g_closing_for = anti_cheat_running()) != NULL)
            PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_GAME) {
        DWORD was = g_auto.game;
        auto_mode(game_in_front(), g_ui_cfg.auto_game);
        if (g_auto.game != was)
            osd_refresh(0);
        return 0;
    }
    if (msg == WM_MODE) {
        tray_update(0);
        osd_refresh((int)wp);
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_OSD) {
        KillTimer(w, TIMER_OSD);
        ShowWindow(g_osd, SW_HIDE);
        return 0;
    }
    if (msg == g_taskbar_created && msg != 0) {
        tray_update(1);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static int is_elevated(void)
{
    HANDLE tok;
    TOKEN_ELEVATION e;
    DWORD len = 0;
    int r = 0;

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        if (GetTokenInformation(tok, TokenElevation, &e, sizeof e, &len))
            r = e.TokenIsElevated != 0;
        CloseHandle(tok);
    }
    return r;
}

static int start_task(void)
{
    wchar_t sys[MAX_PATH], line[MAX_PATH + 64];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    UINT n = GetSystemDirectoryW(sys, MAX_PATH);

    if (n == 0 || n >= MAX_PATH)
        return 0;
    _snwprintf(line, MAX_PATH + 64, L"\"%ls\\schtasks.exe\" /run /tn %ls", sys, TASK_NAME);
    line[MAX_PATH + 63] = 0;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(NULL, line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return 0;
    if (WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show)
{
    WNDCLASSW wc;
    HANDLE mutex, thread;
    MSG m;

    (void)prev; (void)show;
    SetDllDirectoryW(L"");
    SetProcessDPIAware();
    if (!is_elevated() && !(cmd && wcsstr(cmd, L"--from-task")) && start_task())
        return 0;
    mutex = CreateMutexW(NULL, TRUE, L"Local\\switch2mouse-single-instance");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(NULL, L"switch2mouse is already running (see the tray icon).", L"switch2mouse", MB_ICONINFORMATION);
        return 0;
    }

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.lpszClassName = L"switch2mouse";
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"switch2mouse", L"switch2mouse", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);

    wc.lpfnWndProc = osd_proc;
    wc.lpszClassName = L"switch2mouse-osd";
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&wc);
    g_osd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            L"switch2mouse-osd", L"switch2mouse status", WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    if (g_osd)
        SetLayeredWindowAttributes(g_osd, 0, 230, LWA_ALPHA);
    g_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(g_wnd, WM_TRAY, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g_wnd, g_taskbar_created, MSGFLT_ALLOW, NULL);

    memset(&g_nid, 0, sizeof g_nid);
    g_nid.cbSize = sizeof g_nid;
    g_nid.hWnd = g_wnd;
    g_nid.uID = 1;
    g_nid.uCallbackMessage = WM_TRAY;
    g_icon_mouse = tray_icon(inst, IDI_TRAY_MOUSE);
    g_icon_controller = tray_icon(inst, IDI_TRAY_CONTROLLER);
    g_icon_off = tray_icon(inst, IDI_TRAY_OFF);

    g_sound[1] = make_chirp(660, 990);
    g_sound[0] = make_chirp(990, 660);
    InitializeCriticalSection(&g_cfg_lock);
    {
        DWORD n = GetModuleFileNameW(NULL, g_ini, MAX_PATH);
        wchar_t *slash = wcsrchr(g_ini, L'\\');
        if (n == 0 || n >= MAX_PATH || !slash || (size_t)(slash - g_ini) + 18 >= MAX_PATH)
            g_ini[0] = 0;
        else
            wcscpy(slash + 1, L"switch2mouse.ini");
    }
    ini_changed();
    settings_reload(1, 0);
    if (g_ui_cfg.close_for_anti_cheat && (g_closing_for = anti_cheat_running()) != NULL) {
        wchar_t text[400];
        _snwprintf(text, 400, L"%ls is running, so switch2mouse did not start. Start it again when that has closed.\n\n"
                   L"To start it anyway, set close_for_anti_cheat = 0 under [games] in switch2mouse.ini.", g_closing_for);
        text[399] = 0;
        CloseHandle(mutex); /* so another start is not told that it is already running */
        MessageBoxW(NULL, text, L"switch2mouse", MB_ICONINFORMATION);
        return 0;
    }
    g_mouse_mode = g_cfg_new.start_in_mouse_mode;
    tray_update(1);
    SetTimer(g_wnd, TIMER_INI, 1000, NULL);
    SetTimer(g_wnd, TIMER_GAME, GAME_MS, NULL);
    SetTimer(g_wnd, TIMER_ANTI_CHEAT, ANTI_CHEAT_MS, NULL);

    thread = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    InterlockedExchange(&g_quit, 1);
    WaitForSingleObject(thread, 3000);
    if (g_closing_for) { /* nothing is sent any more; only say why */
        KillTimer(g_wnd, TIMER_INI);
        KillTimer(g_wnd, TIMER_GAME);
        KillTimer(g_wnd, TIMER_ANTI_CHEAT);
        DestroyWindow(g_osd);
        g_osd = NULL;
        g_nid.uFlags = NIF_INFO;
        g_nid.dwInfoFlags = NIIF_INFO;
        wcscpy(g_nid.szInfoTitle, L"switch2mouse has closed");
        _snwprintf(g_nid.szInfo, 255, L"%ls is running. Start switch2mouse again after the game.", g_closing_for);
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
        /* keep answering messages meanwhile, so the game that is starting never waits for this */
        for (DWORD t = GetTickCount(); GetTickCount() - t < NOTICE_MS;
             MsgWaitForMultipleObjects(0, NULL, FALSE, 100, QS_ALLINPUT))
            while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&m);
    }
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    CloseHandle(mutex);
    return 0;
}

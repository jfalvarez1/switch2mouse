/* Tests for switch2mouse.ini parsing, controller reports, full-screen games and the Start at sign-in entry.
   Build and run with tests\run.cmd. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

/* The tests never touch the real mouse: movement and wheel turns are added up here instead. */
static struct { int moves, dx, dy, wheel, other, downs, ups; DWORD last; } sent;
static UINT record_input(UINT n, INPUT *in, int size)
{
    (void)size;
    if (in->type != INPUT_MOUSE || (in->mi.dwFlags & ~(DWORD)(MOUSEEVENTF_MOVE | MOUSEEVENTF_WHEEL))) {
        const DWORD up = MOUSEEVENTF_LEFTUP | MOUSEEVENTF_RIGHTUP | MOUSEEVENTF_MIDDLEUP | MOUSEEVENTF_XUP;
        const DWORD down = MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_MIDDLEDOWN | MOUSEEVENTF_XDOWN;
        if (in->type == INPUT_MOUSE ? in->mi.dwFlags & up : in->ki.dwFlags & KEYEVENTF_KEYUP)
            sent.ups++;
        else if (in->type != INPUT_MOUSE || (in->mi.dwFlags & down))
            sent.downs++;
        sent.other++;
    } else if (in->mi.dwFlags & MOUSEEVENTF_WHEEL) {
        sent.wheel += (int)in->mi.mouseData;
    } else {
        sent.moves++;
        sent.dx += in->mi.dx;
        sent.dy += in->mi.dy;
        sent.last = GetTickCount();
    }
    return n;
}
#define SendInput record_input

/* The tests also say which window is in front, whose it is, and what Windows reports about the screen. */
static HWND front;
static DWORD front_pid;
static QUERY_USER_NOTIFICATION_STATE front_state = QUNS_ACCEPTS_NOTIFICATIONS;
static HWND test_front(void) { return front; }
static DWORD test_pid(HWND w, DWORD *pid) { (void)w; *pid = front_pid; return 1; }
static HRESULT test_state(QUERY_USER_NOTIFICATION_STATE *s) { *s = front_state; return S_OK; }
#define GetForegroundWindow test_front
#define GetWindowThreadProcessId test_pid
#define SHQueryUserNotificationState test_state

/* And which programs are running. */
static struct { DWORD pid, parent; const wchar_t *name; } programs[16];
static int nprograms, next_program;
static BOOL test_next(HANDLE snap, PROCESSENTRY32W *e)
{
    (void)snap;
    if (next_program >= nprograms)
        return FALSE;
    e->th32ProcessID = programs[next_program].pid;
    e->th32ParentProcessID = programs[next_program].parent;
    wcscpy(e->szExeFile, programs[next_program++].name);
    return TRUE;
}
static BOOL test_first(HANDLE snap, PROCESSENTRY32W *e) { next_program = 0; return test_next(snap, e); }
static HANDLE test_snapshot(DWORD flags, DWORD pid) { (void)flags; (void)pid; return CreateEventW(NULL, TRUE, FALSE, NULL); }
#define CreateToolhelp32Snapshot test_snapshot
static int quits;
static void test_quit(int code) { (void)code; quits++; }
#define PostQuitMessage test_quit
#define Process32FirstW test_first
#define Process32NextW test_next
#define wWinMain switch2mouse_wWinMain_unused
#include "../switch2mouse.c"

static int fails;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); fails++; } } while (0)

static wchar_t tmpdir[MAX_PATH];

static void use_file(const wchar_t *name)
{
    _snwprintf(g_ini, MAX_PATH, L"%ls%ls", tmpdir, name);
    g_ini[MAX_PATH - 1] = 0;
}

static void write_bytes(const void *data, DWORD len)
{
    DWORD done = 0;
    HANDLE f = CreateFileW(g_ini, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        printf("cannot write test file\n");
        exit(2);
    }
    WriteFile(f, data, len, &done, NULL);
    CloseHandle(f);
}

static const Action *bound(const Settings *s, const char *button)
{
    return &s->bind[button_index(button)];
}

static int count_bound(const Settings *s)
{
    int n = 0;
    for (int i = 0; i < NBUTTONS; i++)
        n += s->bind[i].toggle || s->bind[i].mouse || s->bind[i].nkeys;
    return n;
}

static void test_parse_action(void)
{
    Action a;
    CHECK(parse_action("ctrl+left_click", &a) && a.nkeys == 1 && a.keys[0] == VK_CONTROL && a.mouse == 1);
    CHECK(parse_action("  Ctrl + Shift + T ", &a) && a.nkeys == 3 && a.keys[1] == VK_SHIFT && a.keys[2] == 'T');
    CHECK(parse_action("alt+tab", &a) && a.nkeys == 2 && a.keys[0] == VK_MENU && a.keys[1] == VK_TAB);
    CHECK(parse_action("f1", &a) && a.keys[0] == VK_F1);
    CHECK(parse_action("f12", &a) && a.keys[0] == VK_F12);
    CHECK(parse_action("f24", &a) && a.keys[0] == VK_F24);
    CHECK(parse_action("7", &a) && a.keys[0] == '7');
    CHECK(parse_action("mouse_forward", &a) && a.mouse == 5 && a.nkeys == 0);
    CHECK(parse_action("toggle", &a) && a.toggle);
    CHECK(parse_action("", &a) && !a.toggle && !a.mouse && !a.nkeys);
    CHECK(parse_action("a+b+c+d", &a) && a.nkeys == 4);
    CHECK(!parse_action("a+b+c+d+e", &a));
    CHECK(!parse_action("f25", &a));
    CHECK(!parse_action("f0", &a));
    CHECK(!parse_action("toggle+ctrl", &a));
    CHECK(!parse_action("left_click+right_click", &a));
    CHECK(!parse_action("ctrl+", &a));
    CHECK(!parse_action("banana", &a));
}

static void test_missing_file(void)
{
    Settings s;
    char err[1024];
    use_file(L"switch2mouse-test-missing.ini");
    DeleteFileW(g_ini);
    settings_load(&s, err, sizeof err);
    CHECK(err[0] == 0);
    CHECK(s.speed == DEF_SPEED && s.cursor_stick == 0 && s.scroll_stick == 1 && s.start_in_mouse_mode == 1);
    CHECK(bound(&s, "B")->mouse == 1 && bound(&s, "A")->mouse == 2 && bound(&s, "R")->mouse == 3);
    CHECK(bound(&s, "CAPTURE")->toggle && !bound(&s, "L")->mouse && !bound(&s, "L")->nkeys);
    CHECK(bound(&s, "LSTICK")->mouse == 1 && bound(&s, "LSTICK")->nkeys == 1 &&
          bound(&s, "LSTICK")->keys[0] == VK_CONTROL);
    CHECK(count_bound(&s) == 5);
}

static void test_shipped_file(const char *path)
{
    Settings s;
    char err[1024];
    char *text;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, g_ini, MAX_PATH);
    text = read_text_file(g_ini);
    CHECK(text != NULL && strstr(text, "LSTICK = ctrl+left_click"));
    for (int i = 0; text && i < NBUTTONS; i++) {
        char line[64];
        snprintf(line, sizeof line, "\n%s =", BUTTONS[i].name);
        const char *entry = strstr(text, line);
        CHECK(entry && !strstr(entry + 1, line));
    }
    free(text);
    settings_load(&s, err, sizeof err);
    if (err[0])
        printf("shipped ini errors:\n%s", err);
    CHECK(err[0] == 0);
    CHECK(s.speed == 1600 && s.curve == 2.0 && s.deadzone == 0.12 && s.scroll_speed == 1200 && s.scroll_step == 30);
    CHECK(s.led_mouse == 0xf && s.led_controller == 0x1);
    CHECK(bound(&s, "B")->mouse == 1 && bound(&s, "A")->mouse == 2 && bound(&s, "R")->mouse == 3);
    CHECK(bound(&s, "CAPTURE")->toggle && !bound(&s, "L")->mouse && !bound(&s, "L")->nkeys);
    CHECK(bound(&s, "LSTICK")->mouse == 1 && bound(&s, "LSTICK")->keys[0] == VK_CONTROL);
    CHECK(count_bound(&s) == 5);
    CHECK(s.auto_game == 1 && s.close_for_anti_cheat == 1);

    /* Each entry, including the defaults, can be reassigned and cleared independently. */
    for (int i = 0; i < NBUTTONS; i++) {
        CHECK(!apply_setting(&s, "buttons", BUTTONS[i].name, "enter"));
        CHECK(s.bind[i].nkeys == 1 && s.bind[i].keys[0] == VK_RETURN);
        CHECK(!s.bind[i].toggle && !s.bind[i].mouse);
    }
    for (int i = 0; i < NBUTTONS; i++) {
        CHECK(!apply_setting(&s, "buttons", BUTTONS[i].name, ""));
        CHECK(count_bound(&s) == NBUTTONS - i - 1);
    }
}

static void test_bad_file(void)
{
    static const char text[] =
        "[mouse]\r\n"                      /* 1 */
        "cursor_speed = 900 ; slower\r\n"  /* 2 */
        "curve = abc\r\n"                  /* 3: not a number */
        "bogus = 1\r\n"                    /* 4: unknown setting */
        "[sticks]\r\n"                     /* 5 */
        "cursor = right\r\n"               /* 6 */
        "scroll = sideways\r\n"            /* 7: bad stick */
        "[buttons]\r\n"                    /* 8 */
        "ZR = left_click\r\n"              /* 9 */
        "ZRR = right_click\r\n"            /* 10: unknown button */
        "A = banana\r\n"                   /* 11: unknown action */
        "no equals here\r\n"               /* 12 */
        "[lights]\r\n"                     /* 13 */
        "mouse_mode = 0x10\r\n"            /* 14: out of range */
        "[weird\r\n";                      /* 15: missing ] */
    Settings s;
    char err[1024];
    use_file(L"switch2mouse-test-bad.ini");
    write_bytes(text, sizeof text - 1);
    settings_load(&s, err, sizeof err);
    CHECK(s.speed == 900);
    CHECK(s.curve == DEF_CURVE);
    CHECK(s.cursor_stick == 1 && s.scroll_stick == 1);
    CHECK(bound(&s, "ZR")->mouse == 1);
    CHECK(count_bound(&s) == 1);
    CHECK(s.led_mouse == DEF_LED_MOUSE);
    CHECK(strstr(err, "line 3:") && strstr(err, "line 4:") && strstr(err, "line 7:"));
    CHECK(strstr(err, "line 10:") && strstr(err, "line 11:") && strstr(err, "line 12:"));
    CHECK(strstr(err, "line 14:") && strstr(err, "line 15:"));
    CHECK(!strstr(err, "line 2:") && !strstr(err, "line 6:") && !strstr(err, "line 9:"));
    DeleteFileW(g_ini);
}

static void test_overlay_and_sound(void)
{
    static const char text[] =
        "[overlay]\n"                      /* 1 */
        "show = always\n"                  /* 2 */
        "seconds = 3.5\n"                  /* 3 */
        "position = top-left\n"            /* 4 */
        "font_size = 20\n"                 /* 5 */
        "[sound]\n"                        /* 6 */
        "toggle = 0\n"                     /* 7 */
        "[overlay]\n"                      /* 8 */
        "position = middle\n"              /* 9: bad */
        "show = sometimes\n"               /* 10: bad */
        "seconds = 99\n";                  /* 11: out of range */
    Settings s;
    char err[1024];

    use_file(L"switch2mouse-test-missing2.ini");
    DeleteFileW(g_ini);
    settings_load(&s, err, sizeof err);
    CHECK(s.overlay == 1 && s.overlay_seconds == 2.0 && s.overlay_pos == 0 && s.toggle_sound == 1);

    use_file(L"switch2mouse-test-overlay.ini");
    write_bytes(text, sizeof text - 1);
    settings_load(&s, err, sizeof err);
    CHECK(s.overlay == 2 && s.overlay_seconds == 3.5 && s.overlay_font == 20 && s.toggle_sound == 0);
    CHECK(!strcmp(OVERLAY_POSITIONS[s.overlay_pos], "top-left"));
    CHECK(strstr(err, "line 9:") && strstr(err, "line 10:") && strstr(err, "line 11:"));
    CHECK(!strstr(err, "line 2:") && !strstr(err, "line 4:") && !strstr(err, "line 7:"));
    DeleteFileW(g_ini);
}

static void test_encodings(void)
{
    static const wchar_t utf16[] = L"\xFEFF[buttons]\r\nB = esc\r\n";
    static const char utf8bom[] = "\xEF\xBB\xBF[mouse]\ncursor_speed=1234\n";
    Settings s;
    char err[1024];

    use_file(L"switch2mouse-test-utf16.ini");
    write_bytes(utf16, sizeof utf16 - sizeof utf16[0]);
    settings_load(&s, err, sizeof err);
    CHECK(err[0] == 0);
    CHECK(bound(&s, "B")->nkeys == 1 && bound(&s, "B")->keys[0] == VK_ESCAPE && count_bound(&s) == 1);
    DeleteFileW(g_ini);

    use_file(L"switch2mouse-test-utf8.ini");
    write_bytes(utf8bom, sizeof utf8bom - 1);
    settings_load(&s, err, sizeof err);
    CHECK(err[0] == 0 && s.speed == 1234 && count_bound(&s) == 5);
    DeleteFileW(g_ini);
}

/* Each button set alone in a unified (0x05) report must come out as exactly that button in the
   0x09 layout, and the stick bytes must move from 11..16 to 6..11. */
static void test_unified_report(void)
{
    for (size_t i = 0; i < sizeof UNIFIED_BUTTONS / sizeof UNIFIED_BUTTONS[0]; i++) {
        UCHAR u[64] = {0}, p[12];
        int others = 0;
        u[0] = REPORT_UNIFIED;
        u[UNIFIED_BUTTONS[i].byte] = UNIFIED_BUTTONS[i].bit;
        unified_to_pro(u, p);
        for (int b = 0; b < NBUTTONS; b++)
            if (BUTTONS[b].code != UNIFIED_BUTTONS[i].btn && pressed(p, BUTTONS[b].code))
                others++;
        CHECK(p[0] == REPORT_PRO && pressed(p, UNIFIED_BUTTONS[i].btn) && others == 0);
    }
    CHECK(sizeof UNIFIED_BUTTONS / sizeof UNIFIED_BUTTONS[0] == (size_t)NBUTTONS);
    {
        UCHAR u[64] = {0}, p[12];
        u[0] = REPORT_UNIFIED;
        for (int k = 0; k < 6; k++)
            u[11 + k] = (UCHAR)(0xA0 + k);
        u[5] = 0x40;
        u[7] = 0x40;
        u[6] = 0x20 | 0x08;
        unified_to_pro(u, p);
        CHECK(memcmp(p + 6, u + 11, 6) == 0);
        CHECK(pressed(p, BTN_R) && pressed(p, BTN_L) && pressed(p, BTN_CAPTURE) && pressed(p, BTN_LSTICK));
        CHECK(!pressed(p, BTN_ZR) && !pressed(p, BTN_ZL) && !pressed(p, BTN_HOME));
    }
}

/* Switch 1 Pro full report (0x30): byte/bit per SDL's HandleFullControllerState, written out here
   independently of the table in switch2mouse.c. */
static void test_switch1_report(void)
{
    static const struct { const char *name; UCHAR byte, bit; } want[] = {
        {"Y", 3, 0x01}, {"X", 3, 0x02}, {"B", 3, 0x04}, {"A", 3, 0x08}, {"R", 3, 0x40}, {"ZR", 3, 0x80},
        {"MINUS", 4, 0x01}, {"PLUS", 4, 0x02}, {"RSTICK", 4, 0x04}, {"LSTICK", 4, 0x08},
        {"HOME", 4, 0x10}, {"CAPTURE", 4, 0x20},
        {"DOWN", 5, 0x01}, {"UP", 5, 0x02}, {"RIGHT", 5, 0x04}, {"LEFT", 5, 0x08}, {"L", 5, 0x40}, {"ZL", 5, 0x80},
    };
    const int n = (int)(sizeof want / sizeof want[0]);
    UCHAR r[64], p[12];

    CHECK(n == NBUTTONS - 3); /* every button except C, GL and GR, which this controller does not have */
    for (int i = 0; i < n; i++) {
        memset(r, 0, sizeof r);
        r[0] = REPORT_SW1_FULL;
        r[want[i].byte] = want[i].bit;
        switch1_to_pro(r, p);
        CHECK(p[0] == REPORT_PRO);
        for (int b = 0; b < NBUTTONS; b++)
            CHECK(pressed(p, BUTTONS[b].code) == !strcmp(BUTTONS[b].name, want[i].name));
    }

    /* the counter, battery, stick and unused bits must never look like a button */
    memset(r, 0xFF, sizeof r);
    r[0] = REPORT_SW1_FULL;
    r[3] = 0x30;
    r[4] = 0xC0;
    r[5] = 0x30;
    for (int k = 0; k < 6; k++)
        r[6 + k] = (UCHAR)(0xA0 + k);
    switch1_to_pro(r, p);
    for (int b = 0; b < NBUTTONS; b++)
        CHECK(!pressed(p, BUTTONS[b].code));
    CHECK(memcmp(p + 6, r + 6, 6) == 0);
}

/* Packs two 12-bit numbers the way the controller stores them. */
static void pack12(UCHAR *d, int x, int y)
{
    d[0] = (UCHAR)x;
    d[1] = (UCHAR)((x >> 8) | ((y & 0x0F) << 4));
    d[2] = (UCHAR)(y >> 4);
}

static void test_switch1_calibration(void)
{
    UCHAR factory[18], user[22];
    PadCal c;
    double x, y;
    UCHAR pos[3];

    /* left: max, center, min. right: center, min, max. */
    pack12(factory + 0, 1501, 1502);
    pack12(factory + 3, 2101, 2102);
    pack12(factory + 6, 1601, 1602);
    pack12(factory + 9, 2201, 2202);
    pack12(factory + 12, 1701, 1702);
    pack12(factory + 15, 1801, 1802);
    memset(user, 0xFF, sizeof user);

    switch1_parse_cal(&c, factory, user);
    CHECK(c.left.max_x == 1501 && c.left.max_y == 1502);
    CHECK(c.left.neutral_x == 2101 && c.left.neutral_y == 2102);
    CHECK(c.left.min_x == 1601 && c.left.min_y == 1602);
    CHECK(c.right.neutral_x == 2201 && c.right.neutral_y == 2202);
    CHECK(c.right.min_x == 1701 && c.right.min_y == 1702);
    CHECK(c.right.max_x == 1801 && c.right.max_y == 1802);

    /* the calibrated ends read as exactly full tilt, the center as zero */
    pack12(pos, 2101 + 1501, 2102 - 1602);
    stick(pos, &c.left, &x, &y);
    CHECK(x == 1 && y == -1);
    pack12(pos, 2201, 2202);
    CHECK(stick(pos, &c.right, &x, &y) == 0);

    /* a user calibration (marked B2 A1) replaces the factory one, for that stick only */
    user[11] = 0xB2;
    user[12] = 0xA1;
    pack12(user + 13, 2001, 2002);
    pack12(user + 16, 1401, 1402);
    pack12(user + 19, 1301, 1302);
    switch1_parse_cal(&c, factory, user);
    CHECK(c.left.neutral_x == 2101);
    CHECK(c.right.neutral_x == 2001 && c.right.min_y == 1402 && c.right.max_x == 1301);

    /* nothing readable: usable defaults, not zeros */
    switch1_parse_cal(&c, NULL, NULL);
    CHECK(c.left.neutral_x == 2048 && c.right.neutral_y == 2048);
    CHECK(c.left.max_x == 1433 && c.left.min_y == 1433 && c.right.max_y == 1433);
    memset(factory, 0xFF, sizeof factory);
    switch1_parse_cal(&c, factory, user);
    CHECK(c.left.neutral_x == 2048 && c.left.max_y == 1433 && c.right.neutral_x == 2001);
}

static void test_switch1_packets(void)
{
    static const UCHAR lights[] = {0x01, 0x05, 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40, 0x30, 0x0F};
    static const UCHAR addr[] = {0x3D, 0x60, 0x00, 0x00, 0x12};
    UCHAR out[64], arg = 0x0F, in[64] = {0};

    memset(out, 0xEE, sizeof out);
    switch1_command(out, sizeof out, 0x15, SW1_SET_LIGHTS, &arg, 1); /* the counter is 4 bits */
    CHECK(memcmp(out, lights, sizeof lights) == 0);
    for (size_t i = sizeof lights; i < sizeof out; i++)
        CHECK(out[i] == 0);

    /* the reply must be for the same command, acknowledged, and for a read: the same address and size */
    in[0] = REPORT_SW1_REPLY;
    in[13] = 0x90;
    in[14] = SW1_READ_FLASH;
    memcpy(in + 15, addr, sizeof addr);
    CHECK(switch1_is_reply(in, sizeof in, SW1_READ_FLASH, addr));
    CHECK(!switch1_is_reply(in, sizeof in, SW1_SET_LIGHTS, &arg));
    CHECK(!switch1_is_reply(in, 20, SW1_READ_FLASH, addr));
    in[15] = 0x10;
    CHECK(!switch1_is_reply(in, sizeof in, SW1_READ_FLASH, addr));
    in[15] = 0x3D;
    in[13] = 0x00;
    CHECK(!switch1_is_reply(in, sizeof in, SW1_READ_FLASH, addr));
    in[13] = 0x80;
    in[14] = SW1_SET_LIGHTS;
    CHECK(switch1_is_reply(in, sizeof in, SW1_SET_LIGHTS, &arg));
    in[0] = REPORT_SW1_FULL;
    CHECK(!switch1_is_reply(in, sizeof in, SW1_SET_LIGHTS, &arg));
}

/* A pretend Switch 1 Pro Controller on the other end of a pipe. It answers nothing but USB setup until the
   handshake, loses the first memory read, and mixes input reports in between its answers. */
typedef struct {
    HANDLE pipe;
    int silent, handshaken, usb_only, reads, lights;
    UCHAR report_mode, seq[64];
    int nseq;
} FakePad;

static void fake_send(FakePad *f, const UCHAR out[64])
{
    DWORD n;
    WriteFile(f->pipe, out, 64, &n, NULL);
}

static DWORD WINAPI fake_pad(LPVOID arg)
{
    FakePad *f = arg;
    UCHAR in[64], out[64];
    DWORD n;

    ConnectNamedPipe(f->pipe, NULL);
    while (ReadFile(f->pipe, in, sizeof in, &n, NULL) && n == sizeof in) {
        UCHAR cmd = in[0] == 0x80 ? in[1] : in[10];
        if (f->nseq < (int)sizeof f->seq)
            f->seq[f->nseq++] = in[0] == 0x80 ? (UCHAR)(0x80 | cmd) : cmd;
        if (f->silent)
            continue;
        memset(out, 0, sizeof out);
        if (in[0] == 0x80) {
            f->handshaken |= cmd == 0x02;
            f->usb_only |= cmd == 0x04;
            out[0] = 0x81;
            out[1] = cmd;
            if (cmd != 0x04)
                fake_send(f, out);
            continue;
        }
        if (in[0] != 0x01 || !f->handshaken)
            continue;
        out[0] = 0x30;
        fake_send(f, out);
        out[0] = 0x21;
        out[13] = 0x80;
        out[14] = cmd;
        if (cmd == 0x10) {
            if (f->reads++ == 0)
                continue;
            memcpy(out + 15, in + 11, 5);
            memset(out + 20, 0xFF, in[15]);
            if (in[11] == 0x3D && in[12] == 0x60)
                for (int i = 0; i < 6; i++) {
                    out[20 + 3 * i] = 0x00;
                    out[21 + 3 * i] = 0x06;
                    out[22 + 3 * i] = 0x60;
                } /* every number is 0x600 = 1536 */
        } else if (cmd == 0x03) {
            f->report_mode = in[11];
        } else if (cmd == 0x30) {
            f->lights = in[11];
        }
        fake_send(f, out);
    }
    return 0;
}

static void run_fake_pad(FakePad *f, int silent, int *init_ok, PadCal *cal)
{
    wchar_t name[64];
    DWORD mode = PIPE_READMODE_MESSAGE;
    HANDLE t;
    Pad p = {1, NULL, 64, 64, 0};

    memset(f, 0, sizeof *f);
    f->silent = silent;
    _snwprintf(name, 64, L"\\\\.\\pipe\\switch2mouse-test-%lu", GetCurrentProcessId());
    f->pipe = CreateNamedPipeW(name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                               1, 8192, 8192, 0, NULL);
    t = CreateThread(NULL, 0, fake_pad, f, 0, NULL);
    p.h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    CHECK(f->pipe != INVALID_HANDLE_VALUE && p.h != INVALID_HANDLE_VALUE);
    SetNamedPipeHandleState(p.h, &mode, NULL, NULL);
    *init_ok = switch1_init(&p, cal);
    if (*init_ok)
        CHECK(pad_led(&p, 0x0F));
    CloseHandle(p.h);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    CloseHandle(t);
    CloseHandle(f->pipe);
}

static void test_switch1_startup(void)
{
    /* handshake, faster, handshake, USB only; user calibration (sent again after the lost one), factory
       calibration; full reports; USB only; lights */
    static const UCHAR want[] = {0x82, 0x83, 0x82, 0x84, 0x10, 0x10, 0x10, 0x03, 0x84, 0x30};
    FakePad f;
    PadCal cal = {{0}, {0}};
    DWORD start;
    int ok;

    run_fake_pad(&f, 0, &ok, &cal);
    CHECK(ok && f.usb_only && f.report_mode == 0x30 && f.lights == 0x0F);
    CHECK(f.nseq == (int)sizeof want && !memcmp(f.seq, want, sizeof want));
    CHECK(cal.left.neutral_x == 1536 && cal.left.max_y == 1536 && cal.right.min_x == 1536);

    /* a controller that never answers: give up quickly and leave the calibration alone */
    cal.left.neutral_x = 77;
    start = GetTickCount();
    run_fake_pad(&f, 1, &ok, &cal);
    CHECK(!ok && cal.left.neutral_x == 77 && GetTickCount() - start < 1000);
}

/* Between two reports of a slow controller the cursor keeps gliding, and stops when the reports do. */
static void test_smooth_motion(void)
{
    static const PadCal cal = {{2048, 2048, 1600, 1600, 1600, 1600}, {2048, 2048, 1600, 1600, 1600, 1600}};
    UCHAR center[12] = {REPORT_PRO}, right[12] = {REPORT_PRO}, scroll[12] = {REPORT_PRO};
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL), timer = tick_timer();
    LARGE_INTEGER f;
    double freq;
    PadState s;
    DWORD start;

    QueryPerformanceFrequency(&f);
    freq = (double)f.QuadPart;
    settings_defaults(&w_cfg);
    pack12(center + 6, 2048, 2048);
    pack12(center + 9, 2048, 2048);
    memcpy(right, center, sizeof right);
    pack12(right + 6, 2048 + 1600, 2048);
    memcpy(scroll, center, sizeof scroll);
    pack12(scroll + 9, 2048, 2048 + 1600);
    CHECK(ready && timer);

    /* stick held right, next report never comes: many small steps at the set speed, then a stop */
    memset(&s, 0, sizeof s);
    memset(&sent, 0, sizeof sent);
    handle_report(&s, right, &cal, freq);
    CHECK(s.moving && sent.moves == 0);
    start = GetTickCount();
    CHECK(!wait_report(ready, timer, &s, right, &cal, freq, start));
    CHECK(sent.moves >= 6);
    CHECK(sent.dx >= DEF_SPEED * 0.03 && sent.dx <= DEF_SPEED * 0.10 && sent.dy == 0);
    CHECK(sent.last - start <= 100 && sent.wheel == 0 && sent.other == 0);

    /* the report is there: take it at once */
    SetEvent(ready);
    memset(&sent, 0, sizeof sent);
    CHECK(wait_report(ready, timer, &s, right, &cal, freq, GetTickCount()) && sent.moves == 0);
    ResetEvent(ready);

    /* scrolling glides too */
    memset(&s, 0, sizeof s);
    memset(&sent, 0, sizeof sent);
    handle_report(&s, scroll, &cal, freq);
    wait_report(ready, timer, &s, scroll, &cal, freq, GetTickCount());
    CHECK(sent.wheel >= DEF_SCROLL_STEP && sent.moves == 0);

    /* nothing in between with the sticks at rest, without a timer (Switch 2), or in controller mode */
    memset(&sent, 0, sizeof sent);
    handle_report(&s, center, &cal, freq);
    CHECK(!s.moving);
    wait_report(ready, timer, &s, center, &cal, freq, GetTickCount());
    CHECK(sent.moves == 0 && sent.wheel == 0);
    memset(&s, 0, sizeof s);
    handle_report(&s, right, &cal, freq);
    wait_report(ready, NULL, &s, right, &cal, freq, GetTickCount());
    CHECK(sent.moves == 0);
    memset(&s, 0, sizeof s);
    handle_report(&s, right, &cal, freq);
    g_mouse_mode = 0;
    wait_report(ready, timer, &s, right, &cal, freq, GetTickCount());
    CHECK(sent.moves == 0 && !s.moving);
    g_mouse_mode = 1;
    CloseHandle(ready);
    CloseHandle(timer);
}

/* Which front windows count as a full-screen game; sizes are from a real 2560x1440 screen. */
static void test_game_window(void)
{
    static const RECT screen = {0, 0, 2560, 1440}, left_screen = {-1920, 0, 0, 1080};
    static const RECT maximized = {-8, -8, 2568, 1400}, over_taskbar = {-8, -8, 2568, 1448}, window = {100, 100, 1380, 820};
    const LONG popup = (LONG)(WS_POPUP | WS_VISIBLE), framed = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
    const LONG own_title_bar = popup | WS_MAXIMIZE | WS_THICKFRAME;
    const QUERY_USER_NOTIFICATION_STATE normal = QUNS_ACCEPTS_NOTIFICATIONS, busy = QUNS_BUSY, d3d = QUNS_RUNNING_D3D_FULL_SCREEN;
    /* each seen full screen on a real PC, except Firefox, Remote Desktop and PowerPoint (names from their files or source) */
    static const wchar_t *others[] = {
        L"Progman", L"WorkerW", L"Windows.UI.Core.CoreWindow", L"XamlExplorerHostIslandWindow",
        L"WindowsScreenSaverClass", L"D3DSaverWndClass", L"Blank Screen Saver",
        L"CabinetWClass", L"CASCADIA_HOSTING_WINDOW_CLASS", L"ConsoleWindowClass", L"WinUIDesktopWin32WindowClass", L"#32770",
        L"Chrome_WidgetWin_1", L"MozillaWindowClass", L"MediaPlayerClassicW", L"SUMATRA_PDF_FRAME", L"Zed::Window",
        L"screenClass", L"TscShellContainerClass",
    };

    CHECK(looks_like_game(L"UnrealWindow", popup, &screen, &screen, busy));
    CHECK(looks_like_game(L"UnrealWindow", popup, &left_screen, &left_screen, busy));
    CHECK(!looks_like_game(L"UnrealWindow", popup, &left_screen, &screen, normal));
    CHECK(!looks_like_game(L"UnrealWindow", framed, &window, &screen, normal));
    CHECK(!looks_like_game(L"UnrealWindow", framed, &maximized, &screen, normal));
    CHECK(!looks_like_game(L"Some app", framed, &over_taskbar, &screen, normal));        /* maximized, taskbar hides itself */
    CHECK(!looks_like_game(L"Some app", own_title_bar, &over_taskbar, &screen, normal)); /* same, with its own title bar */
    CHECK(looks_like_game(L"Old game", framed, &screen, &screen, d3d));
    CHECK(!looks_like_game(L"Some app", framed, &window, &screen, d3d)); /* next to a game on another screen */
    CHECK(!looks_like_game(L"Other saver", popup, &screen, &screen, QUNS_NOT_PRESENT));
    for (size_t i = 0; i < sizeof others / sizeof others[0]; i++) {
        if (looks_like_game(others[i], popup, &screen, &screen, busy) || looks_like_game(others[i], popup, &screen, &screen, d3d))
            printf("taken for a game: %ls\n", others[i]);
        CHECK(!looks_like_game(others[i], popup, &screen, &screen, busy) && !looks_like_game(others[i], popup, &screen, &screen, d3d));
    }
}

/* Real windows that are never shown: a full-screen game, and something that is not one. */
static HWND game_window, other_window;

static void make_windows(void)
{
    WNDCLASSW wc = {0};
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"switch2mouse-test-game";
    RegisterClassW(&wc);
    game_window = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, w, h, NULL, NULL, NULL, NULL);
    other_window = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 50, 50, 400, 300, NULL, NULL, NULL, NULL);
    CHECK(game_window && other_window);
}

/* Looks at the front window a number of times, the way the program's own timer does. */
static void look(HWND w, DWORD pid, int times)
{
    front = w;
    front_pid = pid;
    while (times--)
        wndproc(NULL, WM_TIMER, TIMER_GAME, 0);
}

static void start_auto(int mouse_mode)
{
    settings_defaults(&g_ui_cfg);
    memset(&g_auto, 0, sizeof g_auto);
    memset(&g_known, 0, sizeof g_known);
    g_switched_at = 0;
    g_mouse_mode = mouse_mode;
}

/* The mode follows the game, but a change made by hand wins. */
static void test_auto_mode(void)
{
    enum { GAME = 100, GAME2 = 200, OTHER = 300 };

    start_auto(1);
    look(other_window, OTHER, 30);
    CHECK(g_mouse_mode == 1);
    look(game_window, GAME, 1); /* at once: nothing more may reach the game */
    CHECK(g_mouse_mode == 0);
    look(other_window, OTHER, LEAVE_LOOKS - 1); /* only a moment away from the game: no back and forth */
    CHECK(g_mouse_mode == 0);
    look(game_window, GAME, 1);
    look(other_window, OTHER, LEAVE_LOOKS - 1);
    CHECK(g_mouse_mode == 0);
    look(NULL, 0, 100); /* cannot tell, e.g. during a permission prompt: no change */
    CHECK(g_mouse_mode == 0);
    look(other_window, OTHER, 1);
    CHECK(g_mouse_mode == 1);
    look(game_window, GAME, 1); /* back in the same game */
    CHECK(g_mouse_mode == 0);

    g_mouse_mode = 1; /* changed by hand during the game: stays */
    look(game_window, GAME, 50);
    CHECK(g_mouse_mode == 1);
    look(game_window, GAME2, 1); /* straight into another game: that one gets no input */
    CHECK(g_mouse_mode == 0);
    look(other_window, OTHER, LEAVE_LOOKS);
    CHECK(g_mouse_mode == 1);

    look(game_window, GAME, 1); /* straight from one game into the next, and back to mouse mode after both */
    look(game_window, GAME2, 1);
    CHECK(g_mouse_mode == 0);
    look(other_window, OTHER, LEAVE_LOOKS);
    CHECK(g_mouse_mode == 1);

    look(game_window, GAME, 1); /* to mouse mode and to controller mode again by hand: stays after the game */
    g_mouse_mode = 1;
    look(game_window, GAME, 1);
    g_mouse_mode = 0;
    look(game_window, GAME, 1);
    look(other_window, OTHER, 50);
    CHECK(g_mouse_mode == 0);

    start_auto(0); /* already in controller mode before the game: not changed afterwards */
    look(game_window, GAME, 5);
    look(other_window, OTHER, 50);
    CHECK(g_mouse_mode == 0);

    start_auto(1); /* switched off in the settings */
    g_ui_cfg.auto_game = 0;
    look(game_window, GAME, 50);
    CHECK(g_mouse_mode == 1);
    look(other_window, OTHER, 50);
    CHECK(g_mouse_mode == 1);

    start_auto(1); /* switched off during a game: the mode stays as it is */
    look(game_window, GAME, 5);
    g_ui_cfg.auto_game = 0;
    look(game_window, GAME, 5);
    look(other_window, OTHER, 50);
    CHECK(g_mouse_mode == 0);
    start_auto(1);
}

/* No status label over a game, whatever [overlay] and [games] say, and the label is back after the game. */
static void test_no_label_over_game(void)
{
    g_osd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -32000, -32000, 1, 1,
                            NULL, NULL, NULL, NULL);
    CHECK(g_osd != NULL);
    for (int i = 0; i < 4; i++) {
        start_auto(i & 1);
        g_ui_cfg.auto_game = i >> 1;
        g_ui_cfg.overlay = 2;
        osd_refresh(0);
        CHECK(IsWindowVisible(g_osd));
        look(game_window, 100, 1);
        CHECK(!IsWindowVisible(g_osd));
        osd_refresh(1); /* the mode is changed during the game */
        CHECK(!IsWindowVisible(g_osd));
        look(other_window, 300, LEAVE_LOOKS);
        CHECK(IsWindowVisible(g_osd));
    }
    g_ui_cfg.overlay = 1;
    osd_refresh(1); /* just popped up when the game starts */
    CHECK(IsWindowVisible(g_osd));
    look(game_window, 100, 1);
    CHECK(!IsWindowVisible(g_osd));
    osd_refresh(1);
    CHECK(!IsWindowVisible(g_osd));
    DestroyWindow(g_osd);
    g_osd = NULL;
    start_auto(1);
}

static void run_program(DWORD pid, DWORD parent, const wchar_t *name)
{
    programs[nprograms].pid = pid;
    programs[nprograms].parent = parent;
    programs[nprograms++].name = name;
}

static void set_value(const wchar_t *key, const wchar_t *name, DWORD type, const void *data, DWORD size)
{
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, key, name, type, data, size) == ERROR_SUCCESS);
}

static int taken_for_game(HWND w, DWORD pid)
{
    start_auto(1);
    look(w, pid, 1);
    return !g_mouse_mode;
}

/* Games in a window or built on a browser, known from Windows' and Steam's own records. The records are under a
   throwaway key here. */
static void test_known_games(void)
{
    enum { EXPLORER = 12, DOLPHIN = 20, NOTEPAD = 24, STEAM = 40, STEAM_UI = 44, LAUNCHER = 48, STEAM_GAME = 52, LOOP = 56 };
    static const wchar_t dolphin[] = L"C:\\Games\\Dolphin-x64\\Dolphin.exe";
    static const wchar_t steam_key[] = L"Software\\switch2mouse-test\\Steam";
    const DWORD app = 620, none = 0;
    WNDCLASSW wc = {0};
    HWND browser_window;

    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\switch2mouse-test");
    g_games_key = L"Software\\switch2mouse-test\\Games";
    g_steam_key = steam_key;
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"Chrome_WidgetWin_1";
    RegisterClassW(&wc);
    browser_window = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                                     GetSystemMetrics(SM_CYSCREEN), NULL, NULL, NULL, NULL);
    CHECK(browser_window != NULL);

    nprograms = 0;
    run_program(4, 0, L"System");
    run_program(EXPLORER, 8, L"explorer.exe"); /* 8 is gone */
    run_program(DOLPHIN, EXPLORER, L"dolphin.exe");
    run_program(NOTEPAD, EXPLORER, L"notepad.exe");
    run_program(STEAM, EXPLORER, L"steam.exe");
    run_program(STEAM_UI, STEAM, L"steamwebhelper.exe");
    run_program(LAUNCHER, STEAM, L"launcher.exe");
    run_program(STEAM_GAME, LAUNCHER, L"nw.exe");
    run_program(LOOP, LOOP, L"loop.exe"); /* its parent's number was used again */

    CHECK(!taken_for_game(other_window, DOLPHIN)); /* no records at all */
    set_value(L"Software\\switch2mouse-test\\Games\\one", L"Type", REG_DWORD, &app, sizeof app); /* no path: never run here */
    set_value(L"Software\\switch2mouse-test\\Games\\two", L"MatchedExeFullPath", REG_SZ, dolphin, sizeof dolphin);
    CHECK(taken_for_game(other_window, DOLPHIN));
    CHECK(!taken_for_game(other_window, NOTEPAD));
    CHECK(!taken_for_game(other_window, 1000)); /* not in the list of programs */
    look(other_window, NOTEPAD, 1);
    look(other_window, DOLPHIN, 1); /* straight after another program */
    CHECK(g_mouse_mode == 0);

    CHECK(!taken_for_game(other_window, STEAM_GAME)); /* Steam says nothing yet */
    set_value(steam_key, L"RunningAppID", REG_DWORD, &none, sizeof none);
    CHECK(!taken_for_game(other_window, STEAM_GAME));
    set_value(steam_key, L"RunningAppID", REG_DWORD, &app, sizeof app);
    CHECK(taken_for_game(other_window, STEAM_GAME) && taken_for_game(other_window, LAUNCHER));
    CHECK(taken_for_game(browser_window, STEAM_GAME));
    CHECK(!taken_for_game(browser_window, NOTEPAD));
    CHECK(!taken_for_game(other_window, STEAM) && !taken_for_game(other_window, STEAM_UI));
    CHECK(!taken_for_game(other_window, EXPLORER) && !taken_for_game(other_window, LOOP));

    set_value(steam_key, L"RunningAppID", REG_DWORD, &none, sizeof none); /* recorded a moment after the window opens */
    CHECK(!taken_for_game(other_window, STEAM_GAME));
    set_value(steam_key, L"RunningAppID", REG_DWORD, &app, sizeof app);
    g_known.at -= KNOWN_MS;
    look(other_window, STEAM_GAME, 1);
    CHECK(g_mouse_mode == 0);

    for (int i = 0; i < nprograms; i++)
        if (programs[i].pid == LAUNCHER)
            programs[i].pid = 1000; /* the launcher closes; nothing leads from the game to Steam any more */
    g_known.at -= KNOWN_MS;
    look(other_window, STEAM_GAME, LEAVE_LOOKS + 2);
    CHECK(g_mouse_mode == 0 && g_auto.game == STEAM_GAME);
    look(other_window, NOTEPAD, LEAVE_LOOKS); /* away and back */
    CHECK(g_mouse_mode == 1);
    look(other_window, STEAM_GAME, 1);
    CHECK(g_mouse_mode == 0);
    for (int i = 0; i < nprograms; i++)
        if (programs[i].pid == STEAM_GAME)
            programs[i].name = L"paint.exe"; /* the game has closed and another program got its number */
    look(other_window, NOTEPAD, LEAVE_LOOKS);
    look(other_window, STEAM_GAME, 1);
    CHECK(g_mouse_mode == 1);

    DestroyWindow(browser_window);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\switch2mouse-test");
    nprograms = 0;
    start_auto(1);
}

/* The toggle button right after the mode changed by itself is a habit, and would undo it. */
static void press_toggle(void)
{
    static const PadCal cal = {{2048, 2048, 1600, 1600, 1600, 1600}, {2048, 2048, 1600, 1600, 1600, 1600}};
    UCHAR report[12] = {REPORT_PRO};
    PadState s;

    memset(&s, 0, sizeof s);
    pack12(report + 6, 2048, 2048);
    pack12(report + 9, 2048, 2048);
    report[BTN_CAPTURE >> 8] |= BTN_CAPTURE & 0xFF;
    handle_report(&s, report, &cal, 1e7);
}

static void test_toggle_habit(void)
{
    settings_defaults(&w_cfg);
    start_auto(1);
    press_toggle(); /* nothing happened by itself yet */
    CHECK(g_mouse_mode == 0);
    press_toggle();
    CHECK(g_mouse_mode == 1);

    look(game_window, 100, 1);
    press_toggle();
    CHECK(g_mouse_mode == 0); /* still controller mode */
    g_switched_at -= HABIT_MS;
    press_toggle();
    CHECK(g_mouse_mode == 1); /* later it counts */

    start_auto(0); /* in controller mode before the game already */
    look(game_window, 100, 1);
    press_toggle();
    CHECK(g_mouse_mode == 0);

    start_auto(1); /* the same when the game closes */
    look(game_window, 100, 1);
    g_switched_at -= HABIT_MS;
    look(other_window, 300, LEAVE_LOOKS);
    press_toggle();
    CHECK(g_mouse_mode == 1);

    start_auto(1); /* a click on the tray icon is no habit */
    look(game_window, 100, 1);
    wndproc(NULL, WM_TRAY, 0, WM_LBUTTONUP);
    CHECK(g_mouse_mode == 1);

    start_auto(1); /* nothing changes by itself when that is switched off */
    g_ui_cfg.auto_game = 0;
    look(game_window, 100, 1);
    press_toggle();
    CHECK(g_mouse_mode == 0);
    start_auto(1);
}

static int closes(void)
{
    g_closing_for = NULL;
    quits = 0;
    wndproc(NULL, WM_TIMER, TIMER_ANTI_CHEAT, 0);
    CHECK(!quits == !g_closing_for);
    return quits;
}

/* switch2mouse closes itself when an anti-cheat starts. */
static void test_anti_cheat(void)
{
    static const wchar_t *anti_cheats[] = {
        L"EasyAntiCheat.exe", L"easyanticheat_eos.exe", L"BEService.exe", L"BEService_x64.exe",
        L"EAAntiCheat.GameService.exe", L"vgc.exe", L"faceitclient.exe", L"faceitservice.exe",
    };

    start_auto(1);
    nprograms = 0;
    CHECK(!closes());
    run_program(4, 0, L"System");
    run_program(8, 4, L"vgcore.exe");
    run_program(12, 4, L"My EasyAntiCheat.exe notes.exe");
    CHECK(!closes());
    for (size_t i = 0; i < sizeof anti_cheats / sizeof anti_cheats[0]; i++) {
        nprograms = 3;
        run_program(16, 4, anti_cheats[i]);
        run_program(20, 4, L"game.exe");
        if (!closes()) {
            printf("FAIL not noticed: %ls\n", anti_cheats[i]);
            fails++;
        }
    }
    g_ui_cfg.close_for_anti_cheat = 0;
    CHECK(!closes());
    nprograms = 0;
    start_auto(1);
}

static DWORD WINAPI read_thread(LPVOID pad)
{
    static const PadCal cal = {{2048, 2048, 1600, 1600, 1600, 1600}, {2048, 2048, 1600, 1600, 1600, 1600}};
    read_reports(pad, &cal);
    return 0;
}

/* Sends the same report again and again for a while, as a controller does. */
static void feed(HANDLE pipe, const UCHAR report[64], int ms)
{
    DWORD start = GetTickCount(), n;
    do {
        WriteFile(pipe, report, 64, &n, NULL);
        Sleep(4);
    } while (GetTickCount() - start < (DWORD)ms);
}

/* Presses a button in a report of either controller. */
static void press(UCHAR *report, int btn)
{
    if (report[0] == REPORT_PRO) {
        report[btn >> 8] |= (UCHAR)(btn & 0xFF);
        return;
    }
    for (size_t i = 0; i < sizeof UNIFIED_BUTTONS / sizeof UNIFIED_BUTTONS[0]; i++)
        if (UNIFIED_BUTTONS[i].btn == btn)
            report[UNIFIED_BUTTONS[i].byte - 2] |= UNIFIED_BUTTONS[i].bit;
}

/* The real reading loop with a pretend controller: in controller mode nothing is sent, and nothing stays held.
   Once with Switch 2 reports, once with Switch 1 reports and the steps in between. */
static void test_input_stops(int model)
{
    static const wchar_t name[] = L"\\\\.\\pipe\\switch2mouse-test-reports";
    UCHAR rest[64] = {model == 1 ? REPORT_SW1_FULL : REPORT_PRO}, hold[64], all[64], capture[64];
    HANDLE pipe, thread;
    Pad pad;
    int moves, wheel;

    pack12(rest + 6, 2048, 2048);
    pack12(rest + 9, 2048, 2048);
    memcpy(capture, rest, sizeof rest);
    press(capture, BTN_CAPTURE);
    memcpy(hold, rest, sizeof rest); /* B held, cursor and scrolling at full speed */
    press(hold, BTN_B);
    pack12(hold + 6, 2048 + 1600, 2048);
    pack12(hold + 9, 2048, 2048 + 1600);
    memcpy(all, hold, sizeof hold);
    press(all, BTN_A);
    press(all, BTN_R);

    settings_defaults(&w_cfg);
    w_cfg.toggle_sound = 0;
    g_mouse_mode = 1;
    memset(&sent, 0, sizeof sent);
    memset(&pad, 0, sizeof pad);
    pipe = CreateNamedPipeW(name, PIPE_ACCESS_OUTBOUND, PIPE_TYPE_MESSAGE | PIPE_WAIT, 1, 4096, 4096, 0, NULL);
    pad.h = CreateFileW(name, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    CHECK(pipe != INVALID_HANDLE_VALUE && pad.h != INVALID_HANDLE_VALUE);
    pad.model = model == 1; /* not 2: that would set the lights of a real controller */
    pad.inlen = 64;
    thread = CreateThread(NULL, 0, read_thread, &pad, 0, NULL);

    feed(pipe, hold, 150);
    CHECK(sent.downs == 1 && sent.ups == 0 && sent.moves > 5 && sent.wheel > 0);

    g_mouse_mode = 0; /* as when a game comes to the front */
    feed(pipe, hold, 100);
    CHECK(sent.downs == 1 && sent.ups == 1); /* B is let go, once */
    moves = sent.moves;
    wheel = sent.wheel;
    feed(pipe, all, 150);
    CHECK(sent.moves == moves && sent.wheel == wheel && sent.downs == 1 && sent.ups == 1);

    g_mouse_mode = 1; /* and back, with B still held: that is not a new click */
    feed(pipe, hold, 150);
    CHECK(sent.moves > moves && sent.wheel > wheel && sent.downs == 1 && sent.ups == 1);

    feed(pipe, rest, 50);
    feed(pipe, capture, 50); /* the toggle button still works both ways */
    CHECK(g_mouse_mode == 0);
    feed(pipe, rest, 50);
    feed(pipe, capture, 50);
    CHECK(g_mouse_mode == 1 && sent.downs == 1 && sent.ups == 1);

    feed(pipe, rest, 50);
    feed(pipe, hold, 50);
    CHECK(sent.downs == 2 && sent.ups == 1);
    g_quit = 1; /* closing with B still held lets go of it */
    feed(pipe, hold, 20);
    CHECK(WaitForSingleObject(thread, 2000) == WAIT_OBJECT_0);
    CHECK(sent.downs == 2 && sent.ups == 2);
    g_quit = 0;
    g_connected = 0;
    CloseHandle(thread);
    CloseHandle(pad.h);
    CloseHandle(pipe);
}

static void test_games_setting(void)
{
    static const char off[] = "[games]\nauto_controller_mode = 0\nclose_for_anti_cheat = 0\n";
    static const char bad[] = "[games]\nauto_controller_mode = maybe\nsomething = 1\nclose_for_anti_cheat = 2\n";
    Settings s;
    char err[1024];

    use_file(L"switch2mouse-test-games.ini");
    DeleteFileW(g_ini);
    settings_load(&s, err, sizeof err);
    CHECK(s.auto_game == 1 && s.close_for_anti_cheat == 1); /* on unless switched off, also with an older settings file */
    write_bytes(off, sizeof off - 1);
    settings_load(&s, err, sizeof err);
    CHECK(s.auto_game == 0 && s.close_for_anti_cheat == 0 && err[0] == 0);
    write_bytes(bad, sizeof bad - 1);
    settings_load(&s, err, sizeof err);
    CHECK(s.auto_game == 1 && s.close_for_anti_cheat == 1);
    CHECK(strstr(err, "line 2:") && strstr(err, "line 3:") && strstr(err, "line 4:"));
    DeleteFileW(g_ini);
}

/* Start at sign-in, pointed at a throwaway key under HKCU\Software\switch2mouse-test, never at the real
   Run key. The key is deleted again afterwards. */
static void test_autostart(void)
{
    static const BYTE disabled[12] = {0x03}, enabled[12] = {0x02};
    wchar_t value[MAX_PATH + 4], exe[MAX_PATH];
    DWORD size = sizeof value;
    size_t n;
    HKEY k;

    g_run_key = L"Software\\switch2mouse-test\\Run";
    g_approved_key = L"Software\\switch2mouse-test\\StartupApproved";
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\switch2mouse-test");
    CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, g_run_key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS);
    RegCloseKey(k);

    CHECK(!autostart_get());
    CHECK(autostart_set(0) && !autostart_get()); /* turning off when already off is fine */
    CHECK(autostart_set(1) && autostart_get());

    /* the entry is this exe's path in quotes */
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    n = wcslen(exe);
    CHECK(RegGetValueW(HKEY_CURRENT_USER, g_run_key, RUN_VALUE, RRF_RT_REG_SZ, NULL, value, &size) == ERROR_SUCCESS);
    CHECK(value[0] == L'"' && !wcsncmp(value + 1, exe, n) && !wcscmp(value + 1 + n, L"\""));

    /* switched off in Windows Settings: the Run value stays and StartupApproved marks it */
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, g_approved_key, RUN_VALUE, REG_BINARY, disabled, sizeof disabled) ==
          ERROR_SUCCESS);
    CHECK(!autostart_get());
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, g_approved_key, RUN_VALUE, REG_BINARY, enabled, sizeof enabled) ==
          ERROR_SUCCESS);
    CHECK(autostart_get());

    /* ticking it in the tray after Windows switched it off turns it on again */
    RegSetKeyValueW(HKEY_CURRENT_USER, g_approved_key, RUN_VALUE, REG_BINARY, disabled, sizeof disabled);
    CHECK(autostart_set(1) && autostart_get());

    CHECK(autostart_set(0) && !autostart_get());
    CHECK(RegGetValueW(HKEY_CURRENT_USER, g_run_key, RUN_VALUE, RRF_RT_ANY, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\switch2mouse-test");
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: test_settings <path to switch2mouse.ini>\n");
        return 2;
    }
    GetTempPathW(MAX_PATH, tmpdir);
    test_parse_action();
    test_missing_file();
    test_shipped_file(argv[1]);
    test_bad_file();
    test_encodings();
    test_overlay_and_sound();
    test_unified_report();
    test_switch1_report();
    test_switch1_calibration();
    test_switch1_packets();
    test_switch1_startup();
    test_smooth_motion();
    make_windows();
    test_game_window();
    test_auto_mode();
    test_no_label_over_game();
    test_known_games();
    test_toggle_habit();
    test_anti_cheat();
    test_input_stops(2);
    test_input_stops(1);
    test_games_setting();
    test_autostart();
    printf(fails ? "%d check(s) FAILED\n" : "all checks passed\n", fails);
    return fails != 0;
}

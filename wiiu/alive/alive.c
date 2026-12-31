/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Runs inside the Wii system software (IOS) while a Wii game is played, and tells the server every
 * 30 seconds that the console is still on. No plugin runs in Wii mode.
 * It is only in memory, and never touches the game. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define SECOND 1000000
#define FIRST_WAIT (20 * SECOND) /* let the game start first */
#define INTERVAL (30 * SECOND)
#define LOOK (2 * SECOND)   /* between looks whether another app runs */
#define RETRY (3 * SECOND)  /* when the network was not ready for an app */

/* Filled in by src/wii_alive.cpp */
struct config {
    char magic[8];
    char host[56];
    char request[192];
    u32 mode; /* insert.c and reload.c set these */
    u32 ios, count; /* only with MODE_LOADER */
};
enum { MODE_GAME, MODE_GAMECUBE, MODE_LOADER };
volatile struct config config __attribute__((aligned(32), section(".data.config"))) = {{'P', 'R', 'P', 'C', 'A', 'L', 'I', 'V'}, "", "", MODE_GAME, 0, 0};

int os_timer_create(int first, int repeat, int queue, int message);
int os_timer_destroy(int timer);
int os_queue_create(void *buffer, int count);
int os_queue_receive(int queue, u32 *message, int flags);
int os_open(const char *path, int mode);
int os_close(int fd);
int os_read(int fd, void *data, u32 size);
int os_ioctl(int fd, u32 command, const void *in, u32 in_size, void *out, u32 out_size);
void os_sync_before_read(const void *data, u32 size);
int os_ioctlv(int fd, u32 command, u32 in_count, u32 out_count, void *vectors);
#ifdef ALIVE_LOG
int os_write(int fd, const void *data, u32 size);
void os_sync_after_write(const void *data, u32 size);
#endif

#define SHARED static __attribute__((aligned(32)))

SHARED u32 queue_buffer[8];
SHARED u8 answer[0x460];
SHARED u32 params[16];
SHARED u8 text[256];
SHARED struct {
    const void *data;
    u32 size;
} vectors[4];

static int queue, kd = -1, net = -1, online;
static u32 tenths; /* of a second, since the start */
static u32 title, title_type; /* the lower and the upper half of the ID */
/* The folder of the program, @ and a title, ? when not known, = and the ID of a game, or empty */
static u8 app[41];

static void wait_for(int us)
{
    u32 message;
    const int timer = os_timer_create(us, 0, queue, 1);

    os_queue_receive(queue, &message, 0);
    os_timer_destroy(timer);
    tenths += (u32)us / (SECOND / 10);
}

static u32 copy(u8 *to, const volatile char *from, u32 room)
{
    u32 n = 0;

    while (n + 1 < room && from[n]) {
        to[n] = from[n];
        n++;
    }
    to[n] = 0;
    return n;
}

/* Net calls, numbered as in libogc's network_wii.c */
enum { SO_CLOSE = 3, SO_CONNECT = 4, SO_SENDTO = 13, SO_SOCKET = 15, SO_GETHOSTID = 16, SO_GETHOSTBYNAME = 17, SO_STARTUP = 31 };

enum { STEP_KD = 1, STEP_OPEN, STEP_STARTUP, STEP_ADDRESS, STEP_NAME, STEP_SOCKET, STEP_CONNECT, STEP_SEND, STEP_DONE };
static int result; /* of the step that failed */

#ifdef ALIVE_LOG
/* For finding out what goes wrong on a real console: every step before it is tried, in a file the
 * plugin reads. Nothing more once it worked, and never without end: this is flash memory. */
static char log_path[] = "/shared2/sys/protarpc.bin"; /* .0 to .f in Wii mode, for each IOS */
#define BUSY 0x7FFFFFFF
SHARED u8 log_attributes[0x4C];
SHARED u32 log_words[16];
/* What the network services answered: kd (since when, error, start), ip (since when, error, start),
 * how often kd was busy */
static int seen[8];
#define see(what, value) (seen[what] = (value))
static int log_writes;

static void log_step(int step, int outcome)
{
    int fd;

    if (log_writes >= (step == STEP_DONE ? 1000 : outcome == BUSY ? 30 : 100))
        return;
    if (!log_writes) {
        fd = os_open("/dev/fs", 0);
        if (fd >= 0) {
            copy(log_attributes + 6, log_path, 64);
            log_attributes[70] = log_attributes[71] = log_attributes[72] = 3;
            os_ioctl(fd, 9, log_attributes, 0x4C, 0, 0); /* create; fails when it is there already */
            os_close(fd);
        }
    }
    log_writes++;
    fd = os_open(log_path, 2);
    if (fd >= 0) {
        log_words[0] = step;
        log_words[1] = outcome;
        log_words[2] = log_writes;
        for (u32 i = 0; i < 8; i++)
            log_words[3 + i] = seen[i];
        if (config.mode == MODE_LOADER)
            for (u32 i = 0; i < 12; i++)
                ((u8 *)(log_words + 8))[i] = app[i];
        log_words[11] = tenths / 10;
        log_words[12] = config.ios;
        log_words[13] = config.count;
        log_words[14] = *(volatile u32 *)(config.request + 16); /* a part of the ID */
        log_words[15] = title;
        os_sync_after_write(log_words, 64);
        os_write(fd, log_words, 64);
        os_close(fd);
    }
    if (step == STEP_DONE)
        log_writes = 1000;
}
#define trying(step) log_step(step, BUSY)
#else
#define log_step(step, outcome) (void)(step)
#define trying(step) (void)0
#define see(what, value) (void)0
#endif

/* Asks kd to start the network. Its own answer is in the buffer: -29 is busy, -15 already started */
static int start_kd(void)
{
    int tries, state = 0;

    for (tries = 0; tries < 100; tries++) {
        *(int *)answer = 0;
        state = os_ioctl(kd, 6, 0, 0, answer, 0x20);
        if (!state)
            state = *(int *)answer;
        if (state != -29)
            break;
        see(6, tries + 1);
        wait_for(SECOND / 10);
    }
    return state;
}

/* IOS 9 only knows the first place where the settings of the network were kept. On a Wii U they are
 * only in the later one, and then it does without a network. It can also be given settings: that is
 * in its memory, no file is changed. Newer ones look in both places.
 * settings is in alive.ld, and only there in the old IOSes (give_old in reload.c) */
#define SETTINGS_SIZE 0x1B5C
extern u8 settings[];

static int give_settings(void)
{
    int fd, ncd, got;

    if (config.mode != MODE_LOADER || config.ios != 9)
        return 1;
    ncd = os_open("/dev/net/ncd/manage", 0);
    if (ncd < 0)
        return ncd;
    vectors[0].data = answer;
    vectors[0].size = 32;
    got = os_ioctlv(ncd, 7, 0, 1, vectors); /* its state: 2 is that there are no settings to use */
    if (got || ((u32 *)answer)[1] != 2) {
        os_close(ncd);
        return 1;
    }
    got = fd = os_open("/shared2/sys/net/02/config.dat", 1);
    if (fd >= 0) {
        got = os_read(fd, settings, SETTINGS_SIZE);
        os_close(fd);
    }
    if (got == SETTINGS_SIZE) {
        for (u32 i = 0; i < 3; i++)
            settings[8 + 0x91C * i] &= ~8; /* it refuses settings with this flag */
        vectors[0].data = settings;
        vectors[0].size = SETTINGS_SIZE;
        vectors[1].data = answer;
        vectors[1].size = 32;
        got = os_ioctlv(ncd, 4, 1, 1, vectors);
        if (!got)
            got = *(int *)answer;
    }
    os_close(ncd);
    return got;
}

/* hurry: keep everything open, as it may not open a second time */
static int start_network(int hurry)
{
    int tries;

    trying(STEP_KD);
    give_settings();
    if (kd < 0)
        kd = os_open("/dev/net/kd/request", 0);
    result = kd;
    if (kd >= 0) {
        see(0, tenths);
        result = start_kd();
        see(2, result);
        if (!hurry) {
            os_close(kd);
            kd = -1;
        }
    } else {
        /* Go on without it: the network may be there already */
        see(1, kd);
    }
    /* Starting the sockets now could wait forever. Try again later, as any other program does */
    if (!hurry && result < 0 && result != -15)
        return STEP_KD;
    trying(STEP_OPEN);
    if (net < 0)
        net = os_open("/dev/net/ip/top", 0);
    if (net < 0) {
        see(4, net);
        if (result < 0)
            return STEP_KD;
        result = net;
        return STEP_OPEN;
    }
    see(3, tenths);
    trying(STEP_STARTUP);
    result = os_ioctl(net, SO_STARTUP, 0, 0, 0, 0);
    see(5, result);
    trying(STEP_ADDRESS);
    for (tries = 0; tries < (hurry ? 40 : 15); tries++) {
        if (os_ioctl(net, SO_GETHOSTID, 0, 0, 0, 0)) {
            online = 1;
            return 0;
        }
        wait_for(SECOND);
    }
    return STEP_ADDRESS;
}

/* Which homebrew runs. Nothing in the system knows this, but it is in the memory of the program:
 * - Its interrupt code is at 0x500. Games have Nintendo's there, which always starts the same.
 * - The code of libogc goes on in the program itself, so an address in it tells where that is. An
 *   older program can still be in memory next to it.
 * - Every homebrew program starts with "_arg" and the path it was started from. */
#define MEM1_END 0x01800000
#define MEM2_START 0x10000000
#define MEM2_END 0x13400000
#define PHYSICAL(address) ((address) & 0x3FFFFFFF)
#define ARG 0x5F617267 /* "_arg" */

static u32 word(u32 address)
{
    __asm__("" : "+r"(address)); /* low addresses are real here */
    return *(volatile u32 *)address;
}

static int is_game(void)
{
    os_sync_before_read((void *)0x500, 0x100);
    return word(0x500) == 0x7C9043A6 && word(0x504) == 0x808000C0;
}

static u32 program_code(void)
{
    u32 at, address;

    if (is_game())
        return 0;
    for (at = 0x500; at < 0x5FC; at += 4) {
        const u32 high = word(at), low = word(at + 4), reg = high >> 21 & 31;

        /* lis reg, high; ori reg, reg, low */
        if (high >> 26 == 15 && !(high >> 16 & 31) && low >> 16 == (24 << 10 | reg << 5 | reg)) {
            address = PHYSICAL(high << 16 | (low & 0xFFFF));
            if (address > 0x3000 && address < MEM1_END)
                return address;
        }
    }
    return 0;
}

static int is_plain(u32 c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

static int is_apps(const volatile u8 *from)
{
    return (from[0] | 32) == 'a' && (from[1] | 32) == 'p' && (from[2] | 32) == 'p' && (from[3] | 32) == 's';
}

/* sd:/apps/usbloader_gx/boot.dol is usbloader_gx. That loader cuts /boot.dol off when it starts, so
 * the folder is the one after apps, and only without apps the last one. A path without a device is in
 * the memory of the console, as with the installed file of Priiloader, and says nothing */
static int read_folder(u32 path)
{
    u32 n, i, start = 0, end = 0, apps = 0;
    const volatile u8 *from = (const volatile u8 *)path;

    if ((path < 0x3000 || path > MEM1_END - 256) && (path < MEM2_START || path > MEM2_END - 256))
        return 0;
    os_sync_before_read((void *)(path & ~31), 288);
    if (from[0] == '/' || ((from[0] | 32) == 'n' && (from[1] | 32) == 'a'))
        return 0;
    for (n = 0; n < 255 && from[n]; n++) {
        if (from[n] < ' ')
            return 0;
        if (from[n] == '/' && !apps) {
            start = end;
            end = n;
            if (start && end - start == 5 && is_apps(from + start + 1))
                apps = end;
        }
    }
    if (n < 255 && apps) {
        start = apps;
        for (end = start + 1; end < n && from[end] != '/'; end++)
            ;
        /* sd:/apps/boot.dol has no folder */
        if (end == n && end - start > 4 && from[end - 4] == '.')
            return 0;
    }
    if (n == 255 || !start || end - start < 2)
        return 0;
    for (i = 0; i < sizeof(app) - 1 && start + 1 + i < end; i++)
        app[i] = is_plain(from[start + 1 + i]) ? from[start + 1 + i] : '_';
    app[i] = 0;
    return 1;
}

static int in_wii_menu(void);

static int is_one_of(u32 c, const char *list)
{
    while (*list && *list != (char)c)
        list++;
    return *list != 0;
}

/* Which game runs. The system knows it for what the Wii Menu started. A loader has often restarted
 * the system, or its own channel is still there: then a disc has its ID at the start of the memory. */
static void find_game(void)
{
    const int is_disc = title_type == 0x00010000;
    u32 id[2] = {title, 0}, i, count = 4;

    /* What Nintendo released starts with one of these. Channels, parts of the system, and those of a disc */
    if ((title_type != 0x00010001 && title_type != 0x00010002 && title_type != 0x00010004) ||
        !is_one_of(title >> 24, "CEFHJLMNPQRSWX")) {
        os_sync_before_read((void *)0, 32);
        id[0] = word(0);
        id[1] = word(4);
        count = 6;
        if (word(0x18) != 0x5D1C9EA3 || (is_disc && id[0] != title))
            return;
    }
    for (i = 0; i < count; i++) {
        const u8 c = id[i / 4] >> (24 - 8 * (i % 4));

        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
            return;
        app[1 + i] = c;
    }
    app[1 + count] = 0;
    app[0] = '=';
}

static void find_app(void)
{
    static u32 searched; /* nothing was found for this code: that is a lot of memory to look through again */
    const int menu = in_wii_menu(); /* also finds the title */
    const u32 code = program_code();
    u32 at = code;
    int i;

    app[0] = 0;
    if (!at && !menu) {
        if (is_game())
            find_game();
        return;
    }
    const u32 last = at > 0x803000 ? at - 0x800000 : 0x3000;
    for (at = code == searched ? 0 : at & ~31; at && at >= last; at -= 32) {
        /* A jump over it, and then the magic word, twice when there is a path */
        if (word(at + 4) == ARG && word(at) >> 26 == 18) {
            os_sync_before_read((void *)at, 32);
            if (word(at + 8) == ARG && read_folder(PHYSICAL(word(at + 12))))
                return;
            break;
        }
    }
    if (at < last)
        searched = code;
    /* The Homebrew Channel, for example, has no path */
    if (menu) /* the Wii Menu itself, or something that Priiloader started in its place */
        title = code ? 0 : 2;
    if (title) {
        app[0] = '@';
        for (i = 0; i < 8; i++)
            app[1 + i] = "0123456789abcdef"[title >> (28 - 4 * i) & 15];
        app[9] = 0;
    } else {
        app[0] = '?';
        app[1] = 0;
    }
}

/* The answer holds pointers into the memory of another module: its name is always at 0x10 */
static u32 look_up(void)
{
    const u32 size = copy(text, config.host, sizeof(text)) + 1;
    const u32 base = (u32)answer;
    u32 list, entry;

    result = os_ioctl(net, SO_GETHOSTBYNAME, text, size, answer, sizeof(answer));
    if (result < 0)
        return 0;
    const u32 moved = *(u32 *)answer - (base + 0x10);
    list = *(u32 *)(answer + 12) - moved;
    if (list < base || list > base + sizeof(answer) - 4 || (list & 3))
        return 0;
    entry = *(u32 *)list - moved;
    if (entry < base || entry > base + sizeof(answer) - 4 || (entry & 3))
        return 0;
    return *(u32 *)entry;
}

/* The request, with the program or the game behind the ID when there is one */
static u32 make_request(void)
{
    const u32 id_end = sizeof("GET /wii?alive=") - 1 + 32;
    u32 n = copy(text, config.request, sizeof(text) - sizeof(app) - 5);

    if (!app[0] || n < id_end || text[id_end] != ' ')
        return n;
    n = id_end;
    if (app[0] == '=') {
        n += copy(text + n, "&id", 4);
    } else {
        n += copy(text + n, "&app=", 6);
    }
    n += copy(text + n, (const char *)app, sizeof(app));
    return n + copy(text + n, config.request + id_end, sizeof(text) - n);
}

static int report(void)
{
    int sock, step = STEP_CONNECT;
    u32 address, i;

    trying(STEP_NAME);
    address = look_up();
    if (!address)
        return STEP_NAME;
    trying(STEP_SOCKET);
    params[0] = 2; /* AF_INET, SOCK_STREAM */
    params[1] = 1;
    params[2] = 0;
    sock = os_ioctl(net, SO_SOCKET, params, 12, 0, 0);
    if (sock < 0) {
        result = sock;
        return STEP_SOCKET;
    }
    trying(STEP_CONNECT);
    for (i = 0; i < 9; i++)
        params[i] = 0;
    params[0] = sock;
    params[1] = 1;
    params[2] = 8 << 24 | 2 << 16 | 80; /* length, AF_INET, port */
    params[3] = address;
    result = os_ioctl(net, SO_CONNECT, params, 36, 0, 0);
    if (result >= 0) {
        trying(STEP_SEND);
        vectors[0].data = text;
        vectors[0].size = make_request();
        for (i = 0; i < 10; i++)
            params[i] = 0;
        params[0] = sock;
        vectors[1].data = params;
        vectors[1].size = 40;
        vectors[2].data = 0;
        vectors[2].size = 0;
        result = os_ioctlv(net, SO_SENDTO, 2, 0, vectors);
        step = result > 0 ? STEP_DONE : STEP_SEND;
        /* The answer does not matter, but closing right away could lose the request */
        wait_for(2 * SECOND);
    }
    params[0] = sock;
    os_ioctl(net, SO_CLOSE, params, 4, 0, 0);
    return step;
}

/* The Wii Menu is shown as well, and that ends the status of a game. A program that starts
 * another IOS has no title in there. Priiloader does that for the menu too, but only the menu uses
 * IOS80. The first IOS is the menu's as well, and its number is not known (0). */
static int in_wii_menu(void)
{
    const int menu_ios = config.ios == 80 || !config.ios;
    const int es = os_open("/dev/es", 0);
    int found;

    title = title_type = 0;
    if (es < 0)
        return menu_ios;
    vectors[0].data = answer;
    vectors[0].size = 8;
    ((u32 *)answer)[0] = ((u32 *)answer)[1] = 0;
    found = os_ioctlv(es, 0x20, 0, 1, vectors); /* the title that runs */
    os_close(es);
    if (found >= 0) {
        title_type = ((u32 *)answer)[0];
        title = ((u32 *)answer)[1];
    }
    if (found < 0 || (!((u32 *)answer)[0] && !((u32 *)answer)[1]))
        return menu_ios;
    return ((u32 *)answer)[0] == 1 && ((u32 *)answer)[1] == 2;
}

/* A named app or the Wii Menu, not something unknown. Of the games only those of the Virtual
 * Console: they never use the network */
static int is_named(void)
{
    if (app[0] == '=')
        return !app[5] && title_type == 0x00010001 && is_one_of(app[1], "CEFJLMNPQX");
    return app[0] && app[0] != '?';
}

/* Apps and the Wii Menu can be shown soon, as they do not mind the network. A game has the time to
 * start, and so has what is unknown: that is often a program that only runs for a moment. What was
 * in memory before can still be there, so an app has to be there two times in a row */
static void wait_for_app(void)
{
    u8 before[sizeof(app)];
    u32 i, same;

    before[0] = 0;
    wait_for(LOOK);
    while (tenths < FIRST_WAIT / (SECOND / 10)) {
        find_app();
        same = is_named();
        for (i = 0; i < sizeof(app); i++) {
            if (before[i] != app[i])
                same = 0;
            before[i] = app[i];
            if (!app[i])
                break;
        }
        if (same)
            return;
        wait_for(SECOND);
    }
}

/* Until the next sign, which comes sooner when another app starts */
static void wait_for_change(void)
{
    const u32 end = tenths + INTERVAL / (SECOND / 10), code = program_code();
    u32 now;

    while (tenths < end) {
        wait_for(LOOK);
        now = program_code();
        if (now && now != code) {
            wait_for(LOOK);
            if (program_code() == now)
                return;
        }
    }
}

int main(void)
{
    /* Nintendont takes over the system software soon after its start, and services that are not
     * ready by then stay that way. So with a GameCube game this has to be quick. */
    const int hurry = config.mode == MODE_GAMECUBE;

    queue = os_queue_create(queue_buffer, 8);
    if (queue < 0)
        return 0;
#ifdef ALIVE_LOG
    if (config.mode == MODE_LOADER) {
        log_path[sizeof(log_path) - 4] = "0123456789abcdef"[config.count & 15];
        log_path[sizeof(log_path) - 3] = 0;
    }
    if (!hurry) {
        wait_for((config.mode == MODE_LOADER ? 2 : 5) * SECOND);
        log_step(0, 0); /* it runs */
    }
#endif
    if (config.mode == MODE_LOADER)
        wait_for_app();
    else
        wait_for(hurry ? SECOND : FIRST_WAIT);
    for (;;) {
        if (config.mode == MODE_LOADER) {
#ifdef ALIVE_LOG
            const u32 before = app[0] << 16 | app[1] << 8 | app[2];
            find_app();
            if (log_writes && before != (u32)(app[0] << 16 | app[1] << 8 | app[2]))
                log_writes = 1;
#else
            find_app();
#endif
        }
        int step = online ? 0 : start_network(hurry);

        if (!step)
            step = report();
        log_step(step, result);
        if (step != STEP_DONE) {
            /* A game may have stopped the network, so begin again. With a GameCube game the
             * connection stays open, as it may not open a second time */
            online = 0;
            if (net >= 0 && !hurry) {
                os_close(net);
                net = -1;
            }
        }
        if (step != STEP_DONE && tenths < 600 && (hurry || (config.mode == MODE_LOADER && is_named())))
            wait_for(hurry ? SECOND : RETRY);
        else if (config.mode == MODE_LOADER)
            wait_for_change();
        else
            wait_for(INTERVAL);
    }
}

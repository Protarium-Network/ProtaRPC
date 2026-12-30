/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Runs inside the Wii system software (IOS) while a Wii game from the Wii U Menu is played, and
 * tells the server every 30 seconds that the console is still on. No plugin runs in Wii mode.
 * It is only in memory, and never touches the game. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define SECOND 1000000
#define FIRST_WAIT (20 * SECOND) /* let the game start first */
#define INTERVAL (30 * SECOND)

/* Filled in by src/wii_alive.cpp */
struct config {
    char magic[8];
    char host[56];
    char request[192];
};
volatile struct config config __attribute__((aligned(32), section(".data.config"))) = {{'P', 'R', 'P', 'C', 'A', 'L', 'I', 'V'}, "", ""};

int os_timer_create(int first, int repeat, int queue, int message);
int os_timer_destroy(int timer);
int os_queue_create(void *buffer, int count);
int os_queue_receive(int queue, u32 *message, int flags);
int os_open(const char *path, int mode);
int os_close(int fd);
int os_ioctl(int fd, u32 command, const void *in, u32 in_size, void *out, u32 out_size);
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

static int queue, net = -1;

static void wait_for(int us)
{
    u32 message;
    const int timer = os_timer_create(us, 0, queue, 1);

    os_queue_receive(queue, &message, 0);
    os_timer_destroy(timer);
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
#define LOG_PATH "/shared2/sys/protarpc.bin"
#define BUSY 0x7FFFFFFF
SHARED u8 log_attributes[0x4C];
SHARED u32 log_words[8];
static int log_writes;

static void log_step(int step, int outcome)
{
    int fd;

    if (log_writes >= 60)
        return;
    if (!log_writes) {
        fd = os_open("/dev/fs", 0);
        if (fd >= 0) {
            copy(log_attributes + 6, LOG_PATH, 64);
            log_attributes[70] = log_attributes[71] = log_attributes[72] = 3;
            os_ioctl(fd, 9, log_attributes, 0x4C, 0, 0); /* create; fails when it is there already */
            os_close(fd);
        }
    }
    log_writes++;
    fd = os_open(LOG_PATH, 2);
    if (fd >= 0) {
        log_words[0] = step;
        log_words[1] = outcome;
        log_words[2] = log_writes;
        os_sync_after_write(log_words, 32);
        os_write(fd, log_words, 12);
        os_close(fd);
    }
    if (step == STEP_DONE)
        log_writes = 60;
}
#define trying(step) log_step(step, BUSY)
#else
#define log_step(step, outcome) (void)(step)
#define trying(step) (void)0
#endif

static int start_network(void)
{
    int tries, kd;

    trying(STEP_KD);
    kd = os_open("/dev/net/kd/request", 0);

    if (kd >= 0) {
        /* "Already started" is fine too */
        result = os_ioctl(kd, 6, 0, 0, answer, 0x20);
        os_close(kd);
    } else {
        result = kd;
        return STEP_KD;
    }
    trying(STEP_OPEN);
    net = os_open("/dev/net/ip/top", 0);
    if (net < 0) {
        result = net;
        return STEP_OPEN;
    }
    trying(STEP_STARTUP);
    result = os_ioctl(net, SO_STARTUP, 0, 0, 0, 0);
    trying(STEP_ADDRESS);
    for (tries = 0; tries < 15; tries++) {
        if (os_ioctl(net, SO_GETHOSTID, 0, 0, 0, 0))
            return 0;
        wait_for(SECOND);
    }
    return STEP_ADDRESS;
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
        vectors[0].size = copy(text, config.request, sizeof(text));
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

int main(void)
{
    queue = os_queue_create(queue_buffer, 8);
    if (queue < 0)
        return 0;
#ifdef ALIVE_LOG
    wait_for(5 * SECOND);
    log_step(0, 0); /* it runs */
#endif
    wait_for(FIRST_WAIT);
    for (;;) {
        int step = net < 0 ? start_network() : 0;

        if (!step)
            step = report();
        log_step(step, result);
        if (step != STEP_DONE && net >= 0) {
            /* A game may have stopped the network, so begin again */
            os_close(net);
            net = -1;
        }
        wait_for(INTERVAL);
    }
}

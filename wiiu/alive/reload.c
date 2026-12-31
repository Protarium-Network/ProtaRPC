/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Keeps alive.c running in Wii mode, where every program starts another IOS. Each IOS gives this
 * code to the next one. How that works comes from hook.c of ProMote, by yossariano:
 * https://github.com/yossariano/fakemote-wiiupro (GPL-2.0-or-later)
 *
 *  - boot_entry: called by the boot program, for the first IOS
 *  - pool_entry: called for "make the memory pool". Moves this code to the end of the pool's
 *    memory, and makes the pool that much smaller
 *  - reload_entry: called by the kernel's only way into another IOS. Gives the code to that one
 *  - read_entry: called when the kernel starts a module. Adds the thread of alive.c to one of them
 *
 * With ProMote in an image already, this goes around it: ProMote is called first each time, and
 * its own words stay as they are. An image that is not as expected is left alone; then it ends there.
 *
 * The code does not depend on its address. */
typedef unsigned int u32;
typedef unsigned char u8;

#define POOL 0x138F0000u
#define POOL_SIZE 0x000C0000u
#define KERNEL 0xFFFF0000u
#define ROOM 0x8000u /* taken off the end of the pool: alive.c, and from HOME_AT on this */
#define HOME_AT 0x5000u
#define PROMOTE_POOL 0x80000u /* what ProMote leaves of the pool */
#define PROMOTE_HOME 0x139A4000u
#define PROMOTE_END 0x139B0000u
#define MODE_AT 0x100u /* in the struct config of alive.c, where its data begins */
#define MODE_LOADER 2 /* followed by the IOS and the count */
#define PROCESS 4 /* as insert.c has it */

struct state {
    u32 magic;
    u32 home;
    u32 pool_fn, off_fn, read_fn; /* what the three words were */
    u32 map_fn, mirror_fn;        /* this kernel's */
    u32 version, count;           /* of this IOS, and how many had this code */
    u32 skip;                     /* Nintendont has its own way (insert.c) */
    u32 done, failed;
};
/* As ProMote has it, up to what is needed here */
struct promote {
    u32 magic, count, pool_fn, off_fn, hist[8], read_fn;
};
struct layout { u32 pool_at, pool_fn, off_at, off_fn, read_at, read_fn, map_fn, mirror_fn; };
struct entries { u32 pool, reload, read; struct layout layouts[3]; };

/* As build.sh packs it */
struct payload {
    u32 base, text_len, data_len, data_mem, stack;
    u32 body[];
};

static int is_nintendont(const u32 *at, u32 size, u32 version)
{
    if (version >> 16 != 58)
        return 0;
    for (; size >= 12; size -= 4, at++)
        if (at[0] == 0x49014788 && at[1] == 0x46C0E001 && at[2] == 0x12FFFE00)
            return 1;
    return 0;
}

static int between(u32 value, u32 from, u32 to)
{
    return value >= from && value < to;
}

void give_hook(u32 *image, u32 version, const struct state *me, const struct entries *in, u32 size)
{
    const struct layout *l = in->layouts;
    struct promote *other = 0;
    struct state *next;
    u32 *elf, *ph, *pool = 0, *kern = 0, *to, *from, *pool_word, *off_word, *read_word;
    u32 i, n, len, end, base;

    if (image[0] != 0x10 || image[1] > 0x1000 || (image[1] & 3) || image[2] > 0xA00000 || (image[2] & 3))
        return;
    elf = (u32 *)((u8 *)image + image[0] + image[1]);
    n = elf[11] >> 16;
    if (elf[0] != 0x7F454C46 || elf[7] != 0x34 || n > 32)
        return;
    for (i = 0, ph = elf + 13; i < n; i++, ph += 8) {
        if (ph[0] != 1)
            continue;
        if (ph[2] == POOL)
            pool = ph;
        if (ph[2] == KERNEL)
            kern = ph;
    }
    if (!pool || !kern || pool[3] != POOL || pool[5] != POOL_SIZE || (pool[1] & 3) || (pool[4] & 3) ||
        (kern[1] & 3) || kern[4] < 0x8000 || pool[4] > 0x10000)
        return;
    len = pool[4];
    from = elf + pool[1] / 4;
    end = (image[2] + 31) & ~31u;
    /* The boot program has this code at 0x01200000, behind the first image */
    if (!version && (u32)elf + end + len + size > 0x01200000)
        return;

    /* ProMote puts itself behind the program headers */
    for (i = 0; i < len / 4 && i <= 0x800 / 4; i++)
        if (from[i] == 0x524C484B)
            other = (struct promote *)(from + i);
    if (!other && (pool[1] != 0x34 || len > 0x800))
        return;
    for (i = 0; ; i++, l++) {
        if (i == 3)
            return;
        pool_word = &elf[(kern[1] + l->pool_at - KERNEL) / 4];
        off_word = &elf[(kern[1] + l->off_at - KERNEL) / 4];
        read_word = &elf[(kern[1] + l->read_at - KERNEL) / 4];
        if (!other && *pool_word == l->pool_fn && *off_word == l->off_fn && *read_word == l->read_fn)
            break;
        if (other && other->pool_fn == l->pool_fn && other->off_fn == l->off_fn && other->read_fn == l->read_fn &&
            between(*pool_word, POOL, POOL + len) && between(*off_word, PROMOTE_HOME, PROMOTE_END) &&
            between(*read_word, PROMOTE_HOME, PROMOTE_END))
            break;
    }

    base = POOL + (other ? PROMOTE_POOL : POOL_SIZE) - ROOM;
    /* What is loaded at POOL, with this behind it, goes to the end of the image */
    to = (u32 *)((u8 *)elf + end);
    for (i = 0; i < len / 4; i++)
        to[i] = from[i];
    next = (struct state *)(to + len / 4);
    for (i = 0; i < size / 4; i++)
        ((u32 *)next)[i] = ((const u32 *)me)[i];
    next->home = base + HOME_AT;
    next->pool_fn = l->pool_fn;
    next->off_fn = *off_word;
    next->read_fn = *read_word;
    next->map_fn = l->map_fn;
    next->mirror_fn = l->mirror_fn;
    next->version = version;
    next->count = me->count + 1;
    next->skip = is_nintendont(elf, image[2] & ~3u, version);
    next->done = next->failed = 0;
    /* ProMote's comes first and calls the kernel's: now this, that calls the kernel's */
    if (other)
        ((struct promote *)(to + (u32)((u32 *)other - from)))->pool_fn = POOL + len + in->pool;
    else
        *pool_word = POOL + len + in->pool;
    *off_word = next->home + in->reload;
    *read_word = next->home + in->read;
    pool[1] = end;
    pool[4] = len + size;
    image[2] = end + len + size;
}

/* The kernel's description of a mapping */
struct map { u32 phys, virt, size, domain, access, cached; };

static void clean(u32 at, u32 len)
{
    const u32 end = at + len;

    for (at &= ~31u; at < end; at += 32)
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(at));
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4\n mcr p15, 0, %0, c7, c5, 0" :: "r"(0));
}

static int map(const struct state *s, u32 at, u32 len, u32 access)
{
    struct map m = {at, at, (len + 0xFFF) & ~0xFFFu, 15, access, 1};

    return ((int (*)(struct map *))s->map_fn)(&m);
}

/* As the kernel does after loading a module: the same memory, uncached */
static int mirror(const struct state *s, u32 at, u32 len, u32 access)
{
    struct map m = {at, at | 0x80000000u, (len + 0xFFF) & ~0xFFFu, 15, access, 0};

    return ((int (*)(struct map *))s->mirror_fn)(&m);
}

static u32 start(const struct state *s, const struct payload *p, u32 *note)
{
    const u32 base = s->home - HOME_AT;
    const u32 thread[10] = {0xB, PROCESS, 9, base, 0x7D, 0x20, 0x7E, 0x1000, 0x7F, 0};
    u32 i, *to;

    /* There are two builds of alive.c, for the two places */
    if (p->base != base)
        p = (const struct payload *)((const u8 *)p->body + p->text_len + p->data_len);
    if (p->base != base)
        return 1;
    if (map(s, base, p->text_len, 3) || map(s, base + 0x2000, p->data_mem, 3))
        return 2;
    to = (u32 *)base;
    for (i = 0; i < p->text_len / 4; i++)
        to[i] = p->body[i];
    to = (u32 *)(base + 0x2000);
    for (i = 0; i < p->data_mem / 4; i++)
        to[i] = i < p->data_len / 4 ? p->body[p->text_len / 4 + i] : 0;
    to[MODE_AT / 4] = MODE_LOADER;
    to[MODE_AT / 4 + 1] = s->version >> 16;
    to[MODE_AT / 4 + 2] = s->count;
    clean(base, p->text_len);
    clean(base + 0x2000, p->data_mem);
    if (map(s, base, p->text_len, 2) || mirror(s, base, p->text_len, 2) || mirror(s, base + 0x2000, p->data_mem, 3))
        return 3;
    for (i = 0; i < 10; i++)
        note[13 + i] = thread[i];
    note[22] = p->stack;
    note[1] = 0x50;
    return 0;
}

/* In place of the read of a module's list of threads, the last thing before the kernel starts it.
 * This adds one to the first module. ProMote adds its own to the Bluetooth module: that one is full */
int read_hook(int fd, u32 *note, u32 len, struct state *s, const struct payload *p)
{
    const int n = ((int (*)(int, u32 *, u32))s->read_fn)(fd, note, len);

    if (s->done || s->skip || n != 0x34 || len != 0x34 || note[0] || note[2] != 6 || note[3] != 0xB || note[5] != 9)
        return n;
    if (note[1] == 0x28) {
        s->done = 1;
        s->failed = start(s, p, note);
    }
    clean((u32)s, sizeof(*s));
    return n;
}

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
 * IOS 9 to 22 are older and have all their modules in one image. In those, alive.c and this code are
 * put in the image itself (give_old), as insert.c does for games from the Wii U Menu.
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
#define OLD_POOL 0x134C0000u
#define OLD_ROOM 0xA000u /* and "settings" of alive.c, behind this code */
#define OLD_POOL_AT 0xFFFF0C10u
#define OLD_OFF_AT 0xFFFF12B0u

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
struct entries { u32 pool, reload, read, payload; struct layout layouts[3]; };

/* As build.sh packs it. Behind the body is which of its words are addresses, "moves" of them */
struct payload {
    u32 base, text_len, data_len, data_mem, stack, moves;
    u32 body[];
};
struct ph { u32 type, off, va, pa, fsz, msz, flags, align; };

/* alive.c, made for the address base */
static void put(u32 *text, u32 *data, const struct payload *p, u32 base, u32 version, u32 count)
{
    const u32 words = p->text_len / 4, all = words + p->data_len / 4;
    const unsigned short *move = (const unsigned short *)(p->body + all), *const end = move + p->moves;
    u32 i, value;

    for (i = 0; i < all; i++) {
        value = p->body[i];
        if (move < end && *move == i) {
            value += base - p->base;
            move++;
        }
        if (i < words)
            text[i] = value;
        else
            data[i - words] = value;
    }
    data[MODE_AT / 4] = MODE_LOADER;
    data[MODE_AT / 4 + 1] = version >> 16;
    data[MODE_AT / 4 + 2] = count;
}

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

/* An image with all modules in it. Three segments are added, in memory taken off the end of the pool:
 * code and data of alive.c, and this code; and a thread, at the end of the kernel's list */
static void give_old(u32 *image, u32 *elf, u32 n, u32 version, const struct state *me, const struct entries *in,
                     u32 size)
{
    const u32 base = OLD_POOL + POOL_SIZE - OLD_ROOM;
    const struct payload *p = (const struct payload *)((const u8 *)me + in->payload);
    const u32 thread[10] = {0xB, PROCESS, 9, base, 0x7D, 0x20, 0x7E, 0x1000, 0x7F, p->stack + base - p->base};
    struct ph *ph = (struct ph *)(elf + 13);
    struct state *next;
    u32 *kern = 0, *mapping = 0, *note, *to, *w;
    u32 i, k, notes, list, len, end, text, data, home;

    if (n < 4 || n > 100 || ph[0].type != 6 || ph[1].type != 4 || ph[2].type != 1 || ph[2].va != OLD_POOL ||
        ph[2].pa != OLD_POOL || ph[2].msz != POOL_SIZE || ph[2].off != 0x34 || ph[0].off != 0x34 ||
        ph[0].va != OLD_POOL || ph[0].fsz != 32 * n || ph[1].off != 0x34 + 32 * n || ph[2].fsz != 32 * n + ph[1].fsz)
        return;
    for (i = 3; i < n; i++) {
        /* The headers grow by three, and our memory has to be free */
        if ((ph[i].fsz && ph[i].off < 0x34 + 32 * (n + 3)) || (ph[i].off & 3) ||
            (ph[i].pa < base + OLD_ROOM && ph[i].pa + ph[i].msz > base))
            return;
        if (ph[i].va < KERNEL)
            continue;
        w = elf + ph[i].off / 4;
        if (ph[i].va == KERNEL && ph[i].fsz >= 0x7000)
            kern = w;
        /* The pool in the table of mappings: exactly one */
        for (k = 0; k + 6 <= ph[i].fsz / 4; k++) {
            if (w[k] != OLD_POOL || w[k + 1] != OLD_POOL || w[k + 2] != POOL_SIZE || w[k + 3] != 15 || w[k + 4] != 3)
                continue;
            if (mapping)
                return;
            mapping = &w[k + 2];
        }
    }
    note = elf + ph[1].off / 4;
    notes = ph[1].fsz;
    if (!kern || !mapping || notes > 0x800)
        return;
    for (k = 12; k < notes; k += 40)
        ;
    if (k != notes || note[0] || note[1] != notes - 12 || note[2] != 6)
        return;
    /* "pool(OLD_POOL, 0xC0 << 12)", and "MMU off" of IOS 9 or of 12 to 22 */
    w = kern + (OLD_POOL_AT - KERNEL) / 4;
    to = kern + (OLD_OFF_AT - KERNEL) / 4;
    if (w[0] != 0xD3D321C0 || w[1] != 0x4C500309 || w[2] != 0x484347A0 || (*to != 0xFFFF1F68 && *to != 0xFFFF1F88))
        return;

    list = (image[2] + 31) & ~31u;
    len = 32 * (n + 3) + notes + 40;
    text = (list + len + 31) & ~31u;
    data = text + p->text_len;
    home = data + p->data_len;
    end = home + size;
    /* From here on it is done */
    w[0] = 0xD3D32100 | (POOL_SIZE - OLD_ROOM) >> 12;
    *mapping = POOL_SIZE - OLD_ROOM;
    put(elf + text / 4, elf + data / 4, p, base, version, me->count + 1);
    next = (struct state *)(elf + home / 4);
    for (i = 0; i < size / 4; i++)
        ((u32 *)next)[i] = ((const u32 *)me)[i];
    next->home = base + HOME_AT;
    next->off_fn = *to;
    next->version = version;
    next->count = me->count + 1;
    next->skip = next->done = next->failed = 0;
    *to = next->home + in->reload;

    to = elf + (list + 32 * (n + 3)) / 4;
    for (i = 0; i < notes / 4; i++)
        *to++ = note[i];
    for (i = 0; i < 10; i++)
        *to++ = thread[i];
    elf[(list + 32 * (n + 3)) / 4 + 1] += 40;
    ph[n] = (struct ph){1, text, base, base, p->text_len, p->text_len, 0xF00005, 4};
    ph[n + 1] = (struct ph){1, data, base + 0x2000, base + 0x2000, p->data_len, p->data_mem, 0xF00006, 4};
    ph[n + 2] = (struct ph){1, home, base + HOME_AT, base + HOME_AT, size, OLD_ROOM - HOME_AT, 0xF00006, 4};
    ph[0].off = ph[2].off = list;
    ph[0].fsz = ph[0].msz = 32 * (n + 3);
    ph[1].off = list + 32 * (n + 3);
    ph[1].va = ph[1].pa = OLD_POOL + 32 * (n + 3);
    ph[1].fsz = ph[1].msz = notes + 40;
    ph[2].fsz = len;
    elf[11] += 3 << 16;
    image[2] = end;
    for (i = 0; i < 8 * (n + 3); i++)
        elf[list / 4 + i] = elf[13 + i];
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
    if (elf[0] != 0x7F454C46 || elf[7] != 0x34)
        return;
    if (n > 32) {
        if (version)
            give_old(image, elf, n, version, me, in, size);
        return;
    }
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
    const u32 thread[10] = {0xB, PROCESS, 9, base, 0x7D, 0x20, 0x7E, 0x1000, 0x7F, p->stack + base - p->base};
    u32 i;

    if (map(s, base, p->text_len, 3) || map(s, base + 0x2000, p->data_mem, 3))
        return 2;
    for (i = 0; i < p->data_mem / 4; i++)
        ((u32 *)(base + 0x2000))[i] = 0;
    put((u32 *)base, (u32 *)(base + 0x2000), p, base, s->version, s->count);
    clean(base, p->text_len);
    clean(base + 0x2000, p->data_mem);
    if (map(s, base, p->text_len, 2) || mirror(s, base, p->text_len, 2) || mirror(s, base + 0x2000, p->data_mem, 3))
        return 3;
    for (i = 0; i < 10; i++)
        note[13 + i] = thread[i];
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

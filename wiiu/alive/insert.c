/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Puts alive.c into the IOS of a Wii game from the Wii U Menu (its code/fw.img), in memory.
 * How that IOS is changed comes from vc.c of ProMote, by yossariano:
 * https://github.com/yossariano/fakemote-wiiupro (GPL-2.0-or-later)
 * This one also accepts an image that ProMote has changed already.
 *
 * Everything is checked first: an image that is not as expected starts as it is. The code does not
 * depend on its address. */
typedef unsigned int u32;
typedef unsigned char u8;

#define HEAD 0x138F0000u /* the segment with the headers; its memory becomes the kernel's pool */
#define OH1 0x138B0000u
#define KERNEL 0xFFFF0000u
#define BACKUP 0x13AE0000u /* the kernel's copy of the first contents */
#define POOL_AT 0xFFFF0DE0u
#define AGAIN_AT 0xFFFF0844u
#define ROOM 0x8000u /* taken off the end of the pool */
#define AGAIN_ROOM 0x5000u
#define LIMIT 0x00200000u
#define GAMECUBE_AT 0x100u /* in the struct config of alive.c, where its data begins */

/* As build.sh packs it */
struct payload {
    u32 base, text_len, data_len, data_mem, stack;
    u32 body[];
};
struct ph { u32 type, off, va, pa, fsz, msz, flags, align; };

#define KERNEL_WORD(at) elf[(kern->off + (at) - KERNEL) / 4]

static u32 *piece(u32 *to, u32 at, const u32 *from, u32 bytes)
{
    *to++ = at;
    *to++ = bytes / 4;
    for (; bytes; bytes -= 4)
        *to++ = *from++;
    return to;
}

/* The pool in the kernel's table of mappings: {phys, virt, size, domain, access, cached}.
 * Returns where its size is, or 0 when there is not exactly one */
static u32 *pool_mapping(u32 *elf, const struct ph *ph, u32 n, u32 size, u32 *at)
{
    u32 *found = 0, *w, i, k;

    for (i = 3; i < n; i++) {
        if (ph[i].va < KERNEL || (ph[i].off & 3))
            continue;
        w = elf + ph[i].off / 4;
        for (k = 0; k + 6 <= ph[i].fsz / 4; k++) {
            if (w[k] != HEAD || w[k + 1] != HEAD || w[k + 2] != size || w[k + 3] != 15 || w[k + 4] != 3)
                continue;
            if (found)
                return 0;
            found = &w[k + 2];
            *at = ph[i].va + 4 * (k + 2);
        }
    }
    return found;
}

/* The change to ES that Nintendont needs, as nfs2iso2nfs makes it */
static int for_nintendont(const u32 *at, u32 size)
{
    for (; size >= 12; size -= 4, at++)
        if (at[0] == 0x49014788 && at[1] == 0x46C0E001 && at[2] == 0x12FFFE00)
            return 1;
    return 0;
}

/* again: the piece of insert.S, up to again_end */
void add_alive(u32 *image, const struct payload *all, const u32 *again, const u32 *again_end)
{
    const struct payload *p = all;
    struct ph *ph, *kern = 0, *backup = 0;
    u32 *elf, *pool, *mapping, *note, *to;
    u32 i, k, m, n, size, list, end, len, at, last, rest, data_at, modules = 0, mapping_at = 0, gamecube;

    if (image[0] != 0x10 || image[1] > 0x1000 || (image[1] & 3) || image[2] > LIMIT)
        return;
    elf = (u32 *)((u8 *)image + image[0] + image[1]);
    n = elf[11] >> 16;
    if (elf[0] != 0x7F454C46 || elf[7] != 0x34 || n < 4 || n > 100)
        return;
    ph = (struct ph *)(elf + 13);
    for (i = 3; i < n; i++) {
        if (ph[i].va == KERNEL)
            kern = &ph[i];
        if (ph[i].va == BACKUP)
            backup = &ph[i];
        /* The headers grow by three: nothing else may be there */
        if (ph[i].fsz && ph[i].off < 0x34 + 32 * (n + 3))
            return;
    }
    if (!kern || !backup || ((kern->off | backup->off) & 3) || kern->fsz < 0x7000 ||
        elf[backup->off / 4] != 0x52495245 || ph[0].type != 6 || ph[1].type != 4 || ph[2].type != 1 ||
        ph[2].va != HEAD || ph[2].msz != 0xC0000 || ph[0].off != ph[2].off || ph[0].fsz != 32 * n ||
        ph[1].off != ph[2].off + 32 * n || ph[2].fsz != 32 * n + ph[1].fsz || (ph[1].off & 3))
        return;
    note = elf + ph[1].off / 4;
    m = (ph[1].fsz - 12) / 40;
    if (note[0] || note[1] != 40 * m || ph[1].fsz != 12 + 40 * m || note[2] != 6 || m > 40)
        return;
    for (i = 0; i < m; i++)
        modules += note[3 + 10 * i + 3] == OH1;

    /* "pool(HEAD, size)": movs r1, #size >> 12; ldr r4; lsls r1, #12; ldr r0; blx r4 */
    pool = &KERNEL_WORD(POOL_AT);
    size = (pool[0] >> 16 & 0xFF) << 12;
    if ((pool[0] & 0xFF00FFFF) != 0x21004C9F || pool[1] != 0x0309489B || pool[2] >> 16 != 0x47A0 ||
        KERNEL_WORD(0xFFFF1054) != HEAD || size > 0xC0000 || size < 0x80000)
        return;
    /* There are two builds of alive.c, for a pool of the usual size and for the one ProMote leaves */
    for (i = 0; p->base != HEAD + size - ROOM; i++) {
        if (i == 1)
            return;
        p = (const struct payload *)((const u8 *)p->body + p->text_len + p->data_len);
    }
    data_at = p->base + 0x2000;
    for (i = 3; i < n; i++)
        if (ph[i].pa < p->base + ROOM && ph[i].pa + ph[i].msz > p->base)
            return;
    /* The end of the way in which this kernel starts itself again: ldr r0, =KERNEL; ldr r3; blx r3 */
    if (KERNEL_WORD(0xFFFF07C8) != 0xE7E9481D || KERNEL_WORD(0xFFFF07CC) != 0x4B1D4798 ||
        KERNEL_WORD(0xFFFF0840) != KERNEL || KERNEL_WORD(0xFFFF1BC0) != 0xE1A0F000)
        return;
    mapping = pool_mapping(elf, ph, n, size, &mapping_at);
    if (!mapping || modules != 1)
        return;

    len = 32 * (n + 3) + 12 + 40 * (m + 1);
    end = (image[2] + 31) & ~31u;
    at = (end + len + 31) & ~31u;
    last = at + p->text_len + p->data_len;
    /* again: its code, the address of what was there before, three pieces, the 0 */
    rest = 4 * (u32)(again_end - again) + 4 + len + p->data_len + 4 + 7 * 4;
    if (0x10 + image[1] + last + rest > LIMIT || rest > ROOM - AGAIN_ROOM)
        return;

    gamecube = for_nintendont(elf, image[2] & ~3u);
    /* From here on it is done. alive.c first */
    to = elf + at / 4;
    for (i = 0; i < (p->text_len + p->data_len) / 4; i++)
        to[i] = p->body[i];
    to[(p->text_len + GAMECUBE_AT) / 4] = gamecube;
    /* The new list of modules, with ours right before OH1 */
    list = end + 32 * (n + 3);
    to = elf + list / 4;
    *to++ = 0;
    *to++ = 40 * (m + 1);
    *to++ = 6;
    note += 3;
    for (i = 0; i < m; i++, note += 10) {
        if (note[3] == OH1) {
            *to++ = 0xB;
            *to++ = 4; /* process */
            *to++ = 9;
            *to++ = p->base;
            *to++ = 0x7D;
            *to++ = 0x20; /* a low priority */
            *to++ = 0x7E;
            *to++ = 0x1000;
            *to++ = 0x7F;
            *to++ = p->stack;
        }
        for (k = 0; k < 10; k++)
            *to++ = note[k];
    }
    ph[n] = (struct ph){1, at, p->base, p->base, p->text_len, p->text_len, 0xF00005, 4};
    ph[n + 1] = (struct ph){1, at + p->text_len, data_at, data_at, p->data_len, p->data_mem, 0xF00006, 4};
    /* no owner, so the kernel does not map it */
    ph[n + 2] = (struct ph){1, last, p->base + AGAIN_ROOM, p->base + AGAIN_ROOM, rest, rest, 4, 4};
    ph[0].off = ph[2].off = end;
    ph[0].fsz = ph[0].msz = 32 * (n + 3);
    ph[1].off = list;
    ph[1].va = ph[1].pa = HEAD + 32 * (n + 3);
    ph[1].fsz = ph[1].msz = len - 32 * (n + 3);
    ph[2].fsz = len;
    elf[11] += 3 << 16;
    image[2] = last + rest;
    for (i = 0, to = elf + end / 4; i < 8 * (n + 3); i++)
        to[i] = elf[13 + i];
    pool[0] = 0x21004C9F | (size - ROOM) >> 12 << 16;
    *mapping = size - ROOM;
    /* What to do when it starts again */
    to = elf + last / 4;
    for (i = 0; i < (u32)(again_end - again); i++)
        *to++ = again[i];
    *to++ = KERNEL_WORD(AGAIN_AT);
    to = piece(to, HEAD, elf + end / 4, len);
    to = piece(to, data_at, elf + (at + p->text_len) / 4, p->data_len);
    to = piece(to, mapping_at, mapping, 4);
    *to = 0;
    KERNEL_WORD(AGAIN_AT) = p->base + AGAIN_ROOM;
}

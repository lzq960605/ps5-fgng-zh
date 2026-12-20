/* pack_test.h - the pack generator (core/pack.c: its file, in MOTION's place) against the stand-in game and GPU.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Included by inject_test.c. The pack here is made up (two shaders of four words each, as tests/host/graph_test.c's):
 * the stand-in GPU "runs" a pass by a rule on one word of each image (PK_CELL), so every value an added frame ends
 * with says which images the passes before it read and wrote, in which order, from which frame of the game:
 *   shader A (a block, one image read, one written):  out = in * 3 + 1, plus the block's phase * 3000 where the
 *                                                     target is one of NG's buffers
 *   shader B (two images read, one written):          out = first * 5 + second * 7 + 2
 * The pack, state 0 (state 1: A and B exchanged):
 *   a frame:        the newer frame -> A;  A, B -> C;  the older frame, the newer -> the scratch;  C -> E
 *   an added frame: E -> the added frame
 * E is 17 MiB, so the work memory is cleared over three frames (core/pack.c ZERO_STEP).
 */
#include "../../common/ng_pack.h"

#define PK_CELL 0x40u
#define PK_W 3840u
#define PK_H 2160u

static struct {
    struct ngs_header h;
    struct ngs_binding b[3];
    uint32_t pad[2];
    uint32_t code[4];
} pk_shader_a = {
    .h = { .magic = NGS_MAGIC, .header_bytes = 96, .code_bytes = 16, .wave_size = 32, .workgroup = { 8, 8, 1 },
           .rsrc1 = 0x602c0001, .rsrc2 = 0x00000986, .user_words = 3, .table_user_word = 2, .table_bytes = 96,
           .address32_hi = 2, .binding_count = 3 },
    .b = { { 0, NGS_UNIFORM_BUFFER, 16, 0 }, { 1, NGS_SAMPLED_IMAGE, 48, 16 }, { 2, NGS_STORAGE_IMAGE, 32, 64 } },
    .code = { 0xa0a0a0a0, 0xa1a1a1a1, 0xa2a2a2a2, 0xa3a3a3a3 },
}, pk_shader_b = {
    .h = { .magic = NGS_MAGIC, .header_bytes = 96, .code_bytes = 16, .wave_size = 64, .workgroup = { 16, 16, 1 },
           .rsrc1 = 0x602c0001, .rsrc2 = 0x00000986, .user_words = 1, .table_user_word = 0, .table_bytes = 128,
           .address32_hi = 2, .binding_count = 3 },
    .b = { { 1, NGS_SAMPLED_IMAGE, 48, 0 }, { 2, NGS_SAMPLED_IMAGE, 48, 48 }, { 3, NGS_STORAGE_IMAGE, 32, 96 } },
    .code = { 0xb0b0b0b0, 0xb1b1b1b1, 0xb2b2b2b2, 0xb3b3b3b3 },
};

enum { PK_A, PK_B, PK_C, PK_E, PK_NEWER, PK_ADDED, PK_OLDER, PK_SCRATCH, PK_IMAGES };
#define PK_ROOM_REST 1536u /* core/pack.c ROOM_REST: the command words it keeps free for the rest of the frame */
#define PK_CALLS(passes) (((passes) + 3u) / 4u) /* core/pack.c EMIT_BATCH: its calls of the space function, four passes each */

static uint32_t pk_append(uint8_t *pack, uint32_t *n, const void *data, uint32_t bytes, uint32_t align)
{
    while (*n % align)
        pack[(*n)++] = 0;
    const uint32_t at = *n;
    memcpy(pack + at, data, bytes);
    *n += bytes;
    return at;
}

/* the made-up pack for frames of w x h, as a file. damage: one byte of it changed after its sum was taken */
#define PK_REPEAT_MOST 16u
/* repeat: each frame's list is its four passes this many times over (1: the pack the sessions check value by value;
 * more: a pack with many passes, for the command buffer's room: it never runs) */
static void pk_write(const char *path, uint32_t w, uint32_t h, int damage, uint32_t repeat)
{
    const struct ngp_image images[PK_IMAGES] = {
        [PK_A] = { 256, 144, NGP_RGBA8, NGP_WORK, 0 },   [PK_B] = { 256, 144, NGP_RGBA8, NGP_WORK, 0 },
        [PK_C] = { 64, 36, NGP_R16F, NGP_WORK, 0 },      [PK_E] = { 2048, 1100, NGP_RGBA16F, NGP_WORK, 0 },
        [PK_NEWER] = { (uint16_t)w, (uint16_t)h, NGP_RGBA8, NGP_NEWER, 0 },
        [PK_ADDED] = { (uint16_t)w, (uint16_t)h, NGP_RGBA8, NGP_ADDED, 0 },
        [PK_OLDER] = { (uint16_t)w, (uint16_t)h, NGP_RGBA8, NGP_OLDER, 0 },
        [PK_SCRATCH] = { (uint16_t)w, (uint16_t)h, NGP_RGBA8, NGP_SCRATCH, 0 },
    };
    static const struct ngp_bind binds[] = {
        /* 0 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 0, 0, PK_NEWER, 0 }, { 2, NGP_WRITE, 0, 0, PK_A, 0 },
        /* 1 */ { 1, NGP_READ, 1, 0, PK_A, 0 }, { 2, NGP_READ, 0, 1, PK_B, 0 }, { 3, NGP_WRITE, 0, 0, PK_C, 0 },
        /* 2 */ { 1, NGP_READ, 0, 0, PK_OLDER, 0 }, { 2, NGP_READ, 0, 0, PK_NEWER, 0 }, { 3, NGP_WRITE, 0, 0, PK_SCRATCH, 0 },
        /* 3 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 0, 0, PK_C, 0 }, { 2, NGP_WRITE, 0, 0, PK_E, 0 },
        /* 4 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 0, 0, PK_NEWER, 0 }, { 2, NGP_WRITE, 0, 0, PK_B, 0 },
        /* 5 */ { 1, NGP_READ, 1, 0, PK_B, 0 }, { 2, NGP_READ, 0, 1, PK_A, 0 }, { 3, NGP_WRITE, 0, 0, PK_C, 0 },
        /* 6 */ { 1, NGP_READ, 0, 0, PK_OLDER, 0 }, { 2, NGP_READ, 0, 0, PK_NEWER, 0 }, { 3, NGP_WRITE, 0, 0, PK_SCRATCH, 0 },
        /* 7 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 0, 0, PK_C, 0 }, { 2, NGP_WRITE, 0, 0, PK_E, 0 },
        /* 8 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 1, 0, PK_E, 0 }, { 2, NGP_WRITE, 0, 0, PK_ADDED, 0 },
        /* 9 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 1, 0, PK_E, 0 }, { 2, NGP_WRITE, 0, 0, PK_ADDED, 0 },
    };
    const uint16_t fx = (uint16_t)((w + 15) / 16), fy = (uint16_t)((h + 15) / 16);
    const uint16_t ax = (uint16_t)((w + 7) / 8), ay = (uint16_t)((h + 7) / 8);
    const struct ngp_pass passes[] = {
        { 0, 32, 18, 3, 0 },  { 1, 4, 3, 3, 3 },  { 1, fx, fy, 3, 6 },  { 0, 256, 138, 3, 9 },
        { 0, 32, 18, 3, 12 }, { 1, 4, 3, 3, 15 }, { 1, fx, fy, 3, 18 }, { 0, 256, 138, 3, 21 },
        { 0, ax, ay, 3, 24 }, { 0, ax, ay, 3, 27 },
    };
    struct ngp_pass all[2 * 4 * PK_REPEAT_MOST + 2];
    uint32_t pn = 0;
    for (uint32_t state = 0; state < 2; state++)
        for (uint32_t k = 0; k < repeat && k < PK_REPEAT_MOST; k++)
            for (uint32_t i = 0; i < 4; i++)
                all[pn++] = passes[state * 4 + i];
    all[pn++] = passes[8], all[pn++] = passes[9];
    const uint32_t each = (pn - 2) / 2;
    const struct ngp_list lists[] = {
        { NGP_REAL, 0, 0, 0, each }, { NGP_REAL, 1, 0, each, each }, { NGP_ADDED_LIST, 0, 0, pn - 2, 1 }, { NGP_ADDED_LIST, 1, 0, pn - 1, 1 },
    };
    static const uint8_t block[32] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                                       17, 18, 19, 20, 0x77, 0x77, 0x77, 0x77, 25, 26, 27, 28, 29, 30, 31, 32 };
    static uint8_t pack[0x4000] __attribute__((aligned(16)));
    memset(pack, 0, sizeof pack);
    uint32_t n = sizeof(struct ngp_header);
    struct ngp_header hd = { .magic = NGP_MAGIC, .header_bytes = sizeof hd, .frame_w = w, .frame_h = h, .states = 2, .phase_at = 20 };
    hd.image_count = PK_IMAGES, hd.images_at = pk_append(pack, &n, images, sizeof images, 4);
    struct ngp_shader sh[2];
    sh[0].at = pk_append(pack, &n, &pk_shader_a, sizeof pk_shader_a, 16), sh[0].bytes = sizeof pk_shader_a;
    sh[1].at = pk_append(pack, &n, &pk_shader_b, sizeof pk_shader_b, 16), sh[1].bytes = sizeof pk_shader_b;
    hd.shader_count = 2, hd.shaders_at = pk_append(pack, &n, sh, sizeof sh, 4);
    hd.list_count = 4, hd.lists_at = pk_append(pack, &n, lists, sizeof lists, 4);
    hd.pass_count = pn, hd.passes_at = pk_append(pack, &n, all, pn * (uint32_t)sizeof all[0], 4);
    hd.bind_count = sizeof binds / sizeof binds[0], hd.binds_at = pk_append(pack, &n, binds, sizeof binds, 4);
    hd.block_bytes = sizeof block, hd.block_at = pk_append(pack, &n, block, sizeof block, 4);
    hd.file_bytes = n;
    memcpy(pack, &hd, sizeof hd);
    hd.sum = ngp_sum(pack, n);
    memcpy(pack, &hd, sizeof hd);
    if (damage)
        pack[hd.binds_at + 5] ^= 1;
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(pack, 1, n, f) != n || fclose(f) != 0) {
        printf("cannot write %s\n", path);
        exit(2);
    }
}

/* --- the pack's part of the stand-in GPU --- */

struct pk_seen {
    int shader;
    uint64_t rd[2], wr;
    uint32_t in[2]; /* what it read, when it ran */
    uint32_t gx, gy;
    float phase;
};
static struct pk_seen pk_log[16];
static int pk_n, pk_total, pk_bad, pk_hazards, pk_unflushed;
static int pk_skip; /* passes of a frame that are not kept in pk_log: a pack whose frame list is its four passes several
                     * times over (pk_write's repeat) is checked by the last time, as each time gives the same values */
static uint64_t pk_wrote[32];
static int pk_wrote_n;
static uint64_t pk_work_lo, pk_work_hi, pk_frames[10];
static int pk_frame_n, pk_block_n; /* the session's frames: NG's buffers (pk_block_n of them), then the game's */

static uint32_t pk_cell(uint64_t image)
{
    return *(const uint32_t *)(uintptr_t)(image + PK_CELL);
}

static void pack_wait(void) /* a barrier: what the passes before it wrote is seen from here on */
{
    pk_wrote_n = 0;
}
static void pack_flushed(void)
{
    pk_unflushed = 0;
}

/* an image a pack's table names: one of the session's frames (tiled, the frame's size, 8 bits a channel) or one in
 * the pack's work memory, at a 64 KiB step from its start */
static uint64_t pk_image(const uint32_t *d)
{
    const uint64_t at = (uint64_t)d[0] << 8 | (uint64_t)(d[1] & 0xff) << 40;
    const uint32_t w = ((d[2] & 0xfff) << 2 | d[1] >> 30) + 1, h = (d[2] >> 14 & 0x3fff) + 1;
    int frame = 0;
    for (int i = 0; i < pk_frame_n; i++)
        frame |= pk_frames[i] == at;
    if (frame)
        pk_bad += (d[3] & 0x01f00000) != 0x01b00000 || w != PK_W || h != PK_H || format_of(d) != 56;
    else
        pk_bad += at < pk_work_lo || at >= pk_work_hi || ((at - pk_work_lo) & 0xffff) || (d[3] & 0x01f00000) == 0x01b00000;
    return at;
}

static int pack_gpu(uint64_t code, const uint32_t *user, const uint32_t *groups, const uint32_t *threads)
{
    const uint64_t lo = pack_gpu_at + 0x2a0000, hi = pack_gpu_at + 0x400000;
    pk_total++;
    if (code < lo || code + 16 > hi)
        return -70; /* not in the pack's part of NG's block */
    const uint32_t first = *(const uint32_t *)(uintptr_t)code;
    const int sh = first == 0xa0a0a0a0u ? 0 : first == 0xb0b0b0b0u ? 1 : -1;
    if (sh < 0)
        return -71;
    const uint32_t wg = sh ? 16 : 8;
    if (threads[0] != wg || threads[1] != wg || groups[2] != 1)
        return -72;
    const uint64_t table = 0x200000000ull | user[sh ? 0 : 2];
    if (table < lo || table + (sh ? 128 : 96) > hi)
        return -73;
    pk_bad += pk_unflushed; /* each pass ends with a flush */
    pk_unflushed = 1;
    const uint32_t *const t = (const uint32_t *)(uintptr_t)table;
    struct pk_seen p = { .shader = sh, .gx = groups[0], .gy = groups[1], .phase = -1.0f };
    uint32_t v;
    if (sh == 0) {
        const uint64_t block = t[0] | (uint64_t)(t[1] & 0xffff) << 32;
        if (block < lo || block + 32 > hi || t[2] != 2)
            return -74;
        const uint8_t *const b = (const uint8_t *)(uintptr_t)block;
        for (int i = 0; i < 32; i++)
            pk_bad += (i < 20 || i >= 24) && b[i] != i + 1;
        memcpy(&p.phase, b + 20, 4);
        p.rd[0] = pk_image(t + 4), p.wr = pk_image(t + 16);
        p.in[0] = pk_cell(p.rd[0]);
        v = p.in[0] * 3u + 1u;
        for (int i = 0; i < pk_block_n; i++)
            if (pk_frames[i] == p.wr)
                v += (uint32_t)(p.phase * 3000.0f + 0.5f);
    } else {
        p.rd[0] = pk_image(t), p.rd[1] = pk_image(t + 12), p.wr = pk_image(t + 24);
        p.in[0] = pk_cell(p.rd[0]), p.in[1] = pk_cell(p.rd[1]);
        v = p.in[0] * 5u + p.in[1] * 7u + 2u;
    }
    for (int i = 0; i < pk_wrote_n; i++) /* no pass reads what a pass since the last barrier wrote */
        pk_hazards += p.rd[0] == pk_wrote[i] || (sh && p.rd[1] == pk_wrote[i]);
    if (pk_wrote_n < 32)
        pk_wrote[pk_wrote_n++] = p.wr;
    *(uint32_t *)(uintptr_t)(p.wr + PK_CELL) = v;
    if (pk_n >= pk_skip && pk_n - pk_skip < 16)
        pk_log[pk_n - pk_skip] = p;
    pk_n++;
    return 0;
}

/* --- a session --- */

struct pk_run {
    /* asked */
    uint32_t mode;       /* 0: 30 to 60, four buffers; 1: 40 to 120, six */
    const char *file;    /* the pack's file, or NULL: none */
    int generator;       /* the setting Generator at the start: 0 MOTION (the pack in its place, where its file is), 1 FSR3 */
    int switch_at[3];    /* frames after the game's images were named at which Generator goes to its other value */
    uint64_t free_bytes; /* the game's free direct memory (0: all) */
    uint32_t dcb_words;  /* the game's command buffer (0: 16384) */
    int nop_extra;       /* the game's space function takes this many words more than asked (inject_test.c) */
    uint32_t game_words; /* words of the game's own in the buffer before NG's, and one more every other frame (0: none) */
    uint32_t repeat;     /* the file is a pack with its frame list this many times over (pk_write; 0: once) */
    int grow;            /* 1: the buffer has the game's function for a fresh chunk, as on a console; 2: that function's
                          * argument as on a console, and no function */
    uint32_t grow_arg_off; /* ... with an argument this far from the buffer's context (0: the context, as the game's) */
    uint32_t cb_held;    /* words the game keeps free at each chunk's end */
    uint32_t chunk_words; /* a fresh chunk's size (0: 16384) */
    int dip_at[2], dip_frames; /* frames after the naming from which, dip_frames long, the buffer has dip_words only */
    uint32_t dip_words;
    int dip_every;       /* and after the first dip one such frame every this many (0: none) */
    int run_frames;      /* frames after the naming (0: 700) */
    int hold_at;         /* the frame after the naming from which the GPU is held for ten frames (0: never) */
    /* seen */
    int frames, steady, warm, none, wrong, mixes, warps, held, texts;
    int total, bad, hazards;
    int steady_by_setting[2]; /* frames with added frames of the pack while Generator was MOTION, FSR3 */
    int fsr3_by_setting[2];   /* frames with FSR3's resolve */
    int warps_by_setting[2];
    struct ng_pack_report rep;
    uint64_t gpu_bytes, work_at, work_bytes, released;
    uint32_t gpu_step, state, fail, starts_seen;
    int allocs, maps, unmaps, releases;
    int over;            /* space calls for more words than the command buffer had free */
    int grow_calls, grow_bad; /* fresh chunks asked; ... with another argument than the context, or twice in a frame */
    uint32_t used_most;  /* the most command words of one frame */
};

static uint32_t pk_dcb[16384];
/* the game's command buffer as its flip function gets it on a console: the four pointers the core's struct cb_head
 * has, then the buffer's function for a fresh chunk, that function's argument and the words kept free at the chunk's
 * end (core/pack.c struct grow_cb). The pack's sessions hand the core this one */
static struct pk_cb {
    struct cb_head h;
    uint64_t grow, grow_arg;
    uint32_t held;
} pk_cb;
/* a fresh chunk, as the game's function gives one: the chunk before ends where it is, and the frame goes on in this
 * one. The size asked is not looked at, as the game's function does not look at it */
static uint32_t pk_dcb2[16384], pk_cat[2 * 16384];
static uint32_t *pk_first_end; /* this frame: where the chunk before the fresh one ended (NULL: no fresh chunk) */
static uint32_t pk_chunk_words;
static int pk_grow_calls, pk_grow_bad;
static const struct ng_shared *pk_shared; /* the session's shared block: its report has the free words a frame asks for */
static void pk_grow(struct cb_head *cb, uint64_t words, uint64_t arg)
{
    pk_grow_calls++;
    /* asked with the buffer's own context, once a frame, for the frame's words and the words the game keeps */
    pk_grow_bad += arg + 0x12610u != (uint64_t)(uintptr_t)cb || pk_first_end != NULL || cb != &pk_cb.h ||
                   words != (uint64_t)pk_cb.held + pace_rep(pk_shared)->pack.need;
    pk_first_end = cb->up;
    cb->bottom = cb->up = pk_dcb2;
    cb->top = cb->down = pk_dcb2 + pk_chunk_words;
}

static void pack_session(struct session *t, const char *stub_path, const char *core_path, struct pk_run *r)
{
    static struct ng_launch l;
    memset(&l, 0, sizeof l);
    struct ng_image tiled;
    ng_image_tiled(&tiled, NG_FMT_RGBA8, PK_W, PK_H);
    const uint64_t bytes = (tiled.bytes + 4096 * 4 - 1) / (4096 * 4) * (4096 * 4);
    const uint32_t blocks = r->mode == 1 ? 6 : 4, gens = r->mode == 1 ? 2 : 1;
    const uint32_t dcb_words = r->dcb_words ? r->dcb_words : 16384;
    l.magic = NG_LAUNCH_MAGIC, l.block_bytes = bytes, l.blocks = blocks, l.display_want = blocks >= 6 ? 4 : 2;
    l.expanded = 1, l.expand_calls = 1, l.game_count = 2, l.first_index = 2, l.handle = 2;
    l.attribute[1] = (uint64_t)PK_W << 32, l.attribute[2] = PK_H, l.attribute[4] = 0x8000000022000000ull;
    uint8_t *mem[8];
    pk_frame_n = 0, pk_block_n = (int)blocks;
    for (uint32_t i = 0; i < blocks + 2; i++) {
        mem[i] = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (i < blocks)
            l.block_at[i] = (uint64_t)(uintptr_t)mem[i];
        else
            l.game_buffer[i - blocks] = overlay_into[i - blocks] = (uint64_t)(uintptr_t)mem[i];
        pk_frames[pk_frame_n++] = (uint64_t)(uintptr_t)mem[i];
    }
    gpu_mode = GPU_RIGHT, tile_fault = 0, refuse_extra = 0;
    flip_rate = 1, rate_calls = vblank_waits = queue_now = 0;
    pack_file = r->file;
    pack_gpu_at = 0, map_outside_window = 0;
    nop_extra = r->nop_extra, nop_over = 0, nop_held = r->grow == 1 && !r->grow_arg_off ? r->cb_held : 0;
    pk_skip = r->repeat > 1 ? 4 * ((int)r->repeat - 1) : 0;
    pk_chunk_words = r->chunk_words ? r->chunk_words : 16384, pk_grow_calls = pk_grow_bad = 0;
    start(t, stub_path, core_path);
    pk_shared = t->s;
    t->s->launch_at = (uint64_t)(uintptr_t)&l;
    t->s->stay = 1;
    /* the pacer's block as the loader leaves it (its magic), with no function for a pacer: the core's report is found
     * through it (core/pace.c linked) */
    ((struct ng_pace *)((uint8_t *)t->s + NG_PACE_OFFSET))->magic = NG_PACE_MAGIC;
    t->s->tsc_hz = r->mode == 1 ? 100000000000000ull : 3000000;
    t->s->cfg.enabled = 1, t->s->cfg.queue = 2, t->s->cfg.guard = 1, t->s->cfg.generator = r->generator, t->s->cfg.mode = (int32_t)r->mode;
    t->s->run_mode = r->mode;
    t->s->cfg.fps_counter = 0;
    t->s->cfg_set = 1;
    fake_free = r->free_bytes ? r->free_bytes : ~0ull;
    t->s->fn_avail_direct = (uint64_t)(uintptr_t)fake_avail;
    struct ng_apply *apply = (struct ng_apply *)((uint8_t *)t->s + NG_APPLY_OFFSET);
    memset(apply, 0, sizeof *apply);
    static uint8_t context[0x12700] __attribute__((aligned(16)));
    static uint32_t render_words[256];
    struct { uint32_t *bottom, *top, *up, *down; uint64_t grow, grow_arg; uint32_t held; } *render_cb = (void *)(context + 0x12610);
    for (int i = 0; i < 8; i++)
        motion_words[i] = 0x11110000u + (uint32_t)i;
    motion_words[1] = 0xc1d00000u, motion_words[2] = 63u | 143u << 14;
    blends = warps = motion_passes = 0;
    fsr3_bad = 0, fsr3_resolves = 0, text_in_inputs = 0, f3_start_seen = f3_start_masks_seen = 0;
    pk_n = pk_total = pk_bad = pk_hazards = pk_unflushed = pk_wrote_n = 0;
    pk_work_lo = pk_work_hi = 0;
    int apply_from = -1, known = 0, state = 0, expect_first = 1, switches = 0, shown_wrong = 0;
    int text_before = 0; /* the frame before drew NG's text into the game's frame: the older one is its copy from before */
    uint64_t at[4] = { 0 }; /* A, B, C, E, as the passes named them */
    uint32_t starts = 0;
    for (int i = 0; i < 3000 && (apply_from < 0 || i < apply_from + (r->run_frames ? r->run_frames : 700)); i++) {
        if (apply_from < 0 && t->s->copy == NG_COPY_SHOWING && t->s->show_flips > 20) {
            apply_from = i;
            apply->magic = NG_APPLY_MAGIC;
            apply->words_at[NG_APPLY_MOTION] = 1;
            memcpy((void *)apply->words[NG_APPLY_MOTION], motion_words, 32);
            apply->words_at[NG_APPLY_DEPTH] = 1;
            apply->words[NG_APPLY_DEPTH][0] = 0x22220000u;
        }
        const int n_at = apply_from < 0 ? -1 : i - apply_from;
        if (apply_from >= 0) { /* the game's upscaler, then the core's work on the render thread */
            apply->calls++;
            apply->busy++;
            if (apply->fn_after) {
                render_cb->bottom = render_cb->up = render_words, render_cb->down = render_cb->top = render_words + 256;
                ((void (*)(struct ng_apply *, uint64_t))(uintptr_t)apply->fn_after)(apply, (uint64_t)(uintptr_t)context);
                if (render_cb->up != render_words && gpu_run(render_words, render_cb->up) < 0)
                    fails++;
            }
            apply->busy--;
        }
        if (switches < 3 && r->switch_at[switches] && n_at == r->switch_at[switches]) {
            t->s->cfg.generator = !t->s->cfg.generator, t->s->cfg_set = 1;
            switches++;
        }
        const int holding = r->hold_at && n_at >= r->hold_at && n_at < r->hold_at + 10;
        const int setting = t->s->cfg.generator != 0;
        const uint64_t index = (uint64_t)(i & 1);
        const uint32_t newer = 1000u + (uint32_t)i, older = newer - 1;
        *(uint32_t *)(uintptr_t)(l.game_buffer[index] + PK_CELL) = newer; /* the game draws its frame */
        uint32_t pre[4] = { 0 };
        for (int k = 0; k < 4 && known; k++) /* the pack's work memory may have gone back since */
            known = t->s->motion_base && at[k] >= t->s->motion_base && at[k] < t->s->motion_base + t->s->motion_bytes;
        for (int k = 0; k < 4 && known; k++)
            pre[k] = pk_cell(at[k]);
        flip_n = 0, pk_n = 0, text_n = 0;
        const int blends_was = blends, warps_was = warps, text_was = text_before;
        const uint32_t resolves_was = fsr3_resolves;
        int dip = 0;
        for (int k = 0; k < 2; k++)
            dip |= r->dip_at[k] && n_at >= r->dip_at[k] && n_at < r->dip_at[k] + r->dip_frames;
        dip |= r->dip_every && r->dip_at[0] && n_at > r->dip_at[0] && (n_at - r->dip_at[0]) % r->dip_every == 0;
        const uint32_t words_now = dip ? r->dip_words : dcb_words;
        pk_cb.h = (struct cb_head){ pk_dcb, pk_dcb + words_now, pk_dcb, pk_dcb + words_now };
        pk_cb.grow = r->grow == 1 ? (uint64_t)(uintptr_t)pk_grow : 0;
        pk_cb.grow_arg = r->grow ? (uint64_t)(uintptr_t)&pk_cb - 0x12610u + r->grow_arg_off : 0;
        pk_cb.held = r->cb_held;
        pk_first_end = NULL;
        for (uint32_t k = 0; k < (r->game_words ? r->game_words + ((uint32_t)i & 1u) : 0u); k++)
            *pk_cb.h.up++ = 0xffff1000u; /* as on a console: the buffer is not empty when the game makes its flip */
        t->stub((uint64_t)(uintptr_t)&pk_cb.h, 2, index, 4, 5, 6);
        /* the frame's words: one chunk, or the chunk that was ended and then the fresh one, as the game sends them */
        const uint32_t *run = pk_dcb, *run_end = pk_cb.h.up;
        if (pk_first_end) {
            const size_t n1 = (size_t)(pk_first_end - pk_dcb), n2 = (size_t)(pk_cb.h.up - pk_dcb2);
            memcpy(pk_cat, pk_dcb, n1 * 4);
            memcpy(pk_cat + n1, pk_dcb2, n2 * 4);
            run = pk_cat, run_end = pk_cat + n1 + n2;
        }
        if ((uint32_t)(run_end - run) > r->used_most)
            r->used_most = (uint32_t)(run_end - run);
        if (t->s->state == NG_ST_LOADED && !t->s->go) {
            mprotect((void *)(uintptr_t)t->s->region, t->s->region_bytes, PROT_READ | PROT_WRITE | PROT_EXEC);
            t->s->go = 1;
        }
        pack_gpu_at = t->s->gpu_base;
        if (pack_gpu_at)
            map_outside_window = 1; /* from here on: work memory, out of the shaders' 32-bit reach as on a console */
        pk_work_lo = t->s->motion_base, pk_work_hi = pk_work_lo + t->s->motion_bytes;
        gpu_hold = holding;
        if (run_end != run && gpu_take(run, run_end) < 0)
            fails++;
        if (r->hold_at && n_at == r->hold_at + 9) { /* the GPU catches up: every held frame as it was written */
            gpu_hold = 0;
            r->held = held_count;
            if (gpu_release() != 0)
                fails++;
            pk_n = 0;
        }
        text_before = text_n > 0 && text_into[text_n - 1 < 3 ? text_n - 1 : 3] == l.game_buffer[index];
        r->frames++;
        r->texts += text_was;
        r->mixes += blends != blends_was;
        r->warps += warps != warps_was;
        r->warps_by_setting[setting] += warps != warps_was;
        r->fsr3_by_setting[setting] += fsr3_resolves != resolves_was;
        if (holding) {
            expect_first = 1;
            continue;
        }
        if (!pk_n) {
            r->none++;
            expect_first = 1;
            continue;
        }
        const struct ng_pack_report *const rep = &pace_rep(t->s)->pack;
        if (rep->starts != starts) /* new work memory: its images anew, all zero */
            starts = rep->starts, known = 0, r->starts_seen++;
        const int count = pk_n - pk_skip - 4;
        const struct pk_seen *const p = pk_log;
        uint32_t bad = count != 0 && count != (int)gens; /* bits: which check, for the log */
#define PK_CHECK(bit, cond) bad |= (cond) ? 1u << (bit) : 0u
        if (!bad) {
            if (!known) { /* the first frame of a start is state 1: it writes B, then reads B and A */
                PK_CHECK(1, count != 0);
                at[PK_B] = p[0].wr, at[PK_A] = p[1].rd[1], at[PK_C] = p[1].wr, at[PK_E] = p[3].wr;
                for (int a = 0; a < 4; a++)
                    for (int b = a + 1; b < 4; b++)
                        PK_CHECK(2, at[a] == at[b]);
                known = 1, state = 1;
                memset(pre, 0, sizeof pre); /* cleared memory, or the values below are others */
                /* all of it: fresh memory is 0xcc (fake_map); nothing but this frame's one word an image is set */
                uint64_t set = 0;
                const uint32_t *const w32 = (const uint32_t *)(uintptr_t)t->s->motion_base;
                for (uint64_t k = 0; k < t->s->motion_bytes / 4; k++)
                    set += w32[k] != 0;
                PK_CHECK(21, set > 3 || t->s->motion_bytes != 18u << 20);
            } else {
                PK_CHECK(3, (count == 0) != expect_first);
                state = count == 0 ? 1 : 1 - state;
            }
            const int x = state ? PK_B : PK_A, y = state ? PK_A : PK_B;
            PK_CHECK(4, p[0].shader != 0 || p[1].shader != 1 || p[2].shader != 1 || p[3].shader != 0);
            PK_CHECK(5, p[0].rd[0] != l.game_buffer[index] || p[0].wr != at[x] || p[1].rd[0] != at[x] || p[1].rd[1] != at[y] ||
                            p[1].wr != at[PK_C] || p[3].rd[0] != at[PK_C] || p[3].wr != at[PK_E]);
            PK_CHECK(6, p[0].gx != 32 || p[0].gy != 18 || p[1].gx != 4 || p[1].gy != 3 || p[2].gx != 240 || p[2].gy != 135 ||
                            p[3].gx != 256 || p[3].gy != 138);
            /* the older frame: the game's other buffer, or NG's copy of it from before NG's text went in (core/text.c);
             * either way with the frame before */
            PK_CHECK(7, p[2].rd[0] != (text_was ? l.block_at[2] : l.game_buffer[1 - index]) || p[2].rd[1] != l.game_buffer[index]);
            PK_CHECK(8, p[2].in[0] != older || p[2].in[1] != newer || p[0].in[0] != newer); /* as they were when read */
            const uint32_t vx = newer * 3u + 1u, vc = vx * 5u + pre[y] * 7u + 2u, ve = vc * 3u + 1u;
            const uint32_t vs = older * 5u + newer * 7u + 2u;
            PK_CHECK(9, pk_cell(at[x]) != vx);
            PK_CHECK(10, pk_cell(at[PK_C]) != vc || pk_cell(at[PK_E]) != ve);
            const uint64_t first = flip_n > 0 ? l.block_at[ng_launch_shown((uint32_t)flip_log[0] - 2)] : 0;
            if (count) {
                PK_CHECK(11, flip_n != (int)gens + 1);
                PK_CHECK(12, p[2].wr != first); /* the scratch: the first added frame's buffer */
                for (uint32_t k = 0; k < gens && flip_n == (int)gens + 1; k++) {
                    const uint64_t out = l.block_at[ng_launch_shown((uint32_t)flip_log[k] - 2)];
                    const float phase = gens == 2 ? (float)(k + 1) / 3.0f : 0.5f;
                    PK_CHECK(13, p[4 + k].shader != 0 || p[4 + k].rd[0] != at[PK_E] || p[4 + k].wr != out);
                    PK_CHECK(14, p[4 + k].gx != 480 || p[4 + k].gy != 270);
                    PK_CHECK(15, p[4 + k].phase != phase);
                    PK_CHECK(16, pk_cell(out) != ve * 3u + 1u + (uint32_t)(phase * 3000.0f + 0.5f));
                }
                PK_CHECK(17, blends != blends_was); /* no mix in a frame the pack made */
                r->steady++;
                r->steady_by_setting[setting]++;
            } else {
                /* a first frame: the mix is shown, in one buffer. The scratch is that buffer with one added frame (the
                 * shader's copy of the newer frame lies there then), and the turn's second buffer with two */
                int ours = 0;
                for (uint32_t k = 0; k < blocks; k++)
                    ours |= l.block_at[k] == p[2].wr;
                PK_CHECK(18, flip_n != 2 || blends != blends_was + 1);
                PK_CHECK(19, !ours || (gens == 1) != (p[2].wr == first));
                PK_CHECK(20, pk_cell(p[2].wr) != vs);
                r->warm++;
            }
        }
#undef PK_CHECK
        if (bad && shown_wrong++ < 3)
            printf("  pack frame %d (%d after the naming): wrong, checks %#x; passes %d, state %d, flips %d, first expected %d\n",
                   i, n_at, bad, pk_n, state, flip_n, expect_first);
        r->wrong += bad != 0;
        expect_first = 0;
    }
    r->total = pk_total, r->bad = pk_bad, r->hazards = pk_hazards;
    r->rep = pace_rep(t->s)->pack;
    r->gpu_bytes = t->s->gpu_bytes, r->gpu_step = t->s->gpu_alloc_step;
    r->work_at = t->s->motion_base, r->work_bytes = t->s->motion_bytes;
    /* stop: everything goes back, the pack's work memory with the core's */
    t->s->stop = 1;
    pk_cb.grow = pk_cb.grow_arg = 0, pk_cb.held = 0;
    for (int i = 0; i < 40 && t->s->state != NG_ST_STOPPED; i++) {
        pk_cb.h = (struct cb_head){ pk_dcb, pk_dcb + dcb_words, pk_dcb, pk_dcb + dcb_words };
        t->stub((uint64_t)(uintptr_t)&pk_cb.h, 2, 3, 4, 5, 6);
        if (pk_cb.h.up != pk_dcb && gpu_run(pk_dcb, pk_cb.h.up) < 0)
            fails++;
    }
    r->state = t->s->state, r->fail = t->s->fail;
    r->over = nop_over, nop_extra = 0, nop_held = 0;
    r->grow_calls = pk_grow_calls, r->grow_bad = pk_grow_bad, pk_skip = 0;
    r->allocs = alloc_calls, r->maps = map_calls, r->unmaps = unmap_calls, r->releases = release_calls;
    r->released = released_bytes;
    for (uint32_t i = 0; i < blocks + 2; i++)
        munmap(mem[i], bytes);
    t->s->fn_avail_direct = 0;
    fake_free = ~0ull;
    pack_file = NULL, pack_gpu_at = 0, map_outside_window = 0;
    gpu_hold = 0;
}

static void pk_print(const char *what, const struct pk_run *r)
{
    printf("  pack, %s: frames %d (%d after a frame with text) steady %d (with FSR3 set: %d) first %d none %d wrong %d mixes %d warps %d, FSR3 frames %d (with MOTION set: %d) | "
           "passes %d bad %d hazards %d held %d | state %u why %u detail %d there %u pack %ux%u file %u fixed %u memory %llu "
           "passes %u generated %u first %u restarts %u no_room %u words %u room %u starts %u need %u room_low %u grown %u chunk %u retries %u | "
           "most words a frame %u, space calls past the end %d, fresh chunks %d (wrong %d) | gpu %#llx step %u work %#llx "
           "+%#llx | core %u fail %u, allocs %d releases %d maps %d unmaps %d released %#llx\n",
           what, r->frames, r->texts, r->steady, r->steady_by_setting[1], r->warm, r->none, r->wrong, r->mixes, r->warps,
           r->fsr3_by_setting[1], r->fsr3_by_setting[0], r->total, r->bad, r->hazards, r->held, r->rep.state, r->rep.why, r->rep.detail,
           r->rep.there, r->rep.frame_w, r->rep.frame_h, r->rep.file_bytes, r->rep.fixed_bytes,
           (unsigned long long)r->rep.images_bytes, r->rep.passes, r->rep.generated, r->rep.first, r->rep.restarts,
           r->rep.no_room, r->rep.words, r->rep.room, r->rep.starts, r->rep.need, r->rep.room_low, r->rep.grown, r->rep.chunk,
           r->rep.retries, r->used_most, r->over, r->grow_calls, r->grow_bad,
           (unsigned long long)r->gpu_bytes, r->gpu_step,
           (unsigned long long)r->work_at, (unsigned long long)r->work_bytes, r->state, r->fail, r->allocs, r->releases,
           r->maps, r->unmaps, (unsigned long long)r->released);
}

static void pack_tests(struct session *t, const char *stub_path, const char *core_path)
{
    char good[600], damaged[600], other[600], many[600], three[600];
    snprintf(good, sizeof good, "%s.pack-test.ngp", core_path);
    snprintf(damaged, sizeof damaged, "%s.pack-damaged.ngp", core_path);
    snprintf(other, sizeof other, "%s.pack-1080.ngp", core_path);
    snprintf(many, sizeof many, "%s.pack-many.ngp", core_path);
    pk_write(good, PK_W, PK_H, 0, 1);
    pk_write(damaged, PK_W, PK_H, 1, 1);
    pk_write(other, 1920, 1080, 0, 1);
    pk_write(many, PK_W, PK_H, 0, PK_REPEAT_MOST);
    snprintf(three, sizeof three, "%s.pack-three.ngp", core_path);
    pk_write(three, PK_W, PK_H, 0, 3);
    const int verbose = getenv("NG_PACK_TEST_PRINT") != NULL;
    struct pk_run r, base;

    /* a. no pack file: MOTION, as ever (the usual block, nothing read; every session of the tests before this one runs
     * without the file too, with its own numbers). status says why. The numbers the sessions below are held against */
    base = (struct pk_run){ .mode = 0, .generator = 0 };
    pack_session(t, stub_path, core_path, &base);
    EXPECT(base.total == 0 && base.warps > 600 && base.gpu_bytes == 0x200000 && base.gpu_step == 1 && base.state == NG_ST_STOPPED &&
           base.fail == 0 && base.allocs == base.releases && base.maps == base.unmaps);
    EXPECT(base.rep.state == NG_PACK_UNFIT && base.rep.why == NG_PACK_NO_FILE && base.rep.there == 0 && base.rep.starts == 0 &&
           base.rep.retries == 0);
    if (fails || verbose)
        pk_print("no file, MOTION", &base);

    /* b. the same once more: the same numbers (what the comparisons below rest on) */
    r = (struct pk_run){ .mode = 0, .generator = 0 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.total == 0 && r.warps == base.warps && r.mixes == base.mixes && r.gpu_bytes == 0x200000 && r.gpu_step == 1 &&
           r.allocs == base.allocs && r.maps == base.maps && r.unmaps == base.unmaps && r.releases == base.releases &&
           r.released == base.released && r.work_bytes == base.work_bytes && r.state == NG_ST_STOPPED && r.fail == 0);
    if (fails || verbose)
        pk_print("no file, MOTION, again", &r);

    /* c. the pack, 30 to 60: one added frame a frame of the game, each value as the pack's lists say; a GPU ten frames
     * behind in the middle (the frames it missed are a first frame afterwards, no more) */
    r = (struct pk_run){ .mode = 0, .file = good, .generator = 0, .hold_at = 300 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 600 && r.warm == 2 && r.warps == 0 && r.starts_seen == 1);
    EXPECT(r.gpu_bytes == 0x400000 && r.gpu_step == 16 && r.work_at >= 0x7000000000ull && r.work_bytes == 18u << 20);
    EXPECT(r.rep.state == NG_PACK_ON && r.rep.why == 0 && r.rep.there == 1 && r.rep.frame_w == PK_W && r.rep.frame_h == PK_H &&
           r.rep.images_bytes == 18u << 20 && r.rep.passes == 5 && r.rep.starts == 1 && r.rep.no_room == 0 &&
           r.rep.generated >= (uint32_t)r.steady && r.rep.generated <= (uint32_t)r.steady + 4 && r.rep.restarts == 1 &&
           r.rep.first == 2 && r.rep.words > 100 && r.rep.words < 5 * 83 && r.rep.room > 8000 && r.held == 4);
    /* the room it asks of the command buffer: its passes to the word (what the last frame put), a word for each of
     * its calls of the space function, and core/pack.c's ROOM_REST; no call for more words than the buffer has */
    EXPECT(r.rep.need == r.rep.words + PK_CALLS(5) + PK_ROOM_REST && r.rep.room == 16384 && r.rep.room_low == 16384 && r.over == 0);
    const uint32_t need_one = r.rep.need;
    /* the stop: the larger block and the pack's work memory go back with the core's own */
    EXPECT(r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps &&
           r.released == base.released + 0x200000 + r.work_bytes - base.work_bytes);
    if (fails || verbose)
        pk_print("30 to 60", &r);

    /* d. the pack, 40 to 120: two added frames, at a third and two thirds */
    r = (struct pk_run){ .mode = 1, .file = good, .generator = 0 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 600 && r.warm == 1 && r.warps == 0 && r.rep.passes == 5 &&
           r.rep.state == NG_PACK_ON && r.rep.generated == (uint32_t)r.steady && r.rep.first == 1 && r.rep.restarts == 0 &&
           r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    /* two added frames: the added frame's list counted twice (67 words: a barrier, shader A's dispatch, its flush) */
    EXPECT(r.rep.need == r.rep.words + PK_CALLS(6) + PK_ROOM_REST && r.rep.need == need_one + 67 && r.over == 0);
    if (fails || verbose)
        pk_print("40 to 120", &r);

    /* e. the pack's file there, Generator FSR3 at the start, then MOTION (the pack), FSR3 and MOTION again while the
     * game runs: the other generator's memory goes back before the pack takes its own, and the other way; each start
     * of the pack clears its memory anew; no pass of the pack while Generator is FSR3 */
    r = (struct pk_run){ .mode = 0, .file = good, .generator = 1, .switch_at = { 150, 350, 500 } };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 250 && r.steady_by_setting[1] == 0 &&
           r.warps_by_setting[0] == 0 && r.fsr3_by_setting[0] == 0 && r.starts_seen == 2 && r.rep.starts == 2 && r.warm == 2 &&
           r.rep.state == NG_PACK_ON && r.gpu_bytes == 0x400000 && r.state == NG_ST_STOPPED && r.fail == 0 &&
           r.allocs == r.releases && r.maps == r.unmaps);
    EXPECT(r.warps_by_setting[1] + r.fsr3_by_setting[1] > 200);
    if (fails || verbose)
        pk_print("FSR3, the pack, FSR3, the pack", &r);

    /* f. what cannot run is MOTION, with the reason in the report and no pass of the pack ever */
    static const struct { const char *what; int file; uint64_t free; uint32_t dcb; uint64_t refuse, outside; uint32_t state, why; } no[] = {
        { "a damaged file", 1, 0, 0, 0, 0, NG_PACK_UNFIT, NG_PACK_BAD },
        { "a pack for 1920 x 1080", 2, 0, 0, 0, 0, NG_PACK_UNFIT, NG_PACK_FRAME },
        { "the larger block refused", 0, 0, 0, 0x400000, 0, NG_PACK_UNFIT, NG_PACK_GPU_BLOCK },
        { "the larger block out of reach", 0, 0, 0, 0, 0x400000, NG_PACK_UNFIT, NG_PACK_GPU_BLOCK },
    };
    for (unsigned k = 0; k < sizeof no / sizeof no[0]; k++) {
        r = (struct pk_run){ .mode = 0, .file = no[k].file == 1 ? damaged : no[k].file == 2 ? other : good, .generator = 0,
                             .free_bytes = no[k].free, .dcb_words = no[k].dcb };
        fail_alloc_bytes = no[k].refuse, map_outside_bytes = no[k].outside;
        pack_session(t, stub_path, core_path, &r);
        fail_alloc_bytes = map_outside_bytes = 0;
        const int small = no[k].refuse || no[k].outside;
        /* the larger block refused: its four requests; out of reach: taken, given back, then the usual one */
        /* only a pack that stopped for the command buffer's room tries again by itself */
        EXPECT(r.total == 0 && r.warps == base.warps && r.rep.state == no[k].state && r.rep.why == no[k].why && r.rep.there == 1 &&
               r.rep.starts == 0 && r.rep.retries == 0 && r.gpu_bytes == (small ? 0x200000u : 0x400000u) && r.gpu_step == (small ? 1u : 16u) &&
               r.work_bytes == base.work_bytes && r.state == NG_ST_STOPPED && r.fail == 0 &&
               r.allocs == r.releases + (no[k].refuse ? 4 : 0) && r.maps == r.unmaps &&
               r.releases == base.releases + (no[k].outside ? 1 : 0) &&
               r.released == base.released + (no[k].outside ? 0x400000u : small ? 0u : 0x200000u));
        if (fails || verbose)
            pk_print(no[k].what, &r);
    }

    /* g. too little free memory for the pack's images beside what the game keeps: refused, nothing taken; MOTION
     * (smaller) runs */
    r = (struct pk_run){ .mode = 0, .file = good, .generator = 0, .free_bytes = (18ull << 20) + MOTION_RESERVE_TEST - 1 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.total == 0 && r.rep.state == NG_PACK_REFUSED && r.rep.why == NG_PACK_MEM_FREE && r.rep.detail == 18 &&
           r.rep.starts == 0 && r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("too little free memory", &r);

    /* h. the command buffer's room. On a console the first try-out asked the most a pass can take for each pass (83
     * words) and 4096 on top: 31,735 words for a 4K LSFG 4 pack whose passes are 22,005, of a buffer with 24,449 free,
     * so the pack never ran. The same in small: 4096 words free, less than 5 x 83 + 4096: the pack runs, every frame */
    r = (struct pk_run){ .mode = 0, .file = good, .generator = 0, .dcb_words = 4096 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 600 && r.warps == 0 && r.rep.state == NG_PACK_ON &&
           r.rep.no_room == 0 && r.rep.room == 4096 && r.rep.room_low == 4096 && r.rep.need == need_one && r.over == 0 &&
           r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("a command buffer smaller than the first try-out asked for", &r);
    /* exactly the words it asks for in every other frame and one more in the others, behind 100 or 101 words of the
     * game's own, and a game whose space function takes a word more each call: it runs every frame, and nothing of
     * the frame (NG's other passes, the text, the marker) is put past the buffer's end */
    r = (struct pk_run){ .mode = 0, .file = good, .generator = 0, .dcb_words = need_one + 101, .nop_extra = 1, .game_words = 100 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 600 && r.warps == 0 && r.rep.state == NG_PACK_ON &&
           r.rep.no_room == 0 && (r.rep.room == need_one || r.rep.room == need_one + 1) && r.rep.room_low == need_one &&
           r.rep.need == need_one && r.over == 0 &&
           r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("a command buffer with exactly the words asked for", &r);
    /* a pack with many passes and a buffer with no room for them (MOTION's own passes fit it): none of the pack's
     * is put, the game's frames go on, and after NG_PACK_SHORT such frames the pack's memory goes back and MOTION
     * runs. Then the same one word short of what it asks for */
    uint32_t need_many = 0;
    for (int k = 0; k < 2; k++) {
        r = (struct pk_run){ .mode = 0, .file = many, .generator = 0, .dcb_words = k ? need_many - 1 : 3072 };
        pack_session(t, stub_path, core_path, &r);
        /* the stop is kept when the pack's memory goes back, with the words that were free in its last frame */
        EXPECT(r.total == 0 && r.rep.state == NG_PACK_UNFIT && r.rep.why == NG_PACK_CMD_ROOM && r.rep.no_room == NG_PACK_SHORT &&
               r.rep.detail == (int32_t)(k ? need_many - 1 : 3072) && r.rep.retries == 0 &&
               r.rep.starts == 1 && r.rep.generated == 0 && r.warps > 500 && r.work_bytes == base.work_bytes && r.over == 0 &&
               r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
        /* 4 x PK_REPEAT_MOST passes and one. What it asks for: the dispatches (shader A's 50 words, B's 48: A B B A
         * each time over, and A for the added frame), a barrier (17) for none to all of them as the graph has them,
         * a word for each four passes' call of the space function, and the rest of the frame. More than MOTION's
         * own frame takes, so the buffers of these two sessions have room for MOTION and none for the pack */
        const uint32_t least = PK_REPEAT_MOST * (50 + 48 + 48 + 50) + 50 + PK_CALLS(4 * PK_REPEAT_MOST + 1) + PK_ROOM_REST;
        EXPECT(r.rep.passes == 4 * PK_REPEAT_MOST + 1 && r.rep.need > 3072 && r.rep.need > base.used_most + 1000 &&
               r.rep.need >= least && r.rep.need <= least + (4 * PK_REPEAT_MOST + 1) * 17 &&
               r.rep.room == r.dcb_words && r.rep.room_low == r.dcb_words && (k == 0 || r.rep.need == need_many));
        need_many = r.rep.need;
        if (fails || verbose)
            pk_print(k ? "many passes, one word short" : "many passes, a small command buffer", &r);
    }

    /* j. the game's buffer as on a console: with its function for a fresh chunk (core/pack.c struct grow_cb). A
     * chunk with one or two words too few left, behind 100 or 101 words of the game's own: a fresh chunk each frame
     * the pack runs, asked once, with the buffer's context; the game's words and NG's of before still run first */
    r = (struct pk_run){ .mode = 0, .file = good, .generator = 0, .dcb_words = need_one + 99, .game_words = 100, .grow = 1, .chunk_words = 8192 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 600 && r.warps == 0 && r.rep.state == NG_PACK_ON &&
           r.rep.no_room == 0 && r.rep.room_low == need_one - 2 && r.rep.grown == r.rep.generated + r.rep.first &&
           r.rep.chunk == 8192 && r.grow_calls == (int)r.rep.grown && r.grow_bad == 0 && r.over == 0 && r.rep.retries == 0 &&
           r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("a fresh chunk each frame", &r);
    /* the words the game keeps free at a chunk's end are not NG's: with exactly the words asked for beside them no
     * fresh chunk is asked; with one fewer, one each frame, and its kept words are not counted either */
    for (int k = 0; k < 2; k++) {
        r = (struct pk_run){ .mode = 0, .file = good, .generator = 0, .dcb_words = need_one + 200 - (uint32_t)k, .grow = 1,
                             .cb_held = 200, .chunk_words = 8192 };
        pack_session(t, stub_path, core_path, &r);
        EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 600 && r.rep.state == NG_PACK_ON && r.rep.no_room == 0 &&
               r.rep.room == need_one - (uint32_t)k && r.grow_bad == 0 && r.over == 0 && r.fail == 0 &&
               (k ? r.rep.grown == r.rep.generated + r.rep.first && r.rep.chunk == 8192 - 200 && r.grow_calls == (int)r.rep.grown
                  : r.rep.grown == 0 && r.rep.chunk == 0 && r.grow_calls == 0));
        if (fails || verbose)
            pk_print(k ? "words kept at the chunk's end, one too few left" : "words kept at the chunk's end, exactly enough left", &r);
    }
    /* a pack with many passes and a chunk with far too little left, as on a console (there: 22,005 words of passes,
     * 16,690 to 30,280 words left): it runs every frame, each in a fresh chunk, every value as its lists say */
    r = (struct pk_run){ .mode = 0, .file = many, .repeat = PK_REPEAT_MOST, .generator = 0, .dcb_words = 3072, .game_words = 100,
                         .grow = 1 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 600 && r.warps == 0 && r.rep.state == NG_PACK_ON &&
           r.rep.no_room == 0 && r.rep.need == need_many && r.rep.passes == 4 * PK_REPEAT_MOST + 1 &&
           r.rep.grown == r.rep.generated + r.rep.first && r.rep.chunk == 16384 && r.grow_calls == (int)r.rep.grown &&
           r.grow_bad == 0 && r.over == 0 && r.rep.words + PK_CALLS(4 * PK_REPEAT_MOST + 1) + PK_ROOM_REST == need_many &&
           r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("many passes, a fresh chunk each frame", &r);
    /* a buffer whose function has another argument than the buffer's own context is not the game's render thread's:
     * its function is never called, and what follows its four pointers is not read as kept words */
    r = (struct pk_run){ .mode = 0, .file = many, .generator = 0, .dcb_words = 3072, .grow = 1, .grow_arg_off = 8, .cb_held = 5000 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.total == 0 && r.rep.state == NG_PACK_UNFIT && r.rep.why == NG_PACK_CMD_ROOM && r.rep.no_room == NG_PACK_SHORT &&
           r.rep.room == 3072 && r.rep.grown == 0 && r.grow_calls == 0 && r.warps > 500 && r.fail == 0 && r.allocs == r.releases);
    if (fails || verbose)
        pk_print("a fresh-chunk function with another argument", &r);
    /* ... and a buffer with no function is never asked, whatever stands in its argument's place */
    r = (struct pk_run){ .mode = 0, .file = many, .generator = 0, .dcb_words = 3072, .grow = 2 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.total == 0 && r.rep.state == NG_PACK_UNFIT && r.rep.why == NG_PACK_CMD_ROOM && r.rep.no_room == NG_PACK_SHORT &&
           r.rep.room == 3072 && r.rep.grown == 0 && r.grow_calls == 0 && r.warps > 500 && r.over == 0 && r.fail == 0 &&
           r.allocs == r.releases);
    if (fails || verbose)
        pk_print("no fresh-chunk function", &r);
    /* a fresh chunk that is too small itself: asked once, not again; MOTION runs */
    r = (struct pk_run){ .mode = 0, .file = many, .generator = 0, .dcb_words = 3072, .grow = 1, .chunk_words = 4096 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.total == 0 && r.rep.state == NG_PACK_UNFIT && r.rep.why == NG_PACK_CMD_ROOM && r.rep.no_room == NG_PACK_SHORT &&
           r.rep.grown == 1 && r.rep.chunk == 4096 && r.grow_calls == 1 && r.grow_bad == 0 && r.warps > 500 && r.over == 0 &&
           r.rep.retries == 0 && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("a fresh chunk too small for the pack", &r);

    /* k. a pack stopped for the buffer's room comes back by itself (core/pack.c pack_watch). The pack: its frame list
     * three times over, so that a buffer one word short for it still holds MOTION's own frame */
    r = (struct pk_run){ .mode = 0, .file = three, .repeat = 3, .generator = 0 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.steady > 600 && r.rep.passes == 13 && r.rep.state == NG_PACK_ON &&
           r.rep.need == r.rep.words + PK_CALLS(13) + PK_ROOM_REST && r.rep.need > base.used_most + 100 && r.fail == 0);
    const uint32_t need_three = r.rep.need;
    if (fails || verbose)
        pk_print("the frame list three times over", &r);
    /* ten frames one word short: eight without the pack, MOTION in its place; 240 frames with room in a row later the
     * pack starts anew (MOTION's memory back first, the pack's taken and cleared again) and runs to the end */
    r = (struct pk_run){ .mode = 0, .file = three, .repeat = 3, .generator = 0, .dip_at = { 20, 0 }, .dip_frames = 10,
                         .dip_words = need_three - 1 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.rep.no_room == NG_PACK_SHORT && r.rep.retries == 1 &&
           r.rep.starts == 2 && r.starts_seen == 2 && r.rep.state == NG_PACK_ON && r.warps > 200 && r.warps < 280 &&
           r.steady > 380 && r.over == 0 && r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("stopped for room, back after 240 frames with room", &r);
    /* stopped a second time soon after it came back: 480 frames with room are asked for now, more than the session has */
    r = (struct pk_run){ .mode = 0, .file = three, .repeat = 3, .generator = 0, .dip_at = { 20, 300 }, .dip_frames = 10,
                         .dip_words = need_three - 1 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.rep.no_room == 2 * NG_PACK_SHORT && r.rep.retries == 1 &&
           r.rep.starts == 2 && r.rep.state == NG_PACK_UNFIT && r.rep.why == NG_PACK_CMD_ROOM && r.warps > 500 &&
           r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("stopped again soon after: twice the frames asked", &r);
    /* ... but after it ran 480 frames the count starts over: stopped at frame 800 of a longer session, back 240 later */
    r = (struct pk_run){ .mode = 0, .file = three, .repeat = 3, .generator = 0, .dip_at = { 20, 800 }, .dip_frames = 10,
                         .dip_words = need_three - 1, .run_frames = 1250 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.rep.no_room == 2 * NG_PACK_SHORT && r.rep.retries == 2 &&
           r.rep.starts == 3 && r.rep.state == NG_PACK_ON && r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases);
    if (fails || verbose)
        pk_print("stopped again after a long run: back after 240 again", &r);
    /* a frame without room ends the run that starts the count over: 450 frames, a stop, 50 more and a stop again
     * are not 480 in a row, so 480 frames with room are asked for, more than this session has */
    r = (struct pk_run){ .mode = 0, .file = three, .repeat = 3, .generator = 0, .dip_at = { 450, 750 }, .dip_frames = 10,
                         .dip_words = need_three - 1, .run_frames = 1150 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.wrong == 0 && r.bad == 0 && r.hazards == 0 && r.rep.no_room == 2 * NG_PACK_SHORT && r.rep.retries == 1 &&
           r.rep.starts == 2 && r.rep.state == NG_PACK_UNFIT && r.state == NG_ST_STOPPED && r.fail == 0 && r.allocs == r.releases);
    if (fails || verbose)
        pk_print("two short runs are not one long run", &r);
    /* one frame short every 100 after it stopped: never 240 frames with room in a row, MOTION stays */
    r = (struct pk_run){ .mode = 0, .file = three, .repeat = 3, .generator = 0, .dip_at = { 20, 0 }, .dip_frames = 10,
                         .dip_words = need_three - 1, .dip_every = 100 };
    pack_session(t, stub_path, core_path, &r);
    EXPECT(r.rep.no_room == NG_PACK_SHORT && r.rep.retries == 0 && r.rep.starts == 1 && r.rep.state == NG_PACK_UNFIT &&
           r.rep.why == NG_PACK_CMD_ROOM && r.warps > 500 && r.fail == 0 && r.allocs == r.releases && r.maps == r.unmaps);
    if (fails || verbose)
        pk_print("a frame short every 100: MOTION stays", &r);

    /* i. Generator FSR3 with the pack's file there: FSR3's own sessions with every check of their own
     * (tests/host/fsr3_test.h), one and two added frames, in the larger block; no pass of the pack, nothing of it taken */
    int motion_runs = 0;
    pack_file = good, pk_total = 0;
    EXPECT(fsr3_session(t, stub_path, core_path, 3840, 2160, 4, 0, ~0ull, &motion_runs) > 800 && motion_runs == 0);
    EXPECT(pk_total == 0 && t->s->gpu_bytes == 0x400000 && t->s->gpu_alloc_step == 16);
    pack_file = good;
    EXPECT(fsr3_session(t, stub_path, core_path, 3840, 2160, 6, 1, ~0ull, &motion_runs) > 800 && motion_runs == 0);
    EXPECT(pk_total == 0 && t->s->gpu_bytes == 0x400000 && t->s->gpu_alloc_step == 16);
    pack_file = NULL;
}

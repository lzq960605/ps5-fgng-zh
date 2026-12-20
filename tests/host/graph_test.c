/* graph_test.c - host test of a graph pack run (gpu/ng_graph.c, common/ng_pack.h).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A small made-up pack is built here by hand: two shaders (file headers only, their code four words of nothing), eight
 * images, two states. Every expected place, flag and word below is worked out by hand from the rules in ng_graph.h,
 * not taken from the code under test.
 *
 *   graph_test            the tests
 *   graph_test <pack>     checks a pack file and prints what it holds
 *   graph_test --write <file>   writes the made-up pack (tests/host/ngpack_test.py compares tools/ngpack.py's with it)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../gpu/ng_graph.h"

static int fails;
#define EXPECT(cond) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            fails++; \
        } \
    } while (0)

/* --- the pack --- */

/* shader A: a block, a sampled image, a storage image; shader B: two sampled images, a storage image */
static struct {
    struct ngs_header h;
    struct ngs_binding b[3];
    uint32_t pad[2];
    uint32_t code[4];
} shader_a = {
    .h = { .magic = NGS_MAGIC, .header_bytes = 96, .code_bytes = 16, .wave_size = 32, .workgroup = { 8, 8, 1 },
           .rsrc1 = 0x602c0001, .rsrc2 = 0x00000986, .user_words = 3, .table_user_word = 2, .table_bytes = 96,
           .address32_hi = 2, .binding_count = 3 },
    .b = { { 0, NGS_UNIFORM_BUFFER, 16, 0 }, { 1, NGS_SAMPLED_IMAGE, 48, 16 }, { 2, NGS_STORAGE_IMAGE, 32, 64 } },
    .code = { 0xa0a0a0a0, 0xa1a1a1a1, 0xa2a2a2a2, 0xa3a3a3a3 },
}, shader_b = {
    .h = { .magic = NGS_MAGIC, .header_bytes = 96, .code_bytes = 16, .wave_size = 64, .workgroup = { 16, 16, 1 },
           .rsrc1 = 0x602c0001, .rsrc2 = 0x00000986, .user_words = 1, .table_user_word = 0, .table_bytes = 128,
           .address32_hi = 2, .binding_count = 3 },
    .b = { { 1, NGS_SAMPLED_IMAGE, 48, 0 }, { 2, NGS_SAMPLED_IMAGE, 48, 48 }, { 3, NGS_STORAGE_IMAGE, 32, 96 } },
    .code = { 0xb0b0b0b0, 0xb1b1b1b1, 0xb2b2b2b2, 0xb3b3b3b3 },
};

enum { IMG_A, IMG_B, IMG_C, IMG_D, IMG_NEWER, IMG_ADDED, IMG_OLDER, IMG_SCRATCH, IMAGES };
#define FRAME_W 64
#define FRAME_H 36
static const struct ngp_image images[IMAGES] = {
    [IMG_A] = { 64, 36, NGP_RGBA8, NGP_WORK, 0 },   [IMG_B] = { 64, 36, NGP_RGBA8, NGP_WORK, 0 },
    [IMG_C] = { 16, 9, NGP_R16F, NGP_WORK, 0 },     [IMG_D] = { 300, 2, NGP_R8, NGP_WORK, 0 },
    [IMG_NEWER] = { 64, 36, NGP_RGBA8, NGP_NEWER, 0 }, [IMG_ADDED] = { 64, 36, NGP_RGBA8, NGP_ADDED, 0 },
    [IMG_OLDER] = { 64, 36, NGP_RGBA8, NGP_OLDER, 0 }, [IMG_SCRATCH] = { 64, 36, NGP_RGBA8, NGP_SCRATCH, 0 },
};

/* state 0: pass 0 the game's frame -> A; pass 1 A, B -> C; pass 2 B -> D; pass 3 the game's two frames -> the scratch.
 * state 1 (passes 4 .. 7): the same with A and B exchanged.
 * An added frame: C -> the added frame (pass 8, state 0), D -> the added frame (pass 9, state 1) */
static const struct ngp_bind binds[] = {
    /* pass 0 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 0, 0, IMG_NEWER, 0 }, { 2, NGP_WRITE, 0, 0, IMG_A, 0 },
    /* pass 1: binding 0 is one the compiler removed from shader B */
    { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 1, 0, IMG_A, 0 }, { 2, NGP_READ, 0, 1, IMG_B, 0 }, { 3, NGP_WRITE, 0, 0, IMG_C, 0 },
    /* pass 2 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 0, 0, IMG_B, 0 }, { 2, NGP_WRITE, 0, 0, IMG_D, 0 },
    /* pass 3 */ { 1, NGP_READ, 0, 0, IMG_OLDER, 0 }, { 2, NGP_READ, 0, 0, IMG_NEWER, 0 }, { 3, NGP_WRITE, 0, 0, IMG_SCRATCH, 0 },
    /* pass 4 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 0, 0, IMG_NEWER, 0 }, { 2, NGP_WRITE, 0, 0, IMG_B, 0 },
    /* pass 5 */ { 1, NGP_READ, 1, 0, IMG_B, 0 }, { 2, NGP_READ, 0, 1, IMG_A, 0 }, { 3, NGP_WRITE, 0, 0, IMG_C, 0 },
    /* pass 6 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 0, 0, IMG_A, 0 }, { 2, NGP_WRITE, 0, 0, IMG_D, 0 },
    /* pass 7 */ { 1, NGP_READ, 0, 0, IMG_OLDER, 0 }, { 2, NGP_READ, 0, 0, IMG_NEWER, 0 }, { 3, NGP_WRITE, 0, 0, IMG_SCRATCH, 0 },
    /* pass 8 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 1, 0, IMG_C, 0 }, { 2, NGP_WRITE, 0, 0, IMG_ADDED, 0 },
    /* pass 9 */ { 0, NGP_BLOCK, 0, 0, 0, 0 }, { 1, NGP_READ, 1, 0, IMG_D, 0 }, { 2, NGP_WRITE, 0, 0, IMG_ADDED, 0 },
};
static const struct ngp_pass passes[] = {
    { 0, 8, 5, 3, 0 }, { 1, 1, 1, 4, 3 }, { 0, 38, 1, 3, 7 }, { 1, 4, 3, 3, 10 },
    { 0, 8, 5, 3, 13 }, { 1, 1, 1, 3, 16 }, { 0, 38, 1, 3, 19 }, { 1, 4, 3, 3, 22 },
    { 0, 8, 5, 3, 25 }, { 0, 8, 5, 3, 28 },
};
static const struct ngp_list lists[] = {
    { NGP_REAL, 0, 0, 0, 4 }, { NGP_REAL, 1, 0, 4, 4 }, { NGP_ADDED_LIST, 0, 0, 8, 1 }, { NGP_ADDED_LIST, 1, 0, 9, 1 },
};
static const uint8_t block[32] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                                   17, 18, 19, 20, 0x77, 0x77, 0x77, 0x77, 25, 26, 27, 28, 29, 30, 31, 32 };
#define PHASE_AT 20

static uint8_t *pack;
static uint32_t pack_bytes;

static uint32_t append(const void *data, uint32_t bytes, uint32_t align)
{
    while (pack_bytes % align)
        pack[pack_bytes++] = 0;
    const uint32_t at = pack_bytes;
    memcpy(pack + at, data, bytes);
    pack_bytes += bytes;
    return at;
}

static struct ngp_header *header(void)
{
    return (struct ngp_header *)(void *)pack;
}

static void seal(void)
{
    header()->file_bytes = pack_bytes;
    header()->sum = ngp_sum(pack, pack_bytes);
}

static void build(void)
{
    free(pack);
    pack = aligned_alloc(16, 0x10000);
    memset(pack, 0, 0x10000);
    pack_bytes = sizeof(struct ngp_header);
    struct ngp_header h = { .magic = NGP_MAGIC, .header_bytes = sizeof h, .frame_w = FRAME_W, .frame_h = FRAME_H,
                            .states = 2, .phase_at = PHASE_AT };
    h.image_count = IMAGES, h.images_at = append(images, sizeof images, 4);
    struct ngp_shader sh[2];
    sh[0].at = append(&shader_a, sizeof shader_a, 16), sh[0].bytes = sizeof shader_a;
    sh[1].at = append(&shader_b, sizeof shader_b, 16), sh[1].bytes = sizeof shader_b;
    h.shader_count = 2, h.shaders_at = append(sh, sizeof sh, 4);
    h.list_count = 4, h.lists_at = append(lists, sizeof lists, 4);
    h.pass_count = 10, h.passes_at = append(passes, sizeof passes, 4);
    h.bind_count = sizeof binds / sizeof binds[0], h.binds_at = append(binds, sizeof binds, 4);
    h.block_bytes = sizeof block, h.block_at = append(block, sizeof block, 4);
    memcpy(pack, &h, sizeof h);
    seal();
}

static struct ngp_bind *bind_at(uint32_t i)
{
    return (struct ngp_bind *)(void *)(pack + header()->binds_at) + i;
}

/* --- command words, read back --- */

struct seen {
    int barrier, flush, dispatch;
    uint64_t fence;
    uint32_t value, code_lo, code_hi, user[16], users, gx, gy, mode, words;
};

/* every packet is a type-3 one: its header's bits 16..29 hold the body's words less one */
static struct seen read_words(const uint32_t *w, uint32_t count)
{
    struct seen s;
    memset(&s, 0, sizeof s);
    s.words = count;
    for (uint32_t i = 0; i < count;) {
        const uint32_t head = w[i], body = ((head >> 16) & 0x3fffu) + 1, op = (head >> 8) & 0xffu;
        EXPECT((head >> 30) == 3 && i + 1 + body <= count);
        if (i + 1 + body > count)
            break;
        if (op == 0x49) { /* the barrier's release: fence, value */
            s.barrier++;
            s.fence = w[i + 3] | (uint64_t)w[i + 4] << 32;
            s.value = w[i + 5];
        } else if (op == 0x76) { /* a run of shader registers, from 0xb000 */
            const uint32_t reg = 0xb000u + w[i + 1] * 4u;
            if (reg == 0xb830u)
                s.code_lo = w[i + 2], s.code_hi = w[i + 3];
            if (reg == 0xb900u)
                for (s.users = 0; s.users < body - 1; s.users++)
                    s.user[s.users] = w[i + 2 + s.users];
        } else if (op == 0x15) {
            s.dispatch++;
            s.gx = w[i + 1], s.gy = w[i + 2], s.mode = w[i + 4];
        } else if (op == 0x46) {
            s.flush++;
        }
        i += 1 + body;
    }
    return s;
}

static int same_words(const uint8_t *at, const uint32_t *want, uint32_t count)
{
    return memcmp(at, want, count * 4u) == 0;
}

#define GPU 0x240000000ull
#define IMAGES_AT 0x5123450000ull /* the images' piece: out of the shaders' 32-bit reach, as on the console */
#define ALIGN 0x10000u

static void summary(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("FAIL: cannot open %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    const long bytes = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = aligned_alloc(16, ((size_t)bytes + 15) & ~(size_t)15);
    if (fread(data, 1, (size_t)bytes, f) != (size_t)bytes) {
        printf("FAIL: cannot read %s\n", path);
        exit(1);
    }
    fclose(f);
    const int rc = ng_graph_check(data, (uint64_t)bytes);
    if (rc != 0) {
        printf("pack refused: %d\n", rc);
        exit(1);
    }
    const struct ngp_header *h = (const void *)data;
    static struct ng_graph g;
    const int open = ng_graph_open(&g, data, (uint64_t)bytes, h->frame_w, h->frame_h, 3, 4, ALIGN);
    if (open != 0) {
        printf("pack not laid out: %d\n", open);
        exit(1);
    }
    uint32_t barriers[2] = { 0, 0 }, changing = 0;
    for (uint32_t p = 0; p < h->pass_count; p++)
        changing += (g.pass_flags[p] & NG_GRAPH_CHANGES) != 0;
    const struct ngp_list *real = &g.lists[g.list_of[NGP_REAL][0]], *add = &g.lists[g.list_of[NGP_ADDED_LIST][0]];
    for (uint32_t p = real->first_pass; p < real->first_pass + real->pass_count; p++)
        barriers[0] += g.pass_flags[p] & NG_GRAPH_BARRIER;
    for (uint32_t p = add->first_pass; p < add->first_pass + add->pass_count; p++)
        barriers[1] += g.pass_flags[p] & NG_GRAPH_BARRIER;
    printf("pack ok: frame %ux%u, states %u, images %u (work %u, %llu bytes), shaders %u, passes %u, binds %u, block %u\n",
           h->frame_w, h->frame_h, h->states, h->image_count, g.work_images, (unsigned long long)g.work_bytes,
           h->shader_count, h->pass_count, h->bind_count, h->block_bytes);
    printf("state 0: a frame %u dispatches (%u barriers), an added frame %u (%u barriers); tables that change %u\n",
           real->pass_count, barriers[0], add->pass_count, barriers[1], changing);
    printf("memory with 3 added frames, 4 places, images at multiples of %u: fixed %llu, images %llu bytes\n", ALIGN,
           (unsigned long long)g.fixed_bytes, (unsigned long long)g.images_bytes);
}

int main(int argc, char **argv)
{
    if (argc == 2) {
        summary(argv[1]);
        return 0;
    }
    if (argc == 3 && strcmp(argv[1], "--write") == 0) { /* the made-up pack as a file: tools/ngpack.py's test */
        build();
        FILE *f = fopen(argv[2], "wb");
        if (!f || fwrite(pack, 1, pack_bytes, f) != pack_bytes || fclose(f) != 0) {
            printf("FAIL: cannot write %s\n", argv[2]);
            return 1;
        }
        return 0;
    }
    static struct ng_graph g;

    /* --- the check --- */
    build();
    EXPECT(ng_graph_check(pack, pack_bytes) == 0);
    EXPECT(ng_graph_check(pack + 4, pack_bytes) == -1); /* not 16-aligned */
    EXPECT(ng_graph_check(pack, pack_bytes - 4) == -2); /* cut short */
    pack[pack_bytes - 1] ^= 1;
    EXPECT(ng_graph_check(pack, pack_bytes) == -3);     /* a changed byte */
    pack[pack_bytes - 1] ^= 1;
    EXPECT(ng_graph_check(pack, pack_bytes) == 0);
#define BROKEN(change, want) \
    do { \
        build(); \
        change; \
        seal(); \
        const int got_ = ng_graph_check(pack, pack_bytes); \
        if (got_ != (want)) { \
            printf("FAIL %s:%d: %s gives %d, expected %d\n", __FILE__, __LINE__, #change, got_, (want)); \
            fails++; \
        } \
    } while (0)
    BROKEN(header()->states = 5, -4);
    BROKEN(header()->list_count = 3, -5);
    BROKEN(header()->binds_at = pack_bytes, -6);
    BROKEN(header()->passes_at += 2, -6);
    BROKEN(header()->block_bytes = 24, -7);
    BROKEN(header()->phase_at = 30, -8);
    BROKEN(header()->reserved[2] = 1, -9);
    BROKEN(((struct ngp_image *)(void *)(pack + header()->images_at))[IMG_C].format = NGP_FORMATS, -10);
    BROKEN(((struct ngp_image *)(void *)(pack + header()->images_at))[IMG_ADDED].width = 32, -10);
    BROKEN(((struct ngp_shader *)(void *)(pack + header()->shaders_at))[1].bytes = pack_bytes, -11);
    BROKEN(((struct ngs_header *)(void *)(pack + ((struct ngp_shader *)(void *)(pack + header()->shaders_at))[1].at))->wave_size = 48, -12);
    BROKEN(((struct ngs_header *)(void *)(pack + ((struct ngp_shader *)(void *)(pack + header()->shaders_at))[1].at))->address32_hi = 3, -13);
    BROKEN(((struct ngp_list *)(void *)(pack + header()->lists_at))[1].kind = 2, -14);
    BROKEN(((struct ngp_list *)(void *)(pack + header()->lists_at))[1].first_pass = 2, -15);
    BROKEN(((struct ngp_list *)(void *)(pack + header()->lists_at))[3].pass_count = 2, -15);
    BROKEN(((struct ngp_list *)(void *)(pack + header()->lists_at))[1].state = 0, -16);
    BROKEN(((struct ngp_pass *)(void *)(pack + header()->passes_at))[4].shader = 2, -17);
    BROKEN(((struct ngp_pass *)(void *)(pack + header()->passes_at))[9].bind_count = 4, -17);
    BROKEN(((struct ngp_pass *)(void *)(pack + header()->passes_at))[2].groups_y = 0, -17);
    BROKEN(bind_at(5)->image = IMAGES, -18);
    BROKEN(bind_at(5)->binding = 1, -18);          /* not rising */
    BROKEN(bind_at(4)->edge = 2, -18);
    BROKEN(bind_at(2)->image = IMG_NEWER, -19);    /* the game's frame written */
    BROKEN(bind_at(8)->image = IMG_ADDED, -19);    /* the added frame read */
    BROKEN(bind_at(2)->image = IMG_ADDED, -19);    /* an added frame in a frame's list */
    BROKEN(bind_at(12)->image = IMG_OLDER, -19);   /* the game's older frame written */
    BROKEN(bind_at(10)->image = IMG_SCRATCH, -19); /* the scratch read */
    BROKEN(bind_at(27)->image = IMG_SCRATCH, -19); /* the scratch in an added frame's list */
    BROKEN(bind_at(8)->kind = NGP_WRITE, -20);     /* a store where the shader samples */
    BROKEN(bind_at(16)->binding = 0, -20);         /* shader B's binding 1 not given */
    BROKEN(bind_at(5)->image = IMG_C, -21);        /* read and written by one pass */
#undef BROKEN

    /* --- the layout ---
     * fixed part: 0 fence; 256 the block (32 -> 256); 512 shader A's code; 768 shader B's; from 1024 the tables that
     * never change, each to a multiple of 64: pass 1 (B, 128) 1024, pass 2 (A, 96 -> 128) 1152, pass 5 1280,
     * pass 6 1408; the ring from 1536. A place: 3 blocks of 64 = 192, a frame's changing tables 256 (passes 0 and 3,
     * or 4 and 7: 128 each), 3 added frames of 128 (pass 8 or 9) = 832 -> 1024. 4 places: 1536 + 4096 = 5632 bytes.
     * images, a piece of their own, at multiples of 65536 from its start: A 0, B 65536, C 131072, D 196608, the end
     * 262144 */
    build();
    EXPECT(ng_graph_open(&g, pack, pack_bytes, 64, 32, 3, 4, ALIGN) == -100);
    EXPECT(ng_graph_open(&g, pack, pack_bytes, FRAME_W, FRAME_H, 3, 1, ALIGN) == -101);
    EXPECT(ng_graph_open(&g, pack, pack_bytes, FRAME_W, FRAME_H, 9, 4, ALIGN) == -101);
    EXPECT(ng_graph_open(&g, pack, pack_bytes, FRAME_W, FRAME_H, 3, 4, 0x3000) == -101);
    EXPECT(ng_graph_open(&g, pack, pack_bytes, FRAME_W, FRAME_H, 3, 4, ALIGN) == 0);
    EXPECT(g.block_at == 256 && g.code_at[0] == 512 && g.code_at[1] == 768);
    EXPECT(g.table_at[1] == 1024 && g.table_at[2] == 1152 && g.table_at[5] == 1280 && g.table_at[6] == 1408);
    EXPECT(g.table_at[0] == 0 && g.table_at[3] == 128 && g.table_at[4] == 0 && g.table_at[7] == 128 && g.table_at[8] == 0 && g.table_at[9] == 0);
    EXPECT(g.ring_at == 1536 && g.block_step == 64 && g.ring_blocks == 192 && g.ring_real == 256 && g.added_step == 128);
    EXPECT(g.ring_step == 1024 && g.fixed_bytes == 5632 && g.images_bytes == 262144);
    EXPECT(g.uses[NGP_WORK] && g.uses[NGP_NEWER] && g.uses[NGP_ADDED] && g.uses[NGP_OLDER] && g.uses[NGP_SCRATCH]);
    EXPECT(g.work_images == 4 && g.work_bytes == 64u * 4 * 36 * 2 + 256u * 9 + 512u * 2);
    /* pass 0 first of its list and the game's frame; pass 1 reads what pass 0 wrote; pass 2 touches nothing of pass 1;
     * pass 3 nothing of passes 1 and 2, and its images are the frame's */
    EXPECT(g.pass_flags[0] == (NG_GRAPH_BARRIER | NG_GRAPH_CHANGES) && g.pass_flags[1] == NG_GRAPH_BARRIER && g.pass_flags[2] == 0 && g.pass_flags[3] == NG_GRAPH_CHANGES);
    EXPECT(g.pass_flags[4] == (NG_GRAPH_BARRIER | NG_GRAPH_CHANGES) && g.pass_flags[5] == NG_GRAPH_BARRIER && g.pass_flags[6] == 0 && g.pass_flags[7] == NG_GRAPH_CHANGES);
    EXPECT(g.pass_flags[8] == (NG_GRAPH_BARRIER | NG_GRAPH_CHANGES) && g.pass_flags[9] == (NG_GRAPH_BARRIER | NG_GRAPH_CHANGES));
    EXPECT(ng_graph_reach(&g, GPU) && !ng_graph_reach(&g, 0x340000000ull) && !ng_graph_reach(&g, GPU + 0x80));
    EXPECT(ng_graph_reach(&g, 0x300000000ull - 5632) && !ng_graph_reach(&g, 0x300000000ull - 5632 + 256));

    struct ng_image a, b, c, d, none;
    uint8_t *mem = malloc(5632 + 16);
    memset(mem, 0xee, 5632 + 16);
    /* not placed where the shaders cannot reach, nor with images off their alignment: nothing written */
    EXPECT(ng_graph_place(&g, mem, 0x340000000ull, IMAGES_AT) == -1 && ng_graph_place(&g, mem, GPU, IMAGES_AT + 4096) == -1);
    EXPECT(mem[0] == 0xee && mem[5631] == 0xee && g.images_gpu == 0);
    EXPECT(ng_graph_place(&g, mem, GPU, IMAGES_AT) == 0);
    EXPECT(ng_graph_image(&g, IMG_A, &a) == 0 && a.address == IMAGES_AT && a.width == 64 && a.height == 36 &&
           a.format == NG_FMT_RGBA8 && a.layout == NG_LINEAR);
    EXPECT(ng_graph_image(&g, IMG_B, &b) == 0 && b.address == IMAGES_AT + 65536);
    EXPECT(ng_graph_image(&g, IMG_C, &c) == 0 && c.address == IMAGES_AT + 131072 && c.format == NG_FMT_R16F && c.pitch == 128);
    EXPECT(ng_graph_image(&g, IMG_D, &d) == 0 && d.address == IMAGES_AT + 196608 && d.format == NG_FMT_R8 && d.pitch == 512);
    EXPECT(ng_graph_image(&g, IMG_NEWER, &none) == -1 && ng_graph_image(&g, IMAGES, &none) == -1);

    /* --- the fixed part --- */
    EXPECT(memcmp(mem + 256, block, 32) == 0 && memcmp(mem + 512, shader_a.code, 16) == 0 && memcmp(mem + 768, shader_b.code, 16) == 0);
    EXPECT(mem[0] == 0 && mem[7] == 0 && mem[528] == 0 && mem[5631] == 0 && mem[5632] == 0xee); /* zeroed to its end, no further */
    uint32_t want[12], want_block[4];
    /* pass 1 (shader B): binding 1 = A, 0 outside, bilinear, at 0; binding 2 = B, clamp, nearest, at 48; binding 3 = C at 96 */
    ng_desc_sampled_image_edge(want, &a, NG_BILINEAR, NG_EDGE_ZERO);
    EXPECT(same_words(mem + 1024, want, 12));
    ng_desc_sampled_image_edge(want, &b, NG_NEAREST, NG_EDGE_CLAMP);
    EXPECT(same_words(mem + 1024 + 48, want, 12));
    ng_desc_storage_image(want, &c);
    EXPECT(same_words(mem + 1024 + 96, want, 8));
    /* pass 2 (shader A): the block at 0, B at 16, D at 64. pass 6: A in B's place */
    ng_desc_uniform_buffer(want_block, GPU + 256, 32);
    EXPECT(same_words(mem + 1152, want_block, 4));
    ng_desc_sampled_image_edge(want, &b, NG_BILINEAR, NG_EDGE_CLAMP);
    EXPECT(same_words(mem + 1152 + 16, want, 12));
    ng_desc_storage_image(want, &d);
    EXPECT(same_words(mem + 1152 + 64, want, 8));
    ng_desc_sampled_image_edge(want, &a, NG_BILINEAR, NG_EDGE_CLAMP);
    EXPECT(same_words(mem + 1408 + 16, want, 12));
    /* pass 5: B then A */
    ng_desc_sampled_image_edge(want, &b, NG_BILINEAR, NG_EDGE_ZERO);
    EXPECT(same_words(mem + 1280, want, 12));

    /* --- frames --- */
    struct ng_image newer, older, added[3], wrong;
    ng_image_tiled(&newer, NG_FMT_RGB10A2, FRAME_W, FRAME_H);
    newer.address = 0x7000000000ull;
    ng_image_tiled(&older, NG_FMT_RGB10A2, FRAME_W, FRAME_H);
    older.address = 0x7080000000ull;
    for (int k = 0; k < 3; k++) {
        ng_image_tiled(&added[k], NG_FMT_RGB10A2, FRAME_W, FRAME_H);
        added[k].address = 0x7100000000ull + (uint64_t)k * 0x100000;
    }
    ng_image_tiled(&wrong, NG_FMT_RGB10A2, FRAME_W, FRAME_H + 1);
    const float phase[3] = { 0.25f, 0.5f, 0.75f };
    struct ng_graph_io io = { &newer, &older, &added[0], added, phase, 2 };
#define FRAME(count_) (io.count = (count_), ng_graph_frame(&g, mem, GPU, &io))
    io.newer = &wrong;
    EXPECT(FRAME(2) == 0 && g.state == 0 && g.place == 0 && g.frames == 0);
    io.newer = &newer, io.older = 0;
    EXPECT(FRAME(2) == 0 && g.frames == 0); /* the pack reads the older frame: it must be there */
    io.older = &older, io.scratch = &wrong;
    EXPECT(FRAME(2) == 0 && g.frames == 0);
    io.scratch = &added[0];
    EXPECT(FRAME(4) == 0 && g.frames == 0); /* more than the slots */

    /* the first frame: state 0 -> 1, place 1 (1536 + 1024 = 2560), the real list alone (passes 4 .. 7) */
    EXPECT(FRAME(2) == 4 && ng_graph_adds(&g) == 0);
    EXPECT(g.state == 1 && g.place == 1 && g.frames == 1);
    const uint8_t *t4 = mem + 2560 + 192; /* pass 4's table: behind the place's blocks; pass 7's 128 further */
    EXPECT(same_words(t4, want_block, 4)); /* a frame's pass reads the block as the pack gives it */
    ng_desc_sampled_image_edge(want, &newer, NG_BILINEAR, NG_EDGE_CLAMP);
    EXPECT(same_words(t4 + 16, want, 12));
    ng_desc_storage_image(want, &b);
    EXPECT(same_words(t4 + 64, want, 8));
    ng_desc_sampled_image_edge(want, &older, NG_BILINEAR, NG_EDGE_CLAMP);
    EXPECT(same_words(t4 + 128, want, 12)); /* pass 7 (shader B): the older frame at 0, the newer at 48, the scratch at 96 */
    ng_desc_sampled_image_edge(want, &newer, NG_BILINEAR, NG_EDGE_CLAMP);
    EXPECT(same_words(t4 + 128 + 48, want, 12));
    ng_desc_storage_image(want, &added[0]);
    EXPECT(same_words(t4 + 128 + 96, want, 8));
    uint32_t words[NG_GRAPH_EMIT_WORDS];
    struct seen s;
#define EMIT(i, flush_each) \
    do { \
        struct ng_words w_ = { words, words + NG_GRAPH_EMIT_WORDS, 0 }; \
        EXPECT(ng_graph_emit(&g, GPU, (i), &w_, (flush_each)) == 0); \
        s = read_words(words, (uint32_t)(w_.at - words)); \
    } while (0)
    /* pass 4: barrier 1 at the fence (the memory's start), shader A's code, its table in place 1, 8 x 5 groups.
     * Words: 17 the barrier, 38 + 2 + 3 user words + 5 the dispatch, 2 the flush (pass 5 has a barrier) */
    EMIT(0, 0);
    EXPECT(s.barrier == 1 && s.fence == GPU && s.value == 1 && s.dispatch == 1 && s.flush == 1 && s.words == 17 + 48 + 2);
    EXPECT(s.code_lo == (uint32_t)((GPU + 512) >> 8) && s.code_hi == 0 && s.users == 3 && s.user[2] == (uint32_t)(GPU + 2560 + 192));
    EXPECT(s.gx == 8 && s.gy == 5 && (s.mode & 0x8000u));
    /* pass 5: barrier 2, shader B (1 user word, 64-wide waves), its fixed table at 1280, no flush: pass 6 has no barrier */
    EMIT(1, 0);
    EXPECT(s.barrier == 1 && s.value == 2 && s.flush == 0 && s.words == 17 + 46);
    EXPECT(s.code_lo == (uint32_t)((GPU + 768) >> 8) && s.users == 1 && s.user[0] == (uint32_t)(GPU + 1280) && s.gx == 1 && s.gy == 1 && !(s.mode & 0x8000u));
    /* pass 6: no barrier, and none before pass 7: not flushed. pass 7: the last of the frame: flushed */
    EMIT(2, 0);
    EXPECT(s.barrier == 0 && s.flush == 0 && s.words == 48 && s.user[2] == (uint32_t)(GPU + 1408) && s.gx == 38 && s.gy == 1);
    EMIT(3, 0);
    EXPECT(s.barrier == 0 && s.flush == 1 && s.words == 46 + 2 && s.user[0] == (uint32_t)(GPU + 2560 + 192 + 128) && s.gx == 4 && s.gy == 3);
    EMIT(1, 1); /* every dispatch flushed when asked */
    EXPECT(s.barrier == 1 && s.value == 3 && s.flush == 1 && s.words == 17 + 46 + 2);
    /* a list's words, counted without writing them: what the four dispatches above came to, and with every flush */
    {
        const uint32_t real = g.list_of[NGP_REAL][g.state], add = g.list_of[NGP_ADDED_LIST][g.state];
        EXPECT(ng_graph_list_words(&g, real, 0) == (17 + 48 + 2) + (17 + 46) + 48 + (46 + 2));
        EXPECT(ng_graph_list_words(&g, real, 1) == (17 + 48 + 2) + (17 + 46 + 2) + (48 + 2) + (46 + 2));
        EXPECT(ng_graph_list_words(&g, g.pack->list_count, 1) == 0);
        /* every list, both ways: the count is the sum of what ng_graph_emit's pieces come to (barrier 17, dispatch
         * 43 + its user words' 2 + n, flush 2) */
        for (uint32_t li = 0; li < g.pack->list_count; li++)
            EXPECT(ng_graph_list_words(&g, li, 1) >= ng_graph_list_words(&g, li, 0) && ng_graph_list_words(&g, li, 0) > 0);
        (void)add;
    }
    {
        struct ng_words w = { words, words + NG_GRAPH_EMIT_WORDS, 0 };
        EXPECT(ng_graph_emit(&g, GPU, 4, &w, 0) == -1 && w.at == words); /* past the frame */
        struct ng_words small = { words, words + 20, 0 };
        EXPECT(ng_graph_emit(&g, GPU, 0, &small, 0) != 0); /* no room: said so */
    }
    g.barrier_no = 3;

    /* the second frame: state 1 -> 0, place 2 (1536 + 2 * 1024 = 3584): passes 0 .. 3, then pass 8 for each of two
     * added frames. Their blocks at the place's start, 64 apart, the phase at 20; their tables behind the blocks (192)
     * and the frame's changing tables (256): 3584 + 448, 128 apart */
    EXPECT(FRAME(2) == 6 && ng_graph_adds(&g) == 2);
    EXPECT(g.state == 0 && g.place == 2 && g.frames == 2);
    const uint8_t *t0 = mem + 3584 + 192;
    ng_desc_storage_image(want, &a);
    EXPECT(same_words(t0 + 64, want, 8));
    for (int k = 0; k < 2; k++) {
        const uint8_t *blk = mem + 3584 + k * 64, *t8 = mem + 3584 + 448 + k * 128;
        uint8_t want_bytes[32];
        memcpy(want_bytes, block, 32);
        memcpy(want_bytes + PHASE_AT, &phase[k], 4);
        EXPECT(memcmp(blk, want_bytes, 32) == 0);
        ng_desc_uniform_buffer(want, GPU + 3584 + (uint64_t)k * 64, 32);
        EXPECT(same_words(t8, want, 4));
        ng_desc_sampled_image_edge(want, &c, NG_BILINEAR, NG_EDGE_ZERO);
        EXPECT(same_words(t8 + 16, want, 12));
        ng_desc_storage_image(want, &added[k]);
        EXPECT(same_words(t8 + 64, want, 8));
        EMIT(4 + (uint32_t)k, 0);
        EXPECT(s.barrier == 1 && s.value == 4u + (uint32_t)k && s.flush == 1 && s.user[2] == (uint32_t)(GPU + 3584 + 448 + (uint64_t)k * 128));
    }
    EXPECT(memcmp(mem + 256, block, 32) == 0); /* the pack's own block is never touched */
    EMIT(0, 0);
    EXPECT(s.barrier == 1 && s.user[2] == (uint32_t)(GPU + 3584 + 192));
    EMIT(1, 0);
    EXPECT(s.user[0] == (uint32_t)(GPU + 1024) && s.flush == 0);

    /* the third: state 1 again, place 3 (4608), and pass 9 reads D; the fourth wraps to place 0 (1536) */
    EXPECT(FRAME(1) == 5 && g.state == 1 && g.place == 3);
    ng_desc_sampled_image_edge(want, &d, NG_BILINEAR, NG_EDGE_ZERO);
    EXPECT(same_words(mem + 4608 + 448 + 16, want, 12));
    EXPECT(FRAME(3) == 7 && g.state == 0 && g.place == 0);
    EMIT(6, 0); /* the third added frame's dispatch */
    EXPECT(s.user[2] == (uint32_t)(GPU + 1536 + 448 + 2 * 128));
    EXPECT(memcmp(mem + 1536 + 2 * 64 + PHASE_AT, &phase[2], 4) == 0);
    EXPECT(mem[5632] == 0xee); /* nothing written past the fixed part */

    /* a new start: a first frame again, from state 0 */
    ng_graph_restart(&g);
    EXPECT(FRAME(3) == 4 && ng_graph_adds(&g) == 0 && g.state == 1);
    EXPECT(FRAME(0) == 4 && ng_graph_adds(&g) == 0 && g.state == 0);

    free(mem);
    if (fails) {
        printf("FAILED graph_test: %d\n", fails);
        return 1;
    }
    printf("ok graph_test\n");
    return 0;
}

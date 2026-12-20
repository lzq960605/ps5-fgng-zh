/* pack.c - the pack generator: the added frames from a graph pack, a file the user makes.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A graph pack (common/ng_pack.h) is a frame generator as a file: its images, its shaders in the console's machine
 * code, and which pass reads and writes what. NG carries none. The user makes /data/ps5-fg-ng/lsfg4.ngp on a PC from
 * their own copy of Lossless Scaling 4 (docs/LSFG4.md): nothing of that program is in this tree or in the payload.
 * gpu/ng_graph.c checks the file and runs it; this file gives it memory, the game's frames and the command buffer.
 *
 * Each frame of the game the pack's list for a frame runs (it reads the game's newest frame and the one before, as
 * they are shown), then its list for an added frame once for each added frame, into NG's buffers. The first frame
 * after a start, or after a frame of the game the pack did not see, runs the frame's list alone: there is nothing to
 * add a frame from yet, and core/show.c shows its mix (pack_ready 2).
 *
 * The file is the switch: there as the game starts, the pack makes the added frames wherever the setting Generator
 * is MOTION, in MOTION's place; with Generator = FSR3 it rests and FSR3 runs, so the game's own Generator row goes
 * between the two while the game runs. No file: nothing of this file does anything.
 *
 * Memory, two pieces (gpu/ng_graph.h):
 *   NG's GPU block, 0x200000 .. 0x3fffff: the file as it was read, then the graph's fixed part (fence, block, code,
 *     tables, a ring of FRAME_RING places). The pack's shaders reach their tables through a 32-bit pointer, as all of
 *     NG's, so these lie in NG's block and nowhere else. The block has this half only when the file was there as the
 *     game started (core/entry.c asks 4 MiB then, and takes the usual 2 MiB where that is refused): without the file
 *     nothing is asked, read or taken.
 *   work memory: the pack's own images, from the game's free direct memory as FSR3 takes its own (struct ng_shared
 *     motion_*: one generator holds work memory at a time, the stub gives it back at the stop). Cleared before its
 *     first use, ZERO_STEP bytes a frame: a pack may read an image before its first pass wrote it.
 * The file is read once, at the first start, in one piece (under 512 KiB); it stays in NG's block, so a later start
 * (the setting changed and back, two added frames) reads nothing.
 *
 * When it cannot run (no file, a damaged one, another frame size, no memory, no room in the game's command buffer)
 * MOTION runs as without a file (core/show.c gen_pick), and status.txt's line lsfg4= says why (struct
 * ng_pack_report, common/ng_pace.h).
 *
 * The command buffer. A pack's passes are many words (a 4K LSFG 4 pack: 22,005 a frame), and they go into the game's
 * own buffer, before its flip. GTA VI makes its flip in the render thread's buffer, in what the frame left of the
 * current chunk: on consoles 16,690 to 30,280 words were seen free there, another number each frame. So the passes
 * are counted to the word, and where the chunk has too little left the game is asked for a fresh one, with its own
 * function, as it asks itself when a chunk is full (struct grow_cb). Where even that is too little the frame shows the
 * mix; after NG_PACK_SHORT such frames in a row MOTION runs, and the pack comes back by itself once the buffer had
 * the room for a while (pack_watch).
 */
#include "core.h"

#include "../common/ng_pace.h"
#include "../gpu/ng_graph.h"

#define PACK_PATH     "/data/ps5-fg-ng/lsfg4.ngp"
#define PACK_FILE_MAX (OFF_PACK - OFF_PACK_FILE)
#define WORK_ALIGN    0x10000u    /* as core/fsr3.c places its images */
#define ZERO_STEP     (8u << 20)  /* bytes of work memory cleared in one frame of the game */
/* dispatches put with one call of the game's space function: at most 324 words a call (268 for LSFG 4's passes),
 * the size of the calls NG's other parts make (core/util.c stage_emit_runs: up to 217 words, core/text.c: up to 490),
 * not one call of thousands of words, which no console has seen from NG */
#define EMIT_BATCH    4u
/* Command words kept free behind the pack's passes, for what the same frame still puts into the game's buffer:
 * core/post.c's two passes (2 x 81), the stage's barrier and three runs (209), the text layer's passes (490), the
 * marker (8), a word more for each of those calls of the space function (core/util.c put), and the frame's flips
 * (up to three of NG's and the game's own; the game's function writes them, so their size is the game's: 660 words
 * kept for the four). The game's buffer is small beside a pack's passes (GTA VI: 16,690 to 30,280 words free at
 * this point, a 4K LSFG 4 pack's passes 22,005), so this is what the rest can take at most, not a round number */
#define ROOM_REST     1536u
/* frames in a row with room in the command buffer after which a pack that was stopped for the lack of it starts again
 * (8 seconds of a game at 30 FPS); twice as many after each time it had to stop again, up to RETRY_TWICE times, and
 * from the start again once it ran for twice as long */
#define RETRY_FIT     240u
#define RETRY_TWICE   4u

/* The game's command buffer past the four pointers of struct cb_head, as core/motion.c and core/fsr3.c read the render
 * thread's (struct thread_cb there): its function for a fresh chunk, that function's argument, and the words the game
 * keeps free at a chunk's end (its link to the next chunk goes there). The game makes its flip in the render thread's
 * buffer: its flip function is handed the render context + CONTEXT_CB, and the buffer's function has the context as
 * its argument. Where a buffer has both it is that one, and a fresh chunk may be asked for: what the game does when a
 * chunk is full, and what core/motion.c and core/fsr3.c do on the render thread. The game's function gives a chunk
 * of its own size whatever is asked (GTA VI: a multiple of 64 KiB), so what came is looked at again */
struct grow_cb {
    uint32_t *bottom, *top, *up, *down;
    uint64_t grow, grow_arg;
    uint32_t held;
};
#define CONTEXT_CB    0x12610u

_Static_assert(OFF_PACK_FILE % 16u == 0 && OFF_PACK % 0x100u == 0 && OFF_PACK_FILE >= GPU_BYTES_WANT &&
               OFF_PACK_FILE < OFF_PACK && OFF_PACK < PACK_END && PACK_END <= GPU_BYTES_PACK,
               "the pack's places lie in the upper half of the larger GPU block");
_Static_assert(FRAME_RING >= 2 && FRAME_RING <= NG_GRAPH_RING_MAX, "the graph's ring is NG's frame ring");
_Static_assert(ZERO_STEP % 64u == 0 && GPU_ALIGN % 64u == 0, "the work memory is cleared in whole cache lines");

typedef int (*open_fn)(const char *, int);
typedef int64_t (*read_fn)(int, void *, uint64_t);
typedef int (*close_fn)(int);

static struct ng_graph graph;
static uint32_t state;      /* enum ng_pack_state */
static uint32_t state_why;  /* enum ng_pack_why, as said with the state */
static int there;           /* the file could be opened when the core started */
static int file_why = -1;   /* -1 not read yet, 0 read and whole (file_bytes), else why not (enum ng_pack_why) */
static int32_t file_detail;
static uint32_t file_bytes;
static uint8_t *work;
static uint64_t work_bytes, zeroed;
static int64_t work_phys;
static uint32_t gens_max, run_w, run_h, most_real, most_added;
static uint32_t words_real, words_added; /* the command words of the longest list of each kind, as pack_emit puts them */
static uint32_t need_last;  /* the free words the last frame asked for */
static uint32_t chunk_room; /* the free words of the last fresh chunk the game gave (0: none asked yet) */
static uint32_t fit_run, fit_need, sticks, good_run; /* pack_watch */
static uint64_t last_flip;
static int seen;            /* last_flip is a flip the pack's passes ran in */
static uint32_t last_format;
static uint32_t plan_count, short_run, started;

static struct ng_pack_report *rep(void)
{
    return pace_pack_report();
}

static void say(uint32_t st, uint32_t why, int32_t detail)
{
    struct ng_pack_report *const r = rep();
    state = st, state_why = why;
    r->state = st, r->why = why, r->detail = detail, r->there = (uint32_t)there;
}

/* the command buffer had no room, frame after frame: MOTION runs until pack_watch lets the pack try again */
static int stopped_for_room(void)
{
    return state == NG_PACK_UNFIT && state_why == NG_PACK_CMD_ROOM;
}

/* core/entry.c, before NG's GPU block is asked: 1 = the pack's file can be opened */
int pack_file_there(void)
{
    there = 0;
    if (g->fn_open && g->fn_read && g->fn_close) {
        const int fd = ((open_fn)g->fn_open)(PACK_PATH, 0);
        if (fd >= 0) {
            ((close_fn)g->fn_close)(fd);
            there = 1;
        }
    }
    return there;
}

/* the file into its place in NG's GPU block, once. 0, or why not */
static int file_take(void)
{
    uint8_t *const to = gpu + OFF_PACK_FILE;
    const int fd = ((open_fn)g->fn_open)(PACK_PATH, 0);
    if (fd < 0)
        return NG_PACK_NO_FILE;
    uint64_t got = 0;
    int64_t n = 1;
    while (got < PACK_FILE_MAX && n > 0) {
        n = ((read_fn)g->fn_read)(fd, to + got, PACK_FILE_MAX - got);
        if (n > 0)
            got += (uint64_t)n;
    }
    uint8_t more = 0;
    const int over = got == PACK_FILE_MAX && ((read_fn)g->fn_read)(fd, &more, 1) > 0;
    ((close_fn)g->fn_close)(fd);
    if (over)
        return NG_PACK_TOO_LARGE;
    if (n < 0 || got < sizeof(struct ngp_header))
        return NG_PACK_READ;
    file_bytes = (uint32_t)got;
    const int rc = ng_graph_check(to, got);
    if (rc != 0) {
        file_detail = rc;
        return NG_PACK_BAD;
    }
    return 0;
}

/* the work memory, counted first (as core/fsr3.c work_take): 0 = taken, else why not */
static int work_take(uint64_t bytes)
{
    uint64_t free_bytes = 0;
    int64_t free_at = 0, phys = 0;
    if (g->fn_avail_direct &&
        ((avail_fn)g->fn_avail_direct)(0, (int64_t)g->direct_end, GPU_ALIGN, &free_at, &free_bytes) == 0 &&
        free_bytes < bytes + MOTION_RESERVE)
        return NG_PACK_MEM_FREE; /* the game keeps what it needs */
    int32_t rc = -1;
    for (int32_t type = 0; type <= 12 && rc != 0; type += 12)
        rc = ((alloc_fn)g->fn_alloc_direct)(0, (int64_t)g->direct_end, bytes, GPU_ALIGN, type, &phys);
    if (rc != 0)
        return NG_PACK_MEM_ALLOC;
    void *at = 0;
    if (((map_fn)g->fn_map_direct)(&at, bytes, 0x33, 0, phys, GPU_ALIGN) != 0 || !at) {
        if (g->fn_release_direct)
            ((release_fn)g->fn_release_direct)(phys, bytes);
        return NG_PACK_MEM_MAP;
    }
    work = at, work_bytes = bytes, work_phys = phys;
    g->motion_phys = (uint64_t)phys, g->motion_bytes = bytes;
    g->motion_base = (uint64_t)(uintptr_t)at; /* last: from here on the stub gives it back at the stop */
    return 0;
}

static void give_back(void)
{
    if (!work)
        return;
    g->motion_base = 0; /* first: the stub must not give it back again */
    if (g->fn_munmap && g->fn_release_direct && ((int32_t (*)(void *, uint64_t))g->fn_munmap)(work, work_bytes) == 0)
        ((release_fn)g->fn_release_direct)(work_phys, work_bytes);
    g->motion_phys = g->motion_bytes = 0;
    work = 0, work_bytes = 0;
}

/* zeros past the processor's cache, so the GPU reads them: `bytes` a multiple of 64 */
static void zero(uint8_t *at, uint64_t bytes)
{
    const uint64_t none = 0;
    for (uint64_t i = 0; i < bytes; i += 8)
        __asm__ volatile("movnti %1, (%0)" : : "r"(at + i), "r"(none) : "memory");
    __asm__ volatile("sfence" : : : "memory");
}

/* first use: the file, the graph for this frame size, the work memory. Never 1 at once: the memory is cleared first */
static int start(uint32_t count)
{
    struct ng_pack_report *const r = rep();
    if (g->gpu_bytes < PACK_END) { /* no file as the game started, or the larger block was refused */
        say(NG_PACK_UNFIT, there ? NG_PACK_GPU_BLOCK : NG_PACK_NO_FILE, (int32_t)(g->gpu_bytes >> 16));
        return 0;
    }
    if (file_why < 0)
        file_why = file_take();
    r->file_bytes = file_bytes;
    if (file_why != 0) {
        say(NG_PACK_UNFIT, (uint32_t)file_why, file_detail);
        return 0;
    }
    /* two added frames only in the mode "40 to 120" (core/show.c), as this start runs it */
    gens_max = mode_run() == 1 || count > 1 ? 2 : 1;
    run_w = shown_w, run_h = shown_h;
    const struct ngp_header *const h = (const struct ngp_header *)(gpu + OFF_PACK_FILE);
    r->frame_w = h->frame_w, r->frame_h = h->frame_h;
    const int rc = ng_graph_open(&graph, gpu + OFF_PACK_FILE, file_bytes, run_w, run_h, gens_max, FRAME_RING, WORK_ALIGN);
    if (rc == -100) {
        say(NG_PACK_UNFIT, NG_PACK_FRAME, (int32_t)(h->frame_w << 16 | h->frame_h));
        return 0;
    }
    if (rc != 0) {
        say(NG_PACK_UNFIT, rc <= -101 ? NG_PACK_FIT : NG_PACK_BAD, rc);
        return 0;
    }
    r->fixed_bytes = (uint32_t)graph.fixed_bytes;
    if (graph.fixed_bytes > PACK_END - OFF_PACK) {
        say(NG_PACK_UNFIT, NG_PACK_FIT, (int32_t)graph.fixed_bytes);
        return 0;
    }
    if (graph.address32_hi != shader->address32_hi || !ng_graph_reach(&graph, (uint64_t)(uintptr_t)gpu + OFF_PACK)) {
        say(NG_PACK_UNFIT, NG_PACK_REACH, (int32_t)graph.address32_hi);
        return 0;
    }
    most_real = most_added = 0;
    words_real = words_added = 0;
    for (uint32_t i = 0; i < h->list_count; i++) {
        const struct ngp_list *const l = &graph.lists[i];
        const uint32_t words = ng_graph_list_words(&graph, i, 1); /* every pass with its flush, as pack_emit puts them */
        if (l->kind == NGP_REAL && l->pass_count > most_real)
            most_real = l->pass_count;
        if (l->kind == NGP_REAL && words > words_real)
            words_real = words;
        if (l->kind == NGP_ADDED_LIST && l->pass_count > most_added)
            most_added = l->pass_count;
        if (l->kind == NGP_ADDED_LIST && words > words_added)
            words_added = words;
    }
    r->passes = most_real + most_added;
    const uint64_t bytes = ((graph.images_bytes ? graph.images_bytes : 1u) + GPU_ALIGN - 1) & ~(uint64_t)(GPU_ALIGN - 1);
    r->images_bytes = bytes;
    const int why = work_take(bytes);
    if (why != 0) {
        say(NG_PACK_REFUSED, (uint32_t)why, (int32_t)(bytes >> 20));
        return 0;
    }
    r->starts = ++started;
    zeroed = 0;
    seen = 0, short_run = 0, plan_count = 0;
    say(NG_PACK_ZERO, 0, 0);
    return 0;
}

/* the work memory cleared a step further; with all of it clear the graph's fixed part is written. 1 = the pack runs */
static int zero_more(void)
{
    if (zeroed < work_bytes) {
        const uint64_t step = work_bytes - zeroed < ZERO_STEP ? work_bytes - zeroed : ZERO_STEP;
        zero(work + zeroed, step);
        zeroed += step;
        if (zeroed < work_bytes)
            return 0;
    }
    uint8_t *const fixed = gpu + OFF_PACK;
    if (ng_graph_place(&graph, fixed, (uint64_t)(uintptr_t)fixed, (uint64_t)(uintptr_t)work) != 0) {
        give_back();
        say(NG_PACK_UNFIT, NG_PACK_REACH, -1);
        return 0;
    }
    flush(fixed, graph.fixed_bytes);
    say(NG_PACK_ON, 0, 0);
    return 1;
}

/* the work memory is the pack's (struct ng_shared motion_*, as only one generator holds work memory) */
int pack_holds(void)
{
    return work != 0;
}

/* this frame's added frames fit what the pack started with: as many as its ring's places are for, at the shown size
 * its file is for. Else core/show.c gives its memory back once nothing of it is in flight, and it starts anew */
int pack_fits(uint32_t count)
{
    return !work || (count <= gens_max && shown_w == run_w && shown_h == run_h);
}

/* core/show.c: nothing of the pack is in flight. Its memory goes back; asked again, it starts anew (the file is not
 * read again). A pack the command buffer had no room for stays out until pack_watch lets it try again */
void pack_drop(void)
{
    give_back();
    plan_count = 0, seen = 0;
    if (!stopped_for_room())
        say(NG_PACK_OFF, 0, 0);
}

/* Generator is FSR3 (now): the pack rests unless it still holds memory (core/show.c gives that back first). A
 * refusal is kept only while Generator stays MOTION: set to MOTION again, the pack tries again at once */
void pack_unchosen(void)
{
    if (!work && state > NG_PACK_OFF) {
        sticks = 0, fit_run = 0;
        say(NG_PACK_OFF, 0, 0);
    }
}

/* The pack is asked for and cannot run: MOTION, in whose place it stands, runs (core/show.c). Without the file at the start that is so
 * from the first frame on, before anything else is looked at. What start() refuses before it takes anything is known
 * here already, so a pack that cannot run never makes another generator give its memory back for nothing */
int pack_fallback(void)
{
    if (state == NG_PACK_REFUSED || state == NG_PACK_UNFIT)
        return 1;
    if (!there) {
        say(NG_PACK_UNFIT, NG_PACK_NO_FILE, 0);
        return 1;
    }
    if (!work && overlay_shader && (g->gpu_bytes < PACK_END || file_why > 0)) {
        if (g->gpu_bytes < PACK_END)
            say(NG_PACK_UNFIT, there ? NG_PACK_GPU_BLOCK : NG_PACK_NO_FILE, (int32_t)(g->gpu_bytes >> 16));
        else
            say(NG_PACK_UNFIT, (uint32_t)file_why, file_detail);
        return 1;
    }
    return 0;
}

/* The free words of the game's command buffer; *grows: it is the render thread's and a fresh chunk can be asked for
 * (struct grow_cb), and the words the game keeps at the chunk's end are not counted */
static uint64_t room_of(const struct cb_head *cb, int *grows)
{
    const struct grow_cb *const c = (const struct grow_cb *)cb;
    *grows = 0;
    if (!cb->bottom || cb->bottom > cb->up || cb->up > cb->down)
        return 0;
    const uint64_t room = (uint64_t)(cb->down - cb->up);
    if (!c->grow || c->grow_arg + CONTEXT_CB != (uint64_t)(uintptr_t)cb)
        return room;
    *grows = 1;
    return room > c->held ? room - c->held : 0;
}

/* core/show.c, each frame of the game while Generator is MOTION, before a generator is picked. A pack that was stopped
 * because the command buffer had no room, whose memory went back and in whose place MOTION runs: once the buffer had
 * the room in fit_need frames in a row it is asked for again, and core/show.c gen_pick takes MOTION's memory back
 * and starts it as at a change of the setting */
void pack_watch(const struct cb_head *cb)
{
    if (work || !stopped_for_room())
        return;
    int grows;
    fit_run = room_of(cb, &grows) >= need_last ? fit_run + 1 : 0;
    if (fit_run < fit_need)
        return;
    fit_run = 0;
    rep()->retries++;
    say(NG_PACK_OFF, 0, 0);
}

/* Can the pack make this frame's added frames (into NG's buffers `buffers`, the game's newer frame being its buffer
 * `index`)? 1: planned, pack_emit puts the passes. 2: a first frame: the passes fill the pack's history and the caller
 * shows the mix. 0: the caller shows something else, and nothing of the pack runs this frame. */
int pack_ready(const uint32_t *buffers, uint32_t count, uint32_t index, int idle, struct cb_head *cb)
{
    (void)idle;
    struct ng_pack_report *const r = rep();
    plan_count = 0;
    if (state == NG_PACK_NONE || state == NG_PACK_OFF) /* core/show.c asks only while Generator is MOTION */
        say(NG_PACK_WAIT, 0, 0);
    if ((state != NG_PACK_WAIT && state != NG_PACK_ON && state != NG_PACK_ZERO) || !overlay_shader)
        return 0; /* overlay_shader: set when the tile test passed */
    if (state == NG_PACK_WAIT)
        start(count);
    if (state != NG_PACK_ON && !(state == NG_PACK_ZERO && zero_more()))
        return 0;
    if (count > gens_max || count == 0 || shown_w != run_w || shown_h != run_h)
        return 0;
    if (hdr_pending()) /* the frames' encoding may change (core/hdr.c): none of them into the pack's history */
        return 0;
    /* the room in the game's command buffer, before anything of this frame is written: its passes all go in, or none.
     * The passes' words to the word, not the most a pass can take (a 4K LSFG 4 pack: 22,005 words, not 27,639): the
     * longest list of each kind (the state moves after this, and a first frame runs less), a word more for each call
     * of the game's space function (core/util.c put), and ROOM_REST */
    const uint32_t passes = most_real + count * most_added;
    const uint32_t need = words_real + count * words_added + (passes + EMIT_BATCH - 1) / EMIT_BATCH + ROOM_REST;
    int grows;
    uint64_t room = room_of(cb, &grows);
    r->room = room > 0xffffffffu ? 0xffffffffu : (uint32_t)room;
    r->need = need_last = need;
    if (!r->room_low || r->room < r->room_low)
        r->room_low = r->room;
    /* too little left of the game's chunk: a fresh one, from the game's own function (struct grow_cb). It ends the
     * chunk as the game ends a full one, so what the frame put so far runs first, then what follows here. Not asked
     * again where the last fresh chunk was too small itself: the next would be no larger */
    if (room < need && grows && (!chunk_room || chunk_room >= need)) {
        const struct grow_cb *const c = (const struct grow_cb *)cb;
        ((void (*)(struct cb_head *, uint64_t, uint64_t))(uintptr_t)c->grow)(cb, (uint64_t)c->held + need, c->grow_arg);
        room = room_of(cb, &grows);
        chunk_room = room > 0xffffffffu ? 0xffffffffu : (uint32_t)room;
        r->grown++, r->chunk = chunk_room;
    }
    if (room < need) {
        r->no_room++;
        good_run = 0;
        if (++short_run >= NG_PACK_SHORT) { /* no room for the pack, frame after frame: MOTION, until pack_watch */
            fit_run = 0, fit_need = RETRY_FIT << (sticks < RETRY_TWICE ? sticks : RETRY_TWICE);
            sticks++;
            say(NG_PACK_UNFIT, NG_PACK_CMD_ROOM, (int32_t)r->room);
        }
        return 0;
    }
    short_run = 0;
    if (good_run < 2 * RETRY_FIT && ++good_run == 2 * RETRY_FIT)
        sticks = 0;
    /* a start, a pause, a frame of the game the pack did not see, or frames in the other encoding: a first frame */
    const uint64_t flip = g->flips;
    const uint32_t format = hdr_format();
    if (!seen || flip != last_flip + 1 || format != last_format) {
        ng_graph_restart(&graph);
        r->restarts += r->generated || r->first;
    }
    struct ng_image newer, older, added[2];
    ng_image_tiled(&newer, format, shown_w, shown_h); /* 8 or 10 bits a channel (core/hdr.c) */
    older = newer;
    newer.address = launch->game_buffer[index];
    older.address = text_older(index); /* without NG's text: its copy from before the text went in (core/text.c) */
    for (uint32_t j = 0; j < count && j < 2; j++) {
        added[j] = newer;
        added[j].address = launch->block_at[buffers[j]];
    }
    const float phase[2] = { count == 2 ? 1.0f / 3.0f : 0.5f, 2.0f / 3.0f };
    /* the scratch: the first added frame's buffer; the frame's list runs before the list that writes that frame. A
     * first frame shows the mix in that buffer (core/show.c): with two added frames the scratch is the turn's second
     * buffer then, which nothing shows; with one there is no other, and the store lands on the mix (a pack that
     * stores a copy of the newer frame there shows that frame twice, once) */
    const int first = graph.frames == 0;
    const struct ng_graph_io io = { &newer, &older, &added[first && count == 2 ? 1 : 0], added, phase, count };
    uint8_t *const fixed = gpu + OFF_PACK;
    const uint32_t n = ng_graph_frame(&graph, fixed, (uint64_t)(uintptr_t)fixed, &io);
    if (!n) { /* never: the images are the pack's frame size (start) */
        seen = 0;
        return 0;
    }
    flush(fixed + graph.ring_at + (uint64_t)graph.place * graph.ring_step, graph.ring_step);
    seen = 1, last_flip = flip, last_format = format;
    plan_count = n;
    if (!ng_graph_adds(&graph)) {
        r->first++;
        return 2;
    }
    r->generated++;
    return 1;
}

/* the passes pack_ready planned, each with a flush at its end (as FSR3's by default), a barrier where the graph has
 * one. 0, or fail() was called */
int pack_emit(struct cb_head *cb)
{
    uint32_t words_all = 0;
    for (uint32_t i = 0; i < plan_count;) {
        uint32_t words[EMIT_BATCH * NG_GRAPH_EMIT_WORDS];
        struct ng_words w = { words, words + sizeof words / sizeof words[0], 0 };
        for (uint32_t k = 0; k < EMIT_BATCH && i < plan_count; k++, i++)
            if (ng_graph_emit(&graph, (uint64_t)(uintptr_t)gpu + OFF_PACK, i, &w, 1) != 0) {
                fail(NG_FAIL_CMD_SPACE, -7);
                return -1;
            }
        words_all += (uint32_t)(w.at - words);
        if (put(cb, words, (uint32_t)(w.at - words)) != 0)
            return -1;
    }
    rep()->words = words_all;
    plan_count = 0;
    return 0;
}

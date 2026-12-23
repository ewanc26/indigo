/*
 * Host snapshot renderer. Replays Indigo's display lists into PNGs without a
 * GPU or emulator. Glyphs are baked from a stand-in font, so text shapes and
 * widths approximate the 3DS system font; use the emulator for pixel truth.
 *
 *   snapshot <output-dir>
 *   snapshot --bench [iterations]
 *
 * --bench times indigo_layout_build over the same fixtures without rendering,
 * so a layout change can be compared on one machine. It is host work, not a
 * frame rate on a 3DS.
 */
#include "app/app.h"
#include "gfx/canvas.h"
#include "input/input.h"
#include "ui/layout.h"

#include "snapshot_font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define TEXT_SCALE_BASE 1.25f

typedef struct {
    int w;
    int h;
    uint8_t *px; /* RGBA */
} image;

static image
image_new(int w, int h)
{
    image img = {w, h, calloc((size_t) w * (size_t) h, 4)};

    if (!img.px) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }

    for (int i = 0; i < w * h; i++) {
        img.px[i * 4 + 3] = 255;
    }

    return img;
}

static void
blend(image *img, int x, int y, uint32_t rgba, float coverage)
{
    if (x < 0 || y < 0 || x >= img->w || y >= img->h) {
        return;
    }

    float a = coverage * (float) (rgba & 0xff) / 255.0f;
    uint8_t *p = &img->px[((size_t) y * (size_t) img->w + (size_t) x) * 4];

    for (int c = 0; c < 3; c++) {
        float src = (float) ((rgba >> (24 - 8 * c)) & 0xff);
        p[c] = (uint8_t) lroundf(src * a + (float) p[c] * (1.0f - a));
    }
}

/* An image command on the host has no decoded pixels to show, so it draws its
 * placeholder: exactly what the 3DS backend draws for an image that has not
 * arrived. That is the point of the placeholder being stored on the command --
 * the two backends cannot disagree about what an unloaded image looks like. */
static void
draw_image(image *img, const indigo_cmd *cmd)
{
    int x0 = (int) lroundf(cmd->x);
    int y0 = (int) lroundf(cmd->y);
    int x1 = (int) lroundf(cmd->x + cmd->w);
    int y1 = (int) lroundf(cmd->y + cmd->h);

    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            blend(img, x, y, cmd->color, 1.0f);
        }
    }
}

static void
draw_rect(image *img, const indigo_cmd *cmd)
{
    int x0 = (int) lroundf(cmd->x);
    int y0 = (int) lroundf(cmd->y);
    int x1 = (int) lroundf(cmd->x + cmd->w);
    int y1 = (int) lroundf(cmd->y + cmd->h);

    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) {
            blend(img, x, y, cmd->color, 1.0f);
        }
    }
}

static float
sample(const snapshot_glyph *g, float sx, float sy)
{
    if (sx < 0 || sy < 0 || sx > (float) g->w - 1 || sy > (float) g->h - 1) {
        return 0.0f;
    }

    int x0 = (int) sx;
    int y0 = (int) sy;
    int x1 = x0 + 1 < g->w ? x0 + 1 : x0;
    int y1 = y0 + 1 < g->h ? y0 + 1 : y0;
    float fx = sx - (float) x0;
    float fy = sy - (float) y0;
    const uint8_t *d = &snapshot_glyph_data[g->offset];
    float top = (float) d[y0 * g->w + x0] * (1 - fx) + (float) d[y0 * g->w + x1] * fx;
    float bot = (float) d[y1 * g->w + x0] * (1 - fx) + (float) d[y1 * g->w + x1] * fx;

    return (top * (1 - fy) + bot * fy) / 255.0f;
}

static float
draw_run(image *img, const char *text, unsigned from, unsigned to, float pen,
         const indigo_cmd *cmd, uint32_t color)
{
    float scale = cmd->scale * TEXT_SCALE_BASE;

    for (const char *s = text + from; s < text + to; s++) {
        unsigned char ch = (unsigned char) *s;

        if (ch < 32 || ch > 126) {
            ch = '?';
        }

        const snapshot_glyph *g = &snapshot_glyphs[ch - 32];

        if (g->w) {
            int dx0 = (int) floorf(pen + (float) g->x * scale);
            int dy0 = (int) floorf(cmd->y + (float) g->y * scale);
            int dw = (int) ceilf((float) g->w * scale);
            int dh = (int) ceilf((float) g->h * scale);

            for (int y = 0; y < dh; y++) {
                for (int x = 0; x < dw; x++) {
                    float cov = sample(g, ((float) x + 0.5f) / scale - 0.5f,
                                       ((float) y + 0.5f) / scale - 0.5f);

                    if (cov > 0.0f) {
                        blend(img, dx0 + x, dy0 + y, color, cov);
                    }
                }
            }
        }

        pen += (float) g->advance * scale;
    }
    return pen;
}

static void
draw_qr(image *img, const indigo_canvas *canvas, const indigo_cmd *cmd)
{
    int px = (int) cmd->w;
    int size = (int) cmd->qr_size;
    int side = (size + 8) * px;
    indigo_cmd rect = {.kind = INDIGO_CMD_RECT, .x = cmd->x, .y = cmd->y,
                       .w = (float) side, .h = (float) side,
                       .color = INDIGO_RGBA(255, 255, 255, 255)};
    draw_rect(img, &rect);
    for (int row = 0; row < size; row++) {
        int col = 0;
        while (col < size) {
            int start;
            while (col < size && !canvas->qr[row * size + col]) col++;
            start = col;
            while (col < size && canvas->qr[row * size + col]) col++;
            if (col > start) {
                rect.x = cmd->x + (float) (start + 4) * (float) px;
                rect.y = cmd->y + (float) (row + 4) * (float) px;
                rect.w = (float) (col - start) * (float) px;
                rect.h = (float) px;
                rect.color = INDIGO_RGBA(0, 0, 0, 255);
                draw_rect(img, &rect);
            }
        }
    }
}

static void
draw_text(image *img, const indigo_canvas *canvas, const indigo_cmd *cmd)
{
    indigo_segment segs[2 * INDIGO_CANVAS_MAX_SPANS + 1];
    unsigned n = indigo_canvas_segments(canvas, cmd, segs);
    const char *text = indigo_canvas_cmd_text(canvas, cmd);
    float pen = cmd->x;

    for (unsigned i = 0; i < n; i++) {
        pen = draw_run(img, text, segs[i].start, segs[i].end, pen, cmd, segs[i].color);
    }
}

static image
render(const indigo_canvas *canvas)
{
    image img = image_new(canvas->width, canvas->height);

    for (unsigned i = 0; i < canvas->count; i++) {
        const indigo_cmd *cmd = &canvas->cmds[i];

        if (cmd->kind == INDIGO_CMD_RECT) {
            draw_rect(&img, cmd);
        } else if (cmd->kind == INDIGO_CMD_IMAGE) {
            draw_image(&img, cmd);
        } else if (cmd->kind == INDIGO_CMD_QR) {
            draw_qr(&img, canvas, cmd);
        } else {
            draw_text(&img, canvas, cmd);
        }
    }

    return img;
}

static uint32_t
crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    crc = ~crc;

    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];

        for (int k = 0; k < 8; k++) {
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        }
    }

    return ~crc;
}

static void
put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t) (v >> 24);
    p[1] = (uint8_t) (v >> 16);
    p[2] = (uint8_t) (v >> 8);
    p[3] = (uint8_t) v;
}

static void
write_chunk(FILE *f, const char *type, const uint8_t *data, size_t len)
{
    uint8_t head[8];
    uint8_t tail[4];
    uint32_t crc;

    put32(head, (uint32_t) len);
    memcpy(head + 4, type, 4);
    crc = crc32_update(0, head + 4, 4);
    crc = crc32_update(crc, data, len);
    put32(tail, crc);
    fwrite(head, 1, 8, f);
    if (len > 0) {
        fwrite(data, 1, len, f); /* an empty chunk has no data, and data may be NULL */
    }
    fwrite(tail, 1, 4, f);
}

/* Uncompressed (stored) deflate keeps the writer dependency-free. */
static int
write_png(const char *path, const image *img)
{
    FILE *f = fopen(path, "wb");

    if (!f) {
        return -1;
    }

    size_t row = 1 + (size_t) img->w * 3;
    size_t raw_len = row * (size_t) img->h;
    uint8_t *raw = malloc(raw_len);
    size_t blocks = (raw_len + 65534) / 65535;
    size_t z_len = 2 + raw_len + blocks * 5 + 4;
    uint8_t *z = malloc(z_len);

    if (!raw || !z) {
        fclose(f);
        free(raw);
        free(z);
        return -1;
    }

    for (int y = 0; y < img->h; y++) {
        raw[(size_t) y * row] = 0;

        for (int x = 0; x < img->w; x++) {
            memcpy(&raw[(size_t) y * row + 1 + (size_t) x * 3],
                   &img->px[((size_t) y * (size_t) img->w + (size_t) x) * 4], 3);
        }
    }

    size_t zp = 0;
    uint32_t a = 1;
    uint32_t b = 0;

    z[zp++] = 0x78;
    z[zp++] = 0x01;

    for (size_t off = 0; off < raw_len; off += 65535) {
        size_t n = raw_len - off < 65535 ? raw_len - off : 65535;

        z[zp++] = (off + n >= raw_len) ? 1 : 0;
        z[zp++] = (uint8_t) (n & 0xff);
        z[zp++] = (uint8_t) (n >> 8);
        z[zp++] = (uint8_t) (~n & 0xff);
        z[zp++] = (uint8_t) ((~n >> 8) & 0xff);
        memcpy(z + zp, raw + off, n);
        zp += n;
    }

    for (size_t i = 0; i < raw_len; i++) {
        a = (a + raw[i]) % 65521u;
        b = (b + a) % 65521u;
    }

    put32(z + zp, (b << 16) | a);
    zp += 4;

    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    uint8_t ihdr[13];

    put32(ihdr, (uint32_t) img->w);
    put32(ihdr + 4, (uint32_t) img->h);
    ihdr[8] = 8;
    ihdr[9] = 2;
    ihdr[10] = 0;
    ihdr[11] = 0;
    ihdr[12] = 0;

    fwrite(sig, 1, 8, f);
    write_chunk(f, "IHDR", ihdr, sizeof(ihdr));
    write_chunk(f, "IDAT", z, zp);
    write_chunk(f, "IEND", NULL, 0);

    free(raw);
    free(z);
    return fclose(f);
}

/* Both screens as stacked on the console: bottom centred under the top.
 *
 * No gap between them. The result is 400x480, the shape Universal-DB serves
 * and Universal-Updater expects: its screenshot viewer treats anything taller
 * than 240 as the two screens and splits it at height / 2, so a gap would put
 * the split through the bottom screen instead of on the real boundary. */
static image
composite(const image *top, const image *bottom)
{
    image out = image_new(top->w, top->h + bottom->h);
    int bx = (top->w - bottom->w) / 2;

    for (int y = 0; y < top->h; y++) {
        memcpy(&out.px[(size_t) y * (size_t) out.w * 4], &top->px[(size_t) y * (size_t) top->w * 4],
               (size_t) top->w * 4);
    }

    for (int y = 0; y < bottom->h; y++) {
        memcpy(&out.px[((size_t) (top->h + y) * (size_t) out.w + (size_t) bx) * 4],
               &bottom->px[(size_t) y * (size_t) bottom->w * 4], (size_t) bottom->w * 4);
    }

    return out;
}

typedef struct {
    const char *name;
    indigo_screen screen;
    bool touching;
    int touch_x;
    int touch_y;
    int timeline; /* 0 none, 1 populated, 2 loading, 3 error */
    unsigned select;
    bool alt_text; /* the accessibility setting, off unless a scenario says so */
} scenario;

/* Facet byte ranges follow the text, the way Wolfram reports them. */
static void
add_facet(indigo_post *p, indigo_facet_kind kind, const char *needle, const char *target)
{
    const char *at = strstr(p->text, needle);

    if (!at || p->facet_count >= INDIGO_POST_FACETS_MAX) {
        return;
    }
    {
        indigo_post_facet *f = &p->facets[p->facet_count];

        f->kind = kind;
        f->start = (unsigned) (at - p->text);
        f->end = f->start + (unsigned) strlen(needle);
        indigo_copy_utf8(f->target, sizeof f->target, target);
        p->facet_count++;
    }
}

static void
add_post(indigo_timeline *t, const char *name, const char *handle, const char *text,
         const char *reposter, unsigned likes, bool liked, bool link)
{
    indigo_post p;

    memset(&p, 0, sizeof p);
    snprintf(p.uri, sizeof p.uri, "at://did:plc:fake/app.bsky.feed.post/%u", t->count);
    snprintf(p.cid, sizeof p.cid, "bafy%u", t->count);
    indigo_copy_utf8(p.display_name, sizeof p.display_name, name);
    indigo_copy_utf8(p.handle, sizeof p.handle, handle);
    /* An avatar URL per author, so the snapshots show what the row looks like
     * with a face pending. The host has no pixels, so what appears is the
     * placeholder -- which is the point: it is what a reader sees on a cold
     * cache, and it is the only chance to see it without a 3DS. */
    snprintf(p.avatar, sizeof p.avatar,
             "https://cdn.bsky.app/img/avatar/plain/did:plc:fake/%s@jpeg", handle);
    indigo_copy_utf8(p.text, sizeof p.text, text);
    indigo_copy_utf8(p.reposted_by, sizeof p.reposted_by, reposter);
    p.like_count = likes;
    p.repost_count = likes / 3;
    p.reply_count = likes / 5;
    if (liked) {
        indigo_copy_utf8(p.like_uri, sizeof p.like_uri, "at://did:plc:fake/app.bsky.feed.like/1");
    }
    if (link) {
        add_facet(&p, INDIGO_FACET_LINK, "https://github.com/ewanc26/indigo",
                  "https://github.com/ewanc26/indigo");
        indigo_copy_utf8(p.embed_note, sizeof p.embed_note, "Link card: Wolfram on GitHub");
        p.embed_kind = INDIGO_EMBED_LINK;
        indigo_copy_utf8(p.embed_title, sizeof p.embed_title,
                         "Wolfram, a C AT Protocol SDK, and the Indigo client built on it");
        indigo_copy_utf8(p.embed_uri, sizeof p.embed_uri,
                         "https://github.com/ewanc26/wolfram");
        /* A link card with a picture in it is the ordinary case: the site put
         * an og:image on the page, and Bluesky passes it through. */
        snprintf(p.embed_thumb, sizeof p.embed_thumb,
                 "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:fake/card@jpeg");
    }
    indigo_timeline_append(t, &p);
}

static void
fill_timeline(indigo_timeline *t, int kind, unsigned select)
{
    indigo_timeline_init(t);
    if (kind == 0) {
        return; /* no posts: the menu then offers only its app actions */
    }
    if (kind == 2) {
        indigo_timeline_begin_fetch(t, true);
        return;
    }
    if (kind == 3) {
        indigo_timeline_fail_fetch(t, "Could not reach the network.");
        return;
    }
    if (kind == 4) {
        /* One video post: its poster, shaped 16:9 the way the server declares
         * it, and the line saying it cannot play. The host has no pixels, so
         * the poster is the placeholder, which is the layout that matters. */
        indigo_post *p;

        add_post(t, "Video", "video.example", "A clip from the river walk.", "", 3, false, false);
        p = &t->posts[0];
        p->embed_kind = INDIGO_EMBED_VIDEO;
        snprintf(p->embed_thumb, sizeof p->embed_thumb,
                 "https://video.bsky.app/watch/did:plc:fake/bafyvideo/thumbnail.jpg");
        p->embed_w = 16;
        p->embed_h = 9;
        return;
    }
    if (kind == 13) {
        /* Posts and a failure at the same time, which is the state the header
         * bar's status text and the viewer button have to share. */
        fill_timeline(t, 1, select);
        indigo_timeline_fail_fetch(t, "Could not reach the network.");
        return;
    }
    add_post(t, "Ewan Croft", "ewancroft.uk",
             "@rhi.example.social thanks for the bug reports. Read more at "
             "https://github.com/ewanc26/indigo and tag it #indigo3ds. The 3DS is "
             "surprisingly pleasant to write C for.",
             "", 42, false, true);
    {
        /* Mentions and tags only exist in the sample post, to exercise the
         * More menu's facet targets. */
        indigo_post *p = &t->posts[0];

        add_facet(p, INDIGO_FACET_MENTION, "@rhi.example.social",
                  "did:plc:rhi0000000000000000000000000");
        add_facet(p, INDIGO_FACET_TAG, "#indigo3ds", "indigo3ds");
    }
    add_post(t, "Rhiannon", "rhi.example.social", "Morning walk by the river, very cold and very clear.",
             "Ewan Croft", 7, true, false);
    add_post(t, "Cobalt", "cobalt.example", "Wii U client update: the feed now parses through Wolfram.",
             "", 18, false, false);
    add_post(t, "A very long display name that keeps going", "long.handle.example.com",
             "Short one.", "", 3, false, false);
    add_post(t, "Dev Log", "devlog.example", "Fifth post, to prove scrolling keeps the selection visible.",
             "", 0, false, false);
    {
        /* The embeds the detail screen draws. Their thumbnails are placeholders
         * here for the same reason the avatars' are: the host has no pixels, and
         * the placeholder is what a reader sees on a cold cache anyway. */
        indigo_post *photo = &t->posts[1];
        indigo_post *gallery = &t->posts[2];

        photo->embed_kind = INDIGO_EMBED_IMAGE;
        indigo_copy_utf8(photo->embed_note, sizeof photo->embed_note, "[1 image]");
        indigo_copy_utf8(photo->embed_alt, sizeof photo->embed_alt,
                         "The river at dawn, frost on the railings.");
        snprintf(photo->embed_thumb, sizeof photo->embed_thumb,
                 "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:fake/river@jpeg");
        photo->embed_w = 3; /* portrait: the box has to be tall, not wide */
        photo->embed_h = 4;

        /* Four images, one drawn: the count is what tells the reader that. */
        gallery->embed_kind = INDIGO_EMBED_IMAGE;
        gallery->embed_count = 4;
        indigo_copy_utf8(gallery->embed_note, sizeof gallery->embed_note, "[4 images]");
        snprintf(gallery->embed_thumb, sizeof gallery->embed_thumb,
                 "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:fake/wiiu@jpeg");
        gallery->embed_w = 16;
        gallery->embed_h = 9;
    }
    indigo_timeline_finish_fetch(t, "cursor");
    indigo_timeline_select(t, select, INDIGO_TIMELINE_ROWS);
}

static void
fill_social(indigo_app *app, const scenario *s)
{
    if (s->timeline == 12) {
        /* A saved feed open on the home screen: the title is the feed's name
         * and B returns to the picker. The posts are the standard fill -- a
         * feed view is the timeline screen, only headed differently. */
        indigo_copy_utf8(app->feed_uri, sizeof app->feed_uri,
                         "at://did:plc:me/app.bsky.feed.generator/quiet");
        indigo_copy_utf8(app->feed_name, sizeof app->feed_name, "Quiet posters");
    }
    if (s->screen == INDIGO_SCREEN_IMAGE) {
        /* The viewer is a thread screen's selected post seen large, so it is
         * filled as that screen and then opened the way the button opens it --
         * the snapshot is of the state a person reaches, not of a struct
         * assembled to look right. The screen is put back afterwards because
         * opening it is only possible *from* a screen that has a post
         * selected, which is the whole rule for when the button is there. */
        indigo_screen was = app->screen;

        app->screen = INDIGO_SCREEN_THREAD;
        fill_timeline(&app->thread, s->timeline, s->select);
        app->thread_focus = 1;
        indigo_app_open_image(app);
        app->screen = was;
    } else if (s->screen == INDIGO_SCREEN_BOOKMARKS) {
        fill_timeline(&app->bookmarks, s->timeline, s->select);
    } else if (s->screen == INDIGO_SCREEN_THREAD) {
        fill_timeline(&app->thread, s->timeline, s->select);
        app->thread_focus = 1;
        /* One thread scenario exists to show the muted label. There is no
         * server read for muted threads, so the state is the one a done event
         * would have written: this root, muted. */
        if (s->select == 9) {
            indigo_copy_utf8(app->thread_root, sizeof app->thread_root,
                             app->thread.count > 0 ? app->thread.posts[0].uri : "");
            indigo_copy_utf8(app->thread_muted_root,
                             sizeof app->thread_muted_root, app->thread_root);
            app->thread_muted = app->thread_root[0] != '\0';
        }
    } else if (s->screen == INDIGO_SCREEN_PROFILE) {
        indigo_profile *p = &app->profile;

        indigo_copy_utf8(p->handle, sizeof p->handle, "rhi.example.social");
        indigo_copy_utf8(p->display_name, sizeof p->display_name, "Rhiannon");
        indigo_copy_utf8(p->bio, sizeof p->bio,
                         "Walker, reader, occasional poet. Rivers before roads, always. "
                         "Writing about the Welsh borders and old stones.");
        indigo_copy_utf8(p->did, sizeof p->did, "did:plc:rhiannon7wvx2m4qz6kbyt");
        indigo_copy_utf8(p->avatar, sizeof p->avatar,
                         "https://cdn.bsky.app/img/avatar/plain/did:plc:rhiannon/avatar@jpeg");
        if (s->timeline == 1) {
            /* Not following: the button offers the action. */
            p->following = false;
            p->follow_uri[0] = '\0';
        } else if (s->timeline == 2) {
            /* Mid-flight after pressing Follow: the label shows progress so
             * a second press is visibly ignored rather than looking dead. */
            p->following = false;
            p->follow_busy = true;
        } else if (s->timeline == 3) {
            /* Muted: both toggles name the action they will perform. */
            p->muted = true;
        } else if (s->timeline == 4) {
            /* Pinned post: the URI arrives with the profile, so showing it
             * costs no extra request. */
            indigo_copy_utf8(p->pinned_uri, sizeof p->pinned_uri,
                             "at://did:plc:rhiannon7wvx2m4qz6kbyt/app.bsky.feed.post/"
                             "3kqz9d2f7xw4");
        }
        p->followers = 1204;
        p->follows = 310;
        p->posts = 5821;
        p->loaded = true;
        if (s->timeline != 1 && s->timeline != 2 && s->timeline != 3) {
            p->following = true;
            indigo_copy_utf8(p->follow_uri, sizeof p->follow_uri,
                             "at://did:plc:rhiannon7wvx2m4qz6kbyt/app.bsky.graph.follow/"
                             "self/3kqz9d2f7xw4");
        }
    } else if (s->screen == INDIGO_SCREEN_PROFILE_EDIT) {
        indigo_profile_edit *e = &app->profile_edit;

        indigo_copy_utf8(e->display_name, sizeof e->display_name, "Rhiannon");
        indigo_copy_utf8(e->bio, sizeof e->bio,
                         "Walker, reader, occasional poet. Rivers before roads, always.");
        e->selected = 0;
    } else if (s->screen == INDIGO_SCREEN_NOTIFICATIONS) {
        indigo_notification n[3];

        memset(n, 0, sizeof n);
        n[0].kind = INDIGO_NOTE_REPLY;
        n[0].unread = true;
        indigo_copy_utf8(n[0].name, sizeof n[0].name, "Rhiannon");
        indigo_copy_utf8(n[0].handle, sizeof n[0].handle, "rhi.example.social");
        indigo_copy_utf8(n[0].text, sizeof n[0].text, "Congratulations, this looks great on the 3DS!");
        n[1].kind = INDIGO_NOTE_LIKE;
        indigo_copy_utf8(n[1].name, sizeof n[1].name, "Cobalt");
        indigo_copy_utf8(n[1].handle, sizeof n[1].handle, "cobalt.example");
        n[2].kind = INDIGO_NOTE_FOLLOW;
        indigo_copy_utf8(n[2].handle, sizeof n[2].handle, "devlog.example");
        indigo_app_notifications_loaded(app, n, 3, NULL);
    } else if (s->screen == INDIGO_SCREEN_CHAT_THREAD) {
        indigo_chat_thread page;

        memset(&page, 0, sizeof page);
        page.count = 3;
        indigo_copy_utf8(app->chat_thread.title, sizeof app->chat_thread.title,
                         app->chat_is_group ? "Group" : "Bob");
        indigo_copy_utf8(page.items[0].text, sizeof page.items[0].text,
                         "Hello! Did you get my note about the hedge?");
        page.items[1].mine = true;
        indigo_copy_utf8(page.items[1].text, sizeof page.items[1].text,
                         "Yes, still on for Saturday?");
        indigo_copy_utf8(page.items[2].text, sizeof page.items[2].text,
                         "See you Saturday. Bring the good scissors.");
        indigo_app_chat_thread_loaded(app, &page);
        /* A draft reply, so the top screen shows the line it is drawn on. */
        indigo_copy_utf8(app->chat_thread.reply, sizeof app->chat_thread.reply, "On my way");
    } else if (s->screen == INDIGO_SCREEN_MESSAGES) {
        indigo_chat_inbox page;

        memset(&page, 0, sizeof page);
        page.count = 3;
        page.unread = 2;
        indigo_copy_utf8(page.items[0].name, sizeof page.items[0].name, "Rhiannon");
        indigo_copy_utf8(page.items[0].handle, sizeof page.items[0].handle, "@rhi.example.social");
        indigo_copy_utf8(page.items[0].preview, sizeof page.items[0].preview,
                         "Are we still on for Saturday? I have the good scissors.");
        page.items[0].unread = 2;
        page.items[1].group = true;
        indigo_copy_utf8(page.items[1].name, sizeof page.items[1].name, "Group");
        indigo_copy_utf8(page.items[1].preview, sizeof page.items[1].preview, "Release notes are up");
        indigo_copy_utf8(page.items[2].name, sizeof page.items[2].name, "devlog.example");
        indigo_copy_utf8(page.items[2].handle, sizeof page.items[2].handle, "@devlog.example");
        indigo_app_messages_loaded(app, &page);
        app->requests_count = 2;
    } else if (s->screen == INDIGO_SCREEN_CHAT_REQUESTS) {
        static indigo_chat_inbox page;

        memset(&page, 0, sizeof page);
        page.count = 2;
        page.has_more = true;
        indigo_copy_utf8(page.items[0].name, sizeof page.items[0].name, "Morning Walks");
        indigo_copy_utf8(page.items[0].handle, sizeof page.items[0].handle, "@walks.example");
        indigo_copy_utf8(page.items[0].preview, sizeof page.items[0].preview,
                         "Hi, I would like to talk about the river route.");
        indigo_copy_utf8(page.items[1].name, sizeof page.items[1].name, "Bob");
        indigo_copy_utf8(page.items[1].handle, sizeof page.items[1].handle, "@bob.example");
        indigo_app_requests_loaded(app, &page);
    } else if (s->screen == INDIGO_SCREEN_CHAT_JOIN_REQUESTS) {
        indigo_chat_join_requests page;

        memset(&page, 0, sizeof page);
        page.count = 2;
        page.has_more = true;
        indigo_copy_utf8(page.convo_id, sizeof page.convo_id, "3kqz9d2f7xw4");
        indigo_copy_utf8(page.items[0].did, sizeof page.items[0].did,
                         "did:plc:rhiannon7wvx2m4qz6kbyt");
        indigo_copy_utf8(page.items[0].name, sizeof page.items[0].name, "Rhiannon");
        indigo_copy_utf8(page.items[0].handle, sizeof page.items[0].handle,
                         "@rhi.example.social");
        indigo_copy_utf8(page.items[1].did, sizeof page.items[1].did, "did:plc:bobexample");
        indigo_copy_utf8(page.items[1].name, sizeof page.items[1].name, "Bob");
        indigo_copy_utf8(page.items[1].handle, sizeof page.items[1].handle, "@bob.example");
        indigo_app_join_requests_loaded(app, &page);
    } else if (s->screen == INDIGO_SCREEN_QUEUE) {
        /* Queued posts: empty, then two saved posts with the first selected. */
        if (s->timeline == 1) {
            indigo_queue_add(&app->queue, "Saved for later: a draft I wrote on the bus.", 1700000000);
            indigo_queue_add(&app->queue, "Second post, waiting until I am online.", 1700000600);
        }
        app->queue_selected = 0;
    } else if (s->screen == INDIGO_SCREEN_DRAFTS) {
        if (s->timeline == 1) {
            indigo_saved_draft d;

            memset(&d, 0, sizeof d);
            indigo_copy_utf8(d.text, sizeof d.text,
                             "A thought I want to finish later, when I have more room.");
            d.saved_at = 1700001000;
            d.mode = INDIGO_COMPOSE_POST;
            (void) indigo_saved_drafts_add(&app->drafts, &d);
            memset(&d, 0, sizeof d);
            indigo_copy_utf8(d.text, sizeof d.text,
                             "A reply I started, with the thread still here.");
            d.saved_at = 1700001600;
            d.mode = INDIGO_COMPOSE_REPLY;
            d.has_target = true;
            indigo_copy_utf8(d.target_uri, sizeof d.target_uri, app->timeline.posts[0].uri);
            indigo_copy_utf8(d.target_cid, sizeof d.target_cid, app->timeline.posts[0].cid);
            indigo_copy_utf8(d.target_handle, sizeof d.target_handle,
                             app->timeline.posts[0].handle);
            indigo_copy_utf8(d.target_text, sizeof d.target_text, app->timeline.posts[0].text);
            indigo_copy_utf8(d.root_uri, sizeof d.root_uri, app->timeline.posts[0].uri);
            indigo_copy_utf8(d.root_cid, sizeof d.root_cid, app->timeline.posts[0].cid);
            (void) indigo_saved_drafts_add(&app->drafts, &d);
        }
        app->draft_selected = 0;
    } else if (s->screen == INDIGO_SCREEN_SEARCH) {
        indigo_search *q = &app->search;
        indigo_actor a[3];

        memset(a, 0, sizeof a);
        if (s->timeline == 11) {
            /* The saved-feeds picker. */
            {
                indigo_list fs[2];

                q->kind = INDIGO_SEARCH_FEEDS;
                memset(fs, 0, sizeof fs);
                snprintf(fs[0].name, sizeof fs[0].name, "Quiet posters");
                /* What the picker actually holds for a feed: the name and the
                 * URI, with a fixed description standing in for the generator's. */
                snprintf(fs[0].description, sizeof fs[0].description, "Custom feed");
                snprintf(fs[0].uri, sizeof fs[0].uri,
                         "at://did:plc:me/app.bsky.feed.generator/quiet");
                snprintf(fs[1].name, sizeof fs[1].name, "Moon photos");
                snprintf(fs[1].description, sizeof fs[1].description, "Custom feed");
                snprintf(fs[1].uri, sizeof fs[1].uri,
                         "at://did:plc:me/app.bsky.feed.generator/moon");
                indigo_app_feeds_loaded(app, fs, 2, "");
            }
            return;
        }
        if (s->timeline == 14) {
            /* The inline list editor, with a working copy that has not been
             * written yet. */
            indigo_list ls[2];

            q->kind = INDIGO_SEARCH_LISTS;
            memset(ls, 0, sizeof ls);
            snprintf(ls[0].name, sizeof ls[0].name, "Rivers");
            snprintf(ls[0].description, sizeof ls[0].description,
                     "People who walk the Welsh borders.");
            snprintf(ls[0].uri, sizeof ls[0].uri,
                     "at://did:plc:me/app.bsky.graph.list/riverfolk");
            snprintf(ls[0].purpose, sizeof ls[0].purpose, INDIGO_LIST_PURPOSE_CURATE);
            indigo_app_lists_loaded(app, ls, 1, "");
            indigo_app_list_edit_begin(app, false);
            indigo_app_list_set_name(app, "Rivers and old stones");
            indigo_app_list_set_description(app,
                "Walkers, readers and people who know which lane the old stones are on.");
            return;
        }
        if (s->timeline == 9 || s->timeline == 10) {
            /* Curated lists, then one list's members. The members reuse the
             * actor rows; the lists have their own. */
            if (s->timeline == 9) {
                indigo_list ls[2];

                q->kind = INDIGO_SEARCH_LISTS;
                memset(ls, 0, sizeof ls);
                snprintf(ls[0].name, sizeof ls[0].name, "Rivers");
                snprintf(ls[0].description, sizeof ls[0].description,
                         "People who walk the Welsh borders.");
                snprintf(ls[0].uri, sizeof ls[0].uri,
                         "at://did:plc:me/app.bsky.graph.list/riverfolk");
                snprintf(ls[1].name, sizeof ls[1].name, "Old stones");
                snprintf(ls[1].description, sizeof ls[1].description,
                         "Megaliths, and the arguments about them.");
                snprintf(ls[1].uri, sizeof ls[1].uri,
                         "at://did:plc:me/app.bsky.graph.list/oldstones");
                indigo_app_lists_loaded(app, ls, 2, "");
            } else {
                indigo_actor a[2];

                q->kind = INDIGO_SEARCH_LIST_MEMBERS;
                indigo_copy_utf8(q->subject, sizeof q->subject, "Rivers");
                memset(a, 0, sizeof a);
                snprintf(a[0].handle, sizeof a[0].handle, "rhi.example.social");
                snprintf(a[0].display_name, sizeof a[0].display_name, "Rhiannon");
                snprintf(a[0].did, sizeof a[0].did, "did:plc:rhiannon7wvx2m4qz6kbyt");
                snprintf(a[1].handle, sizeof a[1].handle, "rhibear.example.social");
                snprintf(a[1].display_name, sizeof a[1].display_name, "Rhiannon Bear");
                snprintf(a[1].did, sizeof a[1].did, "did:plc:bear4kq8vz2n7xwm3");
                indigo_app_search_loaded(app, a, 2, "");
            }
            return;
        }
        if (s->timeline == 13) {
            /* A starter pack: account rows first, then the included feeds. */
            q->kind = INDIGO_SEARCH_STARTER_PACK;
            memset(&q->pack, 0, sizeof q->pack);
            ((indigo_starter_pack *) &q->pack)->member_count = 2;
            indigo_copy_utf8(q->pack.uri, sizeof q->pack.uri,
                             "at://did:plc:me/app.bsky.graph.starterpack/borders");
            indigo_copy_utf8(q->pack.name, sizeof q->pack.name, "Welsh borders");
            indigo_copy_utf8(q->pack.creator_handle, sizeof q->pack.creator_handle,
                             "rhi.example.social");
            indigo_copy_utf8(q->pack.description, sizeof q->pack.description,
                             "Walkers, readers and people who know which lane the old stones are on.");
            indigo_copy_utf8(q->pack.feeds[0], sizeof q->pack.feeds[0],
                             "at://did:plc:me/app.bsky.feed.generator/borders");
            indigo_copy_utf8(q->pack.feeds[1], sizeof q->pack.feeds[1],
                             "at://did:plc:me/app.bsky.feed.generator/quiet");
            q->pack.feed_count = 2;
            memset(a, 0, sizeof a);
            indigo_copy_utf8(a[0].handle, sizeof a[0].handle, "rhi.example.social");
            indigo_copy_utf8(a[0].display_name, sizeof a[0].display_name, "Rhiannon");
            indigo_copy_utf8(a[0].did, sizeof a[0].did, "did:plc:rhiannon7wvx2m4qz6kbyt");
            indigo_copy_utf8(a[1].handle, sizeof a[1].handle, "rhibear.example.social");
            indigo_copy_utf8(a[1].display_name, sizeof a[1].display_name, "Rhiannon Bear");
            indigo_copy_utf8(a[1].did, sizeof a[1].did, "did:plc:bear4kq8vz2n7xwm3");
            indigo_app_starter_pack_loaded(app, &q->pack, a, 2, "");
            q->selected = s->select < indigo_search_row_count(q) ? s->select : 0;
            return;
        }
        if (s->timeline == 8) {
            /* A person's own posts: same rows as a post search, but the header
             * names them and there is no query to type. */
            indigo_post ps[2];

            q->kind = INDIGO_SEARCH_AUTHOR;
            indigo_copy_utf8(q->subject, sizeof q->subject, "rhi.example.social");
            memset(ps, 0, sizeof ps);
            snprintf(ps[0].uri, sizeof ps[0].uri, "at://did:plc:rhiannon7wvx2m4qz6kbyt/app.bsky.feed.post/3kqz");
            snprintf(ps[0].handle, sizeof ps[0].handle, "rhi.example.social");
            snprintf(ps[0].display_name, sizeof ps[0].display_name, "Rhiannon");
            snprintf(ps[0].text, sizeof ps[0].text,
                     "Rivers before roads, always. A walk along the Wye at first light.");
            snprintf(ps[0].reposted_by, sizeof ps[0].reposted_by, "Rhiannon Bear");
            ps[0].reply_count = 12;
            ps[0].repost_count = 34;
            ps[0].like_count = 210;
            snprintf(ps[1].uri, sizeof ps[1].uri, "at://did:plc:rhiannon7wvx2m4qz6kbyt/app.bsky.feed.post/9d2f");
            snprintf(ps[1].handle, sizeof ps[1].handle, "rhi.example.social");
            snprintf(ps[1].display_name, sizeof ps[1].display_name, "Rhiannon");
            snprintf(ps[1].text, sizeof ps[1].text,
                     "Old stones and newer roads, and the argument about which came first.");
            ps[1].is_reply = true;
            ps[1].reply_count = 4;
            ps[1].like_count = 61;
            indigo_app_post_search_loaded(app, ps, 2, "");
            return;
        }
        if (s->timeline == 6 || s->timeline == 7) {
            /* Post search: same screen, but rows lead with the author and
             * the top screen shows the post rather than a profile. */
            indigo_post ps[2];

            q->kind = INDIGO_SEARCH_POSTS;
            indigo_copy_utf8(q->query, sizeof q->query, s->timeline == 6 ? "welsh borders" : "");
            memset(ps, 0, sizeof ps);
            if (s->timeline == 6) {
                snprintf(ps[0].uri, sizeof ps[0].uri, "at://did:plc:rhiannon7wvx2m4qz6kbyt/app.bsky.feed.post/3kqz");
                snprintf(ps[0].handle, sizeof ps[0].handle, "rhi.example.social");
                snprintf(ps[0].display_name, sizeof ps[0].display_name, "Rhiannon");
                snprintf(ps[0].text, sizeof ps[0].text,
                         "Rivers before roads, always. A walk along the Wye at first "
                         "light, and the old stones doing what they have always done, "
                         "which is nothing at all, patiently.");
                ps[0].reply_count = 12;
                ps[0].repost_count = 34;
                ps[0].like_count = 210;
                snprintf(ps[1].uri, sizeof ps[1].uri, "at://did:plc:bear4kq8vz2n7xwm3/app.bsky.feed.post/9d2f");
                snprintf(ps[1].handle, sizeof ps[1].handle, "rhibear.example.social");
                snprintf(ps[1].display_name, sizeof ps[1].display_name, "Rhiannon Bear");
                snprintf(ps[1].text, sizeof ps[1].text,
                         "Drawn from that same walk. Ink on board, as usual, and not "
                         "one straight line in the whole thing.");
                ps[1].reply_count = 3;
                ps[1].repost_count = 7;
                ps[1].like_count = 88;
            }
            indigo_app_post_search_loaded(app, ps, s->timeline == 6 ? 2u : 0u, "");
            return;
        }
        if (s->timeline == 4 || s->timeline == 5) {
            /* The followers and following lists: same screen and rows as a
             * person search, with the subject named in the header instead of
             * a query box. */
            q->kind = s->timeline == 4 ? INDIGO_SEARCH_FOLLOWERS : INDIGO_SEARCH_FOLLOWING;
            indigo_copy_utf8(q->subject, sizeof q->subject, "rhi.example.social");
            indigo_copy_utf8(a[0].handle, sizeof a[0].handle, "rhibear.example.social");
            indigo_copy_utf8(a[0].display_name, sizeof a[0].display_name, "Rhiannon Bear");
            indigo_copy_utf8(a[0].did, sizeof a[0].did, "did:plc:bear4kq8vz2n7xwm3");
            indigo_copy_utf8(a[1].handle, sizeof a[1].handle, "rhidraws.example");
            indigo_copy_utf8(a[1].display_name, sizeof a[1].display_name, "Rhi Draws");
            indigo_copy_utf8(a[1].did, sizeof a[1].did, "did:plc:draws9mqx4v2k7b");
            indigo_app_search_loaded(app, a, 2, "");
            return;
        }
        indigo_copy_utf8(q->query, sizeof q->query, "rhi");
        if (s->timeline == 1) {
            indigo_copy_utf8(a[0].handle, sizeof a[0].handle, "rhi.example.social");
            indigo_copy_utf8(a[0].display_name, sizeof a[0].display_name, "Rhiannon");
            indigo_copy_utf8(a[0].did, sizeof a[0].did,
                             "did:plc:rhiannon7wvx2m4qz6kbyt");
            indigo_copy_utf8(a[1].handle, sizeof a[1].handle, "rhibear.example.social");
            indigo_copy_utf8(a[1].display_name, sizeof a[1].display_name, "Rhiannon Bear");
            indigo_copy_utf8(a[1].did, sizeof a[1].did, "did:plc:bear4kq8vz2n7xwm3");
            indigo_copy_utf8(a[2].handle, sizeof a[2].handle, "rhidraws.example");
            indigo_copy_utf8(a[2].display_name, sizeof a[2].display_name, "Rhi Draws");
            indigo_copy_utf8(a[2].did, sizeof a[2].did, "did:plc:draws9mqx4v2k7b");
            indigo_app_search_loaded(app, a, 3, "");
            if (s->select < 3) {
                q->selected = s->select;
            }
        } else if (s->timeline == 2) {
            /* Searched, and nobody matched: not the same screen as untried. */
            indigo_app_search_loaded(app, NULL, 0, "");
        } else if (s->timeline == 3) {
            indigo_app_search_failed(app, "Could not reach the server.");
        }
    } else if (s->screen == INDIGO_SCREEN_COMPOSE) {
        indigo_compose *c = &app->compose;

        if (strstr(s->name, "drafts-resumed")) {
            /* Resumed from the Drafts screen: text and reply context are back
             * in the composer, and the list no longer holds this copy. The
             * populated timeline fixture supplies the same target the list
             * scenario used. */
            c->mode = INDIGO_COMPOSE_REPLY;
            c->has_target = true;
            c->target = app->timeline.posts[0];
            indigo_copy_utf8(c->root_uri, sizeof c->root_uri, c->target.uri);
            indigo_copy_utf8(c->root_cid, sizeof c->root_cid, c->target.cid);
            indigo_copy_utf8(c->text, sizeof c->text,
                             "A reply I started, with the thread still here.");
            indigo_copy_utf8(c->status, sizeof c->status, "Draft resumed.");
        } else if (s->timeline == 1) {
            c->mode = INDIGO_COMPOSE_REPLY;
            c->has_target = true;
            c->target = app->timeline.posts[0];
            indigo_copy_utf8(c->text, sizeof c->text,
                             "Thanks! More screens are coming: threads, profiles and notifications.");
        } else if (s->timeline == 2) {
            /* A new post with a picture attached and described. */
            c->mode = INDIGO_COMPOSE_POST;
            indigo_copy_utf8(c->text, sizeof c->text, "Look what I found on a walk this morning.");
            indigo_copy_utf8(c->image, sizeof c->image, INDIGO_IMAGES_DIR "/heron-by-the-river.jpg");
            indigo_copy_utf8(c->image_alt, sizeof c->image_alt, "A grey heron standing in shallow water.");
        }
    } else if (s->screen == INDIGO_SCREEN_UPDATE) {
        /* `select` is the updater's state, reached through the transitions a
         * session would make rather than by writing the struct. */
        indigo_updater *u = &app->updater;

        indigo_updater_init(u, "v0.6.0", s->select != 6);
        if (s->select >= 1 && s->select != 6) {
            indigo_updater_begin_check(u);
        }
        if (s->select == 2) {
            indigo_updater_check_done(u, "0.6.0", 1442404, false);
        } else if (s->select >= 3 && s->select != 6) {
            indigo_updater_check_done(u, "0.7.0", 1442404, true);
        }
        if (s->select == 4 || s->select == 5 || s->select == 7) {
            indigo_updater_begin_install(u);
        }
        if (s->select == 5) {
            indigo_updater_staged(u);
            indigo_updater_installed(u);
        }
        if (s->select == 7) {
            indigo_updater_fail(u, "The download was the right size but its SHA-256 was not the one "
                                   "in the release, so I threw it away. Nothing on the card changed.");
        }
    } else if (s->screen == INDIGO_SCREEN_MENU) {
        /* The menu is built from the post being read; `select` walks down it. */
        if (s->timeline >= 5 && s->timeline <= 7) {
            /* Reports. The fixture's signed-in handle is not the selected
             * post's author, so both targets are offered. Timeline 6 is the
             * reason picker, 7 the final Send report/Cancel question. */
            indigo_menu_build(&app->menu,
                              indigo_timeline_selected(&app->timeline),
                              "someone.else");
            if (s->timeline >= 6) {
                (void) indigo_menu_show_report_reasons(&app->menu, false);
            }
            if (s->timeline == 7) {
                indigo_copy_utf8(app->menu.report_reason,
                                 sizeof app->menu.report_reason,
                                 indigo_report_reason_type(0));
                (void) indigo_menu_show_report_confirm(&app->menu);
            }
        } else if (s->timeline == 2) {
            /* The attachment picker, over a folder made for the purpose. */
            static const char *const files[] = {"heron-by-the-river.jpg", "kitchen-table.png",
                                                "notes.txt"};
            char path[256];

            mkdir("build-host/snapshots/pictures", 0777);
            for (unsigned i = 0; i < sizeof files / sizeof files[0]; i++) {
                FILE *f;

                snprintf(path, sizeof path, "build-host/snapshots/pictures/%s", files[i]);
                f = fopen(path, "wb");
                if (f) {
                    fputs("x", f);
                    fclose(f);
                }
            }
            /* And the camera's folder: one picture in a DCIM-style subfolder. */
            mkdir("build-host/snapshots/camera", 0777);
            mkdir("build-host/snapshots/camera/100NIN01", 0777);
            snprintf(path, sizeof path, "build-host/snapshots/camera/100NIN01/IMG_0042.JPG");
            {
                FILE *f = fopen(path, "wb");
                if (f) {
                    fputs("x", f);
                    fclose(f);
                }
            }
            indigo_menu_build_images(&app->menu, "build-host/snapshots/pictures",
                                     "build-host/snapshots/camera");
        } else {
            indigo_menu_build(&app->menu, indigo_timeline_selected(&app->timeline),
                              app->signin.account);
        }
        for (unsigned i = 0; i < s->select; i++) {
            indigo_menu_move(&app->menu, 1, INDIGO_MENU_ROWS);
        }
    }
}

/* Both displays carry something to read or act on. A screen that filled only
 * one of them would still render, and would still look like a working
 * snapshot; this is what makes that failure visible. */
static bool
has_content(const indigo_canvas *c)
{
    for (unsigned i = 0; i < c->count; i++) {
        if (c->cmds[i].kind != INDIGO_CMD_RECT) {
            return true;
        }
    }
    return false;
}

int
main(int argc, char **argv)
{
    static const scenario scenarios[] = {
        {"signin", INDIGO_SCREEN_SIGNIN, false, 0, 0, 0, 0, false},
        {"signin-pairing", INDIGO_SCREEN_SIGNIN, false, 0, 0, 0, 0, false},
        {"signin-pairing-long", INDIGO_SCREEN_SIGNIN, false, 0, 0, 0, 0, false},
        {"timeline", INDIGO_SCREEN_HOME, false, 0, 0, 1, 0, false},
        {"timeline-scrolled", INDIGO_SCREEN_HOME, false, 0, 0, 1, 4, false},
        {"timeline-loading", INDIGO_SCREEN_HOME, false, 0, 0, 2, 0, false},
        {"timeline-error", INDIGO_SCREEN_HOME, false, 0, 0, 3, 0, false},
        {"timeline-video", INDIGO_SCREEN_HOME, false, 0, 0, 4, 0, false},
        {"bookmarks", INDIGO_SCREEN_BOOKMARKS, false, 0, 0, 1, 0, false},
        {"thread", INDIGO_SCREEN_THREAD, false, 0, 0, 1, 1, false},
        {"thread-muted", INDIGO_SCREEN_THREAD, false, 0, 0, 1, 9, false},
        {"profile", INDIGO_SCREEN_PROFILE, false, 0, 0, 0, 0, false},
        {"profile-follow", INDIGO_SCREEN_PROFILE, false, 0, 0, 1, 0, false},
        {"profile-following", INDIGO_SCREEN_PROFILE, false, 0, 0, 2, 0, false},
        {"profile-muted", INDIGO_SCREEN_PROFILE, false, 0, 0, 3, 0, false},
        {"profile-pinned", INDIGO_SCREEN_PROFILE, false, 0, 0, 4, 0, false},
        {"profile-edit", INDIGO_SCREEN_PROFILE_EDIT, false, 0, 0, 0, 0, false},
        {"notifications", INDIGO_SCREEN_NOTIFICATIONS, false, 0, 0, 0, 0, false},
        {"messages", INDIGO_SCREEN_MESSAGES, false, 0, 0, 0, 0, false},
        {"requests", INDIGO_SCREEN_CHAT_REQUESTS, false, 0, 0, 0, 0, false},
        {"join-requests", INDIGO_SCREEN_CHAT_JOIN_REQUESTS, false, 0, 0, 0, 0, false},
        {"chat-thread", INDIGO_SCREEN_CHAT_THREAD, false, 0, 0, 0, 0, false},
        {"chat-thread-group", INDIGO_SCREEN_CHAT_THREAD, false, 0, 0, 0, 0, false},
        {"queue-empty", INDIGO_SCREEN_QUEUE, false, 0, 0, 0, 0, false},
        {"queue", INDIGO_SCREEN_QUEUE, false, 0, 0, 1, 0, false},
        {"drafts-empty", INDIGO_SCREEN_DRAFTS, false, 0, 0, 0, 0, false},
        {"drafts", INDIGO_SCREEN_DRAFTS, false, 0, 0, 1, 0, false},
        {"drafts-resumed", INDIGO_SCREEN_COMPOSE, false, 0, 0, 1, 0, false},
        {"menu", INDIGO_SCREEN_MENU, false, 0, 0, 0, 0, false},
        {"menu-facets", INDIGO_SCREEN_MENU, false, 0, 0, 1, 0, false},
        {"menu-facets-scrolled", INDIGO_SCREEN_MENU, false, 0, 0, 1, 5, false},
        {"menu-report", INDIGO_SCREEN_MENU, false, 0, 0, 5, 7, false},
        {"report-reasons", INDIGO_SCREEN_MENU, false, 0, 0, 6, 0, false},
        {"report-confirm", INDIGO_SCREEN_MENU, false, 0, 0, 7, 0, false},
        {"compose-reply", INDIGO_SCREEN_COMPOSE, false, 0, 0, 1, 0, false},
        {"compose-empty", INDIGO_SCREEN_COMPOSE, false, 0, 0, 0, 0, false},
        {"compose-image", INDIGO_SCREEN_COMPOSE, false, 0, 0, 2, 0, false},
        {"attach-picker", INDIGO_SCREEN_MENU, false, 0, 0, 2, 1, false},
        {"search", INDIGO_SCREEN_SEARCH, false, 0, 0, 0, 0, false},
        {"search-results", INDIGO_SCREEN_SEARCH, false, 0, 0, 1, 1, false},
        {"search-none", INDIGO_SCREEN_SEARCH, false, 0, 0, 2, 0, false},
        {"search-error", INDIGO_SCREEN_SEARCH, false, 0, 0, 3, 0, false},
        {"search-followers", INDIGO_SCREEN_SEARCH, false, 0, 0, 4, 0, false},
        {"search-following", INDIGO_SCREEN_SEARCH, false, 0, 0, 5, 0, false},
        {"post-search", INDIGO_SCREEN_SEARCH, false, 0, 0, 6, 0, false},
        {"post-search-empty", INDIGO_SCREEN_SEARCH, false, 0, 0, 7, 0, false},
        {"author-posts", INDIGO_SCREEN_SEARCH, false, 0, 0, 8, 0, false},
        {"lists", INDIGO_SCREEN_SEARCH, false, 0, 0, 9, 0, false},
        {"list-edit", INDIGO_SCREEN_SEARCH, false, 0, 0, 14, 0, false},
        {"list-members", INDIGO_SCREEN_SEARCH, false, 0, 0, 10, 0, false},
        {"starter-pack", INDIGO_SCREEN_SEARCH, false, 0, 0, 13, 0, false},
        {"starter-pack-feed", INDIGO_SCREEN_SEARCH, false, 0, 0, 13, 2, false},
        {"feeds", INDIGO_SCREEN_SEARCH, false, 0, 0, 11, 0, false},
        {"feed-view", INDIGO_SCREEN_HOME, false, 0, 0, 12, 0, false},
        {"settings", INDIGO_SCREEN_SETTINGS, false, 0, 0, 0, 0, false},
        {"credits", INDIGO_SCREEN_CREDITS, false, 0, 0, 0, 0, false},
        /* The update screen; `select` is the state, see fill_social. */
        {"update-idle", INDIGO_SCREEN_UPDATE, false, 0, 0, 0, 0, false},
        {"update-checking", INDIGO_SCREEN_UPDATE, false, 0, 0, 0, 1, false},
        {"update-current", INDIGO_SCREEN_UPDATE, false, 0, 0, 0, 2, false},
        {"update-available", INDIGO_SCREEN_UPDATE, false, 0, 0, 0, 3, false},
        {"update-downloading", INDIGO_SCREEN_UPDATE, false, 0, 0, 0, 4, false},
        {"update-installed", INDIGO_SCREEN_UPDATE, false, 0, 0, 0, 5, false},
        {"update-unavailable", INDIGO_SCREEN_UPDATE, false, 0, 0, 0, 6, false},
        {"update-failed", INDIGO_SCREEN_UPDATE, false, 0, 0, 0, 7, false},
        /* The two scenarios that exist only for the alt-text setting: a post
         * with a picture and its description, and the settings row itself. */
        {"timeline-alt", INDIGO_SCREEN_HOME, false, 0, 0, 1, 1, true},
        {"settings-alt", INDIGO_SCREEN_SETTINGS, false, 0, 0, 0, 5, true},
        {"timeline-text-large", INDIGO_SCREEN_HOME, false, 0, 0, 1, 1, false},
        {"timeline-text-small", INDIGO_SCREEN_HOME, false, 0, 0, 1, 1, false},
        /* The viewer, on the two posts the fill puts images on: the portrait
         * photo, which is the one with a description, and the 16:9 gallery of
         * four, which is the one whose picture fills the width. The second is
         * also the case where the description setting matters, so it is drawn
         * both ways. */
        {"image", INDIGO_SCREEN_IMAGE, false, 0, 0, 1, 1, false},
        {"image-alt", INDIGO_SCREEN_IMAGE, false, 0, 0, 1, 1, true},
        {"image-gallery", INDIGO_SCREEN_IMAGE, false, 0, 0, 1, 2, true},
        /* A post with a picture selected and a failed fetch: the status text
         * has nowhere on the bottom screen to go, so this is what it looks
         * like when it moves to the top. */
        {"thread-image-error", INDIGO_SCREEN_THREAD, false, 0, 0, 13, 1, false},
    };

    const bool bench = argc >= 2 && strcmp(argv[1], "--bench") == 0;
    int iterations = 2000;
    if (bench && argc > 3) {
        fprintf(stderr, "usage: %s --bench [iterations]\n", argv[0]);
        return 2;
    }
    if (bench && argc == 3) {
        iterations = atoi(argv[2]);
        if (iterations < 1) {
            fprintf(stderr, "%s: iterations must be at least 1\n", argv[0]);
            return 2;
        }
    }
    if (!bench && argc != 2) {
        fprintf(stderr, "usage: %s <output-dir>\n       %s --bench [iterations]\n",
                argv[0], argv[0]);
        return 2;
    }

    double bench_total_us = 0.0;
    unsigned bench_scenarios = 0;

    for (size_t i = 0; i < sizeof(scenarios) / sizeof(scenarios[0]); i++) {
        const scenario *s = &scenarios[i];
        static indigo_app app;
        indigo_input input = {0};
        static indigo_canvas top_canvas;
        static indigo_canvas bottom_canvas;

        indigo_app_init(&app);
        app.screen = s->screen;
        app.wolfram_linked = true;
        app.settings.alt_text = s->alt_text;
        /* The text-size scenarios say so in their names, which keeps a field
         * that one scenario in thirty uses out of every initialiser. */
        if (strstr(s->name, "text-large")) {
            app.settings.text_scale = INDIGO_TEXT_SCALE_LARGE;
        } else if (strstr(s->name, "text-small")) {
            app.settings.text_scale = INDIGO_TEXT_SCALE_SMALL;
        }
        /* A group conversation is the only one that offers join requests. */
        if (strstr(s->name, "group")) {
            app.chat_is_group = true;
        }
        if (s->screen != INDIGO_SCREEN_SIGNIN) {
            strcpy(app.signin.account, "ewancroft.uk");
        }
        if (strstr(s->name, "pairing-long")) {
            /* About the length of a pushed authorisation request's URL, to
             * judge the densest code a phone is likely to be shown. */
            indigo_app_set_pairing(&app,
                                   "https://pds.example.org/oauth/authorize?client_id=https%3A%2F%2F"
                                   "croft.click%2Foauth%2Findigo%2Fclient-metadata.json&request_uri="
                                   "urn%3Aietf%3Aparams%3Aoauth%3Arequest_uri%3Areq-"
                                   "0123456789abcdef0123456789abcdef",
                                   "ABCD-1234");
        } else if (strstr(s->name, "pairing")) {
            indigo_app_set_pairing(&app, "https://node.example.org/pair/ABCD-1234", "ABCD-1234");
        }
        fill_timeline(&app.timeline, s->timeline, s->select);
        fill_social(&app, s);
        input.touch_down = s->touching;
        input.touch_x = s->touch_x;
        input.touch_y = s->touch_y;

        /* The first build is the warm-up: it also fills caches outside the
         * layout (the media placeholder cache, the font tables) that every
         * later call would otherwise pay for once. */
        indigo_layout_build(&app, &input, &top_canvas, &bottom_canvas);

        if (bench) {
            const clock_t start = clock();
            for (int n = 0; n < iterations; n++) {
                indigo_layout_build(&app, &input, &top_canvas, &bottom_canvas);
            }
            const double us = (double) (clock() - start) * 1000000.0 /
                              (double) CLOCKS_PER_SEC / (double) iterations;
            printf("bench %-26s %8.2f us  cmds %3u+%3u  text %u bytes\n",
                   s->name, us, top_canvas.count, bottom_canvas.count,
                   top_canvas.text_len + bottom_canvas.text_len);
            bench_total_us += us;
            bench_scenarios++;
            continue;
        }

        if (!has_content(&top_canvas) || !has_content(&bottom_canvas)) {
            fprintf(stderr, "scenario %s: a display is blank\n", s->name);
            return 1;
        }

        /* A viewer scenario that drew no picture would save a picture of the
         * empty state, which looks like a working snapshot and is not one. */
        if (s->screen == INDIGO_SCREEN_IMAGE && top_canvas.image_count == 0) {
            fprintf(stderr, "scenario %s: the viewer drew no picture\n", s->name);
            return 1;
        }

        image top = render(&top_canvas);
        image bottom = render(&bottom_canvas);
        image both = composite(&top, &bottom);
        const image *outputs[] = {&top, &bottom, &both};
        const char *suffix[] = {"top", "bottom", "both"};

        for (int k = 0; k < 3; k++) {
            char path[1024];

            snprintf(path, sizeof(path), "%s/%s-%s.png", argv[1], s->name, suffix[k]);

            if (write_png(path, outputs[k]) != 0) {
                fprintf(stderr, "could not write %s\n", path);
                return 1;
            }

            printf("%s\n", path);
        }

        free(top.px);
        free(bottom.px);
        free(both.px);
    }

    if (bench && bench_scenarios > 0) {
        printf("layout bench: %u screens, %d iterations each, %.2f us/screen average\n",
               bench_scenarios, iterations, bench_total_us / (double) bench_scenarios);
    }

    return 0;
}

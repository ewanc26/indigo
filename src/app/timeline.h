#ifndef INDIGO_TIMELINE_H
#define INDIGO_TIMELINE_H

/* The avatar URL is stored at the width the image cache keys on, so the two
 * cannot disagree about a truncated URL and miss a lookup forever. */
#include "atproto/video.h"
#include "media/media.h"

#include <stdbool.h>
#include <stddef.h>

/* Bounded, allocation-free storage: the 3DS has little RAM. */
#define INDIGO_TIMELINE_MAX 60
#define INDIGO_POST_TEXT_MAX 512
#define INDIGO_POST_FACETS_MAX 8
#define INDIGO_POST_URI_MAX 160
#define INDIGO_POST_CID_MAX 72
#define INDIGO_POST_NAME_MAX 64
#define INDIGO_POST_NOTE_MAX 96
/* A CDN thumbnail URL: a cdn.bsky.app path with a DID and a blob key is around
 * 90 characters, and the cache keys on this exact string, so it is stored at
 * the width the cache keeps rather than truncated to fit. */
#define INDIGO_EMBED_URL_MAX 160
/* Alt text is a sentence, and a screen reader reads all of it. */
#define INDIGO_EMBED_ALT_MAX 160
/* A link card's title and the URI under it, both truncated on screen. */
#define INDIGO_EMBED_TITLE_MAX 96
/* A post carries at most four images. The count is clamped rather than trusted,
 * so a view that says otherwise cannot overflow the byte that holds it. */
#define INDIGO_EMBED_IMAGES_MAX 4
/* Facet target: a did for a mention, a URI for a link, a bare tag. Long
 * targets are truncated; they are only ever shown, never fetched. */
#define INDIGO_FACET_TARGET_MAX 96
#define INDIGO_CURSOR_MAX 128
/* Ask for the next page when this few posts remain below the selection. */
#define INDIGO_TIMELINE_PREFETCH 5

typedef enum {
    INDIGO_FACET_LINK = 0,
    INDIGO_FACET_MENTION,
    INDIGO_FACET_TAG,
} indigo_facet_kind;

/* What a post carries, for drawing rather than for the summary line. A kind of
 * NONE with a non-empty embed_note is a quote or an attachment Indigo draws as
 * text; IMAGE, LINK and VIDEO are drawn as themselves. */
typedef enum {
    INDIGO_EMBED_NONE = 0,
    INDIGO_EMBED_IMAGE,
    INDIGO_EMBED_LINK,
    INDIGO_EMBED_VIDEO, /* the poster frame; Indigo cannot play the video */
} indigo_embed_kind;

typedef struct {
    indigo_facet_kind kind;
    /* Byte range within text. */
    unsigned start;
    unsigned end;
    /* What the facet points at, from Wolfram: a did, a link URI or a tag. */
    char target[INDIGO_FACET_TARGET_MAX];
} indigo_post_facet;

/* What a post's content labels make a row do, decided once by
 * atproto/labels.c. Zeroed means nothing. */
typedef enum {
    INDIGO_MOD_NONE = 0,
    INDIGO_MOD_BLUR_MEDIA,   /* text shown; the embed covered */
    INDIGO_MOD_BLUR_CONTENT, /* the whole post behind a cover */
    INDIGO_MOD_FILTER,       /* dropped from filtered lists, covered elsewhere */
} indigo_mod_action;

#define INDIGO_POST_MOD_REASON_MAX 48
#define INDIGO_POST_MOD_UNSUPPORTED_MAX 64

typedef struct {
    unsigned char action; /* indigo_mod_action */
    /* The cover cannot be lifted: an adult label with adult content off, or a
     * moderator's !hide. */
    bool no_override;
    char reason[INDIGO_POST_MOD_REASON_MAX];
    /* Label values with no definition, comma separated, named on the row
     * rather than dropped. Empty when there are none. */
    char unsupported[INDIGO_POST_MOD_UNSUPPORTED_MAX];
} indigo_post_mod;

typedef struct {
    char uri[INDIGO_POST_URI_MAX];
    char cid[INDIGO_POST_CID_MAX];
    char handle[INDIGO_POST_NAME_MAX];
    char display_name[INDIGO_POST_NAME_MAX];
    /* Avatar image URL, or empty. Fetched and decoded off the frame loop by
     * src/media/; the layout only ever asks for it by URL. */
    char avatar[INDIGO_MEDIA_URL_MAX];
    char text[INDIGO_POST_TEXT_MAX];
    indigo_post_facet facets[INDIGO_POST_FACETS_MAX];
    unsigned facet_count;
    /* "Reposted by X" or empty. */
    char reposted_by[INDIGO_POST_NAME_MAX];
    /* A one-line summary of an image, link or quote embed, or empty. It is
     * filled for every kind, because a list row has room for a line and not
     * for the embed; the detail screen draws the embed itself and ignores it. */
    char embed_note[INDIGO_POST_NOTE_MAX];
    /* The embed, when there is one to draw. The declared aspect ratio is the
     * server's, 0 for either side when it declared none, and the box is drawn
     * from it -- so a portrait photo and a landscape one both fit without
     * decoding anything first. */
    indigo_embed_kind embed_kind;
    unsigned char embed_w;
    unsigned char embed_h;
    /* How many images the author attached. One is drawn; the rest are counted,
     * because a post of four photos is a different thing from a post of one and
     * the row says so. */
    unsigned char embed_count;
    char embed_thumb[INDIGO_EMBED_URL_MAX];
    char embed_alt[INDIGO_EMBED_ALT_MAX];
    char embed_title[INDIGO_EMBED_TITLE_MAX];
    char embed_uri[INDIGO_POST_NAME_MAX];
    /* A video's HLS playlist, empty when absent. The session worker fetches it
     * and fills the duration before the page is published, so the screen only
     * reads the result. */
    char embed_playlist[INDIGO_VIDEO_PLAYLIST_MAX];
    char embed_duration[INDIGO_VIDEO_DURATION_TEXT_MAX];
    bool is_reply;
    /* Nesting in a thread view: 0 for ancestors, the post itself and the
     * timeline; replies are deeper. */
    unsigned char depth;
    unsigned like_count;
    unsigned repost_count;
    unsigned reply_count;
    /* Record URIs of the viewer's own like/repost, empty when none. */
    char like_uri[INDIGO_POST_URI_MAX];
    char repost_uri[INDIGO_POST_URI_MAX];
    /* Private bookmark state from viewer.bookmarked. Bookmarks have no record
     * URI: toggling one is a create or delete keyed by the post URI. */
    bool bookmarked;
    /* An action is in flight for this post. */
    bool like_pending;
    bool repost_pending;
    indigo_post_mod mod;
    bool following_author; /* the reader follows who wrote it */
} indigo_post;

typedef struct {
    indigo_post posts[INDIGO_TIMELINE_MAX];
    unsigned count;
    unsigned selected;
    unsigned scroll;
    char cursor[INDIGO_CURSOR_MAX];
    bool has_more;
    bool loading;
    /* Set by a reset fetch and cleared when its first page lands, so the
     * caller can tell the start of a fresh timeline from a later page. */
    bool awaiting_first_page;
    /* A line for the person, never containing credentials. */
    char status[INDIGO_POST_NOTE_MAX];
    bool status_is_error;
} indigo_timeline;

void indigo_timeline_init(indigo_timeline *t);
void indigo_timeline_clear(indigo_timeline *t);

/* Copy a post in; false (and nothing stored) when the list is full. */
bool indigo_timeline_append(indigo_timeline *t, const indigo_post *p);
/* Remove every copy of a post from a bounded list and keep selection in range. */
bool indigo_timeline_remove_post(indigo_timeline *t, const char *uri, unsigned rows);

/* Move the selection, clamped to the list; keeps it inside the window of
 * `rows` visible rows. Returns true if the selection changed. */
bool indigo_timeline_move(indigo_timeline *t, int delta, unsigned rows);
bool indigo_timeline_select(indigo_timeline *t, unsigned index, unsigned rows);
const indigo_post *indigo_timeline_selected(const indigo_timeline *t);

/* True when the person is close to the end and more can be fetched. */
bool indigo_timeline_wants_page(const indigo_timeline *t);

/* Start/finish a fetch. `reset` replaces the list; otherwise it appends. */
void indigo_timeline_begin_fetch(indigo_timeline *t, bool reset);
/* Returns true when this page completed a reset fetch: the first page of a
 * fresh timeline, which is what the on-card cache keeps. */
bool indigo_timeline_finish_fetch(indigo_timeline *t, const char *next_cursor);
void indigo_timeline_fail_fetch(indigo_timeline *t, const char *message);

/* Like/repost state, keyed by post URI (the list may have been replaced while
 * the call was in flight). Pending only marks the post busy; the count and
 * the viewer URI change when the call finishes (pending=false). A non-empty
 * URI means liked/reposted, empty means undone. False if the post is gone. */
bool indigo_timeline_set_like(indigo_timeline *t, const char *post_uri,
                              const char *like_uri, bool pending);
bool indigo_timeline_set_repost(indigo_timeline *t, const char *post_uri,
                                const char *repost_uri, bool pending);
/* A bookmark has no record URI: the flag is the whole state. */
bool indigo_timeline_set_bookmarked(indigo_timeline *t, const char *post_uri,
                                    bool bookmarked);

/* Copy `src` into `dst` of `cap` bytes, truncating on a UTF-8 boundary. */
void indigo_copy_utf8(char *dst, size_t cap, const char *src);

/*
 * Content-label covers. A post whose labels cover it is shown as its cover:
 * the reason in place of the text, and no embed. One post at a time can be
 * revealed, by URI; revealing another, or NULL, covers the previous one again.
 * A no_override or filtered post ignores the reveal. Main thread only.
 */
void indigo_post_reveal(const char *uri);
bool indigo_post_covered(const indigo_post *p);
/* Covered, and A should lift the cover rather than act on the post. */
bool indigo_post_can_reveal(const indigo_post *p);
/* Write what `p` is shown as into `out`: its cover, or a copy. */
void indigo_post_cover(const indigo_post *p, indigo_post *out);
/* `p` itself when nothing about it changes, else its cover in a scratch post
 * reused by the next call: use it before calling again. */
const indigo_post *indigo_post_shown(const indigo_post *p);

#endif

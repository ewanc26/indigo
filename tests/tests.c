#include "app/app.h"
#include "app/credits.h"
#include "app/report.h"
#include "app/signin.h"
#include "app/timeline.h"
#include "atproto/errors.h"
#include "atproto/chat.h"
#include "atproto/starter_pack.h"
#include <wolfram/chat_group.h>
#include <wolfram/chat_typed.h>
#include "atproto/prefs.h"
#include "atproto/labels.h"
#include "media/media.h"
#include "store/session_codec.h"
#include "util/log.h"
#include "store/session_store.h"
#include "store/settings_codec.h"
#include "store/draft_store.h"
#include "store/file.h"
#include "store/settings_store.h"
#include "store/cache_store.h"
#include "app/timeline_cache.h"
#include "app/post_queue.h"
#include "store/queue_codec.h"
#include "store/queue_store.h"
#include "gfx/canvas.h"
#include "input/input.h"
#include "ui/layout.h"
#include "ui/layout_internal.h"
#include "ui/wrap.h"
#include "util/buildinfo.h"
#include "util/clock.h"
#include "update/update.h"
#include "update/update_sig.h"
#include "media/cdn_url.h"
#include "update/updater.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <wolfram/profile_tab.h>

static int s_checks;
static int s_failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        s_checks++;                                                              \
        if (!(cond)) {                                                           \
            s_failures++;                                                        \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                        \
    } while (0)

static unsigned text_commands(const indigo_canvas *c);
static bool has_text_colour(const indigo_canvas *c, uint32_t colour);
static bool has_rect_colour(const indigo_canvas *c, uint32_t colour);
static bool text_has(const indigo_canvas *c, const char *needle);

static void
test_chat_inbox_counterpart(void)
{
    const char *one_to_one[] = { "did:plc:them", "did:plc:me" };
    const char *reversed[] = { "did:plc:me", "did:plc:them" };
    const char *alone[] = { "did:plc:me" };
    const char *group[] = { "did:plc:me", "did:plc:a", "did:plc:b" };
    const char *blank[] = { "", "did:plc:them", "did:plc:me" };

    CHECK(indigo_chat_pick_counterpart(one_to_one, 2, "did:plc:me") == 0);
    CHECK(indigo_chat_pick_counterpart(reversed, 2, "did:plc:me") == 1);
    CHECK(indigo_chat_pick_counterpart(alone, 1, "did:plc:me") == -1);
    CHECK(indigo_chat_pick_counterpart(NULL, 0, "did:plc:me") == -1);
    CHECK(indigo_chat_pick_counterpart(blank, 3, "did:plc:me") == 1);
    CHECK(indigo_chat_pick_counterpart(one_to_one, 2, NULL) == 0);

    CHECK(indigo_chat_other_member_count(one_to_one, 2, "did:plc:me") == 1);
    CHECK(indigo_chat_other_member_count(group, 3, "did:plc:me") == 2);
    CHECK(indigo_chat_other_member_count(alone, 1, "did:plc:me") == 0);

    indigo_chat_inbox inbox;
    memset(&inbox, 0, sizeof inbox);
    inbox.count = 4;
    inbox.unread = 9;
    inbox.has_more = true;
    indigo_chat_inbox_reset(&inbox);
    CHECK(inbox.count == 0);
    CHECK(inbox.unread == 0);
    CHECK(!inbox.has_more);

    /* A page: a one-to-one convo with unread messages, a convo with only the
     * viewer (dropped), and a group of three. */
    wf_agent_profile_view them = { (char *)"did:plc:them", (char *)"ann.test",
                                   (char *)"Ann", NULL, NULL, false };
    wf_agent_profile_view me = { (char *)"did:plc:me", (char *)"me.test",
                                 (char *)"Me", NULL, NULL, false };
    wf_agent_profile_view a = { (char *)"did:plc:a", (char *)"a.test", NULL, NULL, NULL, false };
    wf_agent_profile_view b = { (char *)"did:plc:b", (char *)"b.test", NULL, NULL, NULL, false };

    wf_agent_profile_view pair[2] = { them, me };
    wf_agent_profile_view solo[1] = { me };
    wf_agent_profile_view trio[3] = { me, a, b };

    wf_chat_convo convos[3];
    memset(convos, 0, sizeof convos);
    convos[0].id = (char *)"convo-1";
    convos[0].members = pair;
    convos[0].member_count = 2;
    convos[0].last_message_text = (char *)"see you then";
    convos[0].unread_count = 3;
    convos[0].has_unread_count = 1;
    convos[1].id = (char *)"convo-solo";
    convos[1].members = solo;
    convos[1].member_count = 1;
    convos[2].id = (char *)"convo-group";
    convos[2].members = trio;
    convos[2].member_count = 3;
    convos[2].group_name = (char *)"Weekend crew";

    wf_chat_convo_list page;
    memset(&page, 0, sizeof page);
    page.convos = convos;
    page.convo_count = 3;
    page.cursor = (char *)"next";

    indigo_chat_inbox got;
    memset(&got, 0, sizeof got);
    CHECK(indigo_chat_inbox_append_from_wolfram(&got, &page, "did:plc:me") == 2);
    CHECK(got.count == 2);
    CHECK(got.unread == 3);
    CHECK(strcmp(got.items[0].id, "convo-1") == 0);
    CHECK(strcmp(got.items[0].name, "Ann") == 0);
    CHECK(strcmp(got.items[0].handle, "@ann.test") == 0);
    CHECK(strcmp(got.items[0].preview, "see you then") == 0);
    CHECK(got.items[0].unread == 3);
    CHECK(!got.items[0].group);
    CHECK(strcmp(got.items[1].id, "convo-group") == 0);
    /* The group's own name from its kind, not the word "Group". */
    CHECK(strcmp(got.items[1].name, "Weekend crew") == 0);
    CHECK(got.items[1].group);
    CHECK(strcmp(got.cursor, "next") == 0);
    CHECK(got.has_more);

    /* A page with no cursor ends the inbox. A group whose kind carried no
     * name falls back to "Group". */
    page.cursor = NULL;
    convos[2].group_name = NULL;
    memset(&got, 0, sizeof got);
    indigo_chat_inbox_append_from_wolfram(&got, &page, "did:plc:me");
    CHECK(!got.has_more);
    CHECK(got.cursor[0] == '\0');
    CHECK(strcmp(got.items[1].name, "Group") == 0);
}

static void
test_chat_thread_sender_names(void)
{
    /* A group thread: three messages, newest first as the server sends them,
     * from two other members and the viewer. The fill keeps each sender's
     * DID; applying the member list turns them into the names the thread is
     * read under, so the two other members can be told apart. */
    wf_agent_profile_view me = { (char *)"did:plc:me", (char *)"me.test",
                                 (char *)"Me", NULL, NULL, false };
    wf_agent_profile_view a = { (char *)"did:plc:a", (char *)"a.test", NULL,
                                NULL, NULL, false };
    wf_agent_profile_view b = { (char *)"did:plc:b", (char *)"b.test",
                                (char *)"Bob B", NULL, NULL, false };
    wf_agent_profile_view trio[3] = { me, a, b };

    wf_chat_convo convo;
    memset(&convo, 0, sizeof convo);
    convo.members = trio;
    convo.member_count = 3;

    wf_chat_message msgs[3];
    memset(msgs, 0, sizeof msgs);
    msgs[0].text = (char *)"newest";
    msgs[0].sender = (char *)"did:plc:b";
    msgs[1].text = (char *)"middle";
    msgs[1].sender = (char *)"did:plc:a";
    msgs[2].text = (char *)"oldest";
    msgs[2].sender = (char *)"did:plc:me";

    wf_chat_message_list list;
    memset(&list, 0, sizeof list);
    list.messages = msgs;
    list.message_count = 3;

    indigo_chat_thread t;
    memset(&t, 0, sizeof t);
    CHECK(indigo_chat_thread_fill_from_wolfram(&t, &list, "did:plc:me") == 3);
    CHECK(t.count == 3);
    /* Reversed into oldest first; the viewer's own row is marked and keeps
     * no sender name, and nobody is named before the member list is applied. */
    CHECK(strcmp(t.items[0].text, "oldest") == 0);
    CHECK(t.items[0].mine);
    CHECK(t.items[0].sender_name[0] == '\0');
    CHECK(strcmp(t.items[1].sender_did, "did:plc:a") == 0);
    CHECK(t.items[1].sender_name[0] == '\0');

    indigo_chat_thread_apply_sender_names(&t, &convo, "did:plc:me");
    /* No display name: the handle stands in. With one: the display name. */
    CHECK(strcmp(t.items[1].sender_name, "a.test") == 0);
    CHECK(strcmp(t.items[2].sender_name, "Bob B") == 0);
    CHECK(t.items[0].sender_name[0] == '\0');

    /* A sender who is not in the member list stays unnamed. */
    msgs[0].sender = (char *)"did:plc:stranger";
    memset(&t, 0, sizeof t);
    indigo_chat_thread_fill_from_wolfram(&t, &list, "did:plc:me");
    indigo_chat_thread_apply_sender_names(&t, &convo, "did:plc:me");
    CHECK(t.items[2].sender_name[0] == '\0');
}

static void
test_chat_target(void)
{
    char out[32];
    char id[16];

    CHECK(indigo_chat_target_normalise("  @ann.test \n", out, sizeof out));
    CHECK(strcmp(out, "ann.test") == 0);
    CHECK(indigo_chat_target_normalise("did:plc:ann", out, sizeof out));
    CHECK(strcmp(out, "did:plc:ann") == 0);
    CHECK(!indigo_chat_target_normalise("   ", out, sizeof out));
    CHECK(out[0] == '\0');
    CHECK(!indigo_chat_target_normalise("@", out, sizeof out));
    CHECK(!indigo_chat_target_normalise("ann.test", out, 8));
    CHECK(indigo_chat_target_normalise("ann.test", out, 9));

    CHECK(indigo_chat_target_kind_of("did:plc:ann123") == INDIGO_CHAT_TARGET_DID);
    CHECK(indigo_chat_target_kind_of("ann.test") == INDIGO_CHAT_TARGET_HANDLE);
    CHECK(indigo_chat_target_kind_of("ann") == INDIGO_CHAT_TARGET_INVALID);
    CHECK(indigo_chat_target_kind_of("ann_test.test") == INDIGO_CHAT_TARGET_INVALID);
    CHECK(indigo_chat_target_kind_of("did:plc:") == INDIGO_CHAT_TARGET_INVALID);
    CHECK(indigo_chat_target_kind_of("@ann.test") == INDIGO_CHAT_TARGET_INVALID);
    CHECK(indigo_chat_target_kind_of(NULL) == INDIGO_CHAT_TARGET_INVALID);

    CHECK(indigo_chat_is_self("did:plc:me", "did:plc:me"));
    CHECK(!indigo_chat_is_self("did:plc:me", "did:plc:you"));
    CHECK(!indigo_chat_is_self("", ""));

    CHECK(indigo_chat_convo_id_copy(id, sizeof id, "abc-123"));
    CHECK(strcmp(id, "abc-123") == 0);
    CHECK(!indigo_chat_convo_id_copy(id, sizeof id, "bad id"));
    CHECK(id[0] == '\0');
    CHECK(!indigo_chat_convo_id_copy(id, sizeof id, ""));
    CHECK(!indigo_chat_convo_id_copy(id, 4, "abcd"));
}

static void
test_chat_inbox_edits(void)
{
    indigo_chat_inbox box;
    indigo_chat_convo row;

    memset(&box, 0, sizeof box);
    box.count = 2;
    indigo_copy_utf8(box.items[0].id, sizeof box.items[0].id, "a");
    indigo_copy_utf8(box.items[1].id, sizeof box.items[1].id, "b");
    box.items[0].unread = 2;
    box.items[1].unread = 1;
    box.unread = 3;
    box.has_more = true;

    CHECK(indigo_chat_inbox_can_page(&box));
    CHECK(strcmp(indigo_chat_inbox_find(&box, "b")->id, "b") == 0);
    CHECK(indigo_chat_inbox_find(&box, "missing") == NULL);

    CHECK(indigo_chat_inbox_remove(&box, "a"));
    CHECK(box.count == 1);
    CHECK(box.unread == 1);
    CHECK(strcmp(box.items[0].id, "b") == 0);
    CHECK(!indigo_chat_inbox_remove(&box, "a"));

    memset(&row, 0, sizeof row);
    indigo_copy_utf8(row.id, sizeof row.id, "b");
    CHECK(!indigo_chat_inbox_add_front(&box, &row));
    indigo_copy_utf8(row.id, sizeof row.id, "c");
    row.unread = 4;
    CHECK(indigo_chat_inbox_add_front(&box, &row));
    CHECK(box.count == 2);
    CHECK(strcmp(box.items[0].id, "c") == 0);
    CHECK(strcmp(box.items[1].id, "b") == 0);
    CHECK(box.unread == 5);
}

static void
test_chat_join_requests(void)
{
    wf_agent_profile_view ann = { (char *)"did:plc:ann", (char *)"ann.test",
                                  (char *)"Ann", NULL, NULL, false };
    wf_agent_profile_view bob = { (char *)"did:plc:bob", (char *)"bob.test",
                                  NULL, NULL, NULL, false };
    wf_chat_join_request items[3];
    wf_chat_join_requests page;
    indigo_chat_join_requests list;

    memset(items, 0, sizeof items);
    items[0].convo_id = (char *)"convo-g";
    items[0].requested_by = ann;
    items[1].convo_id = (char *)"convo-g";
    items[1].requested_by = ann; /* duplicate DID: skipped */
    items[2].convo_id = (char *)"convo-g";
    items[2].requested_by = bob;
    memset(&page, 0, sizeof page);
    page.items = items;
    page.item_count = 3;
    page.cursor = (char *)"next";

    memset(&list, 0, sizeof list);
    CHECK(indigo_chat_join_requests_append_from_wolfram(&list, &page) == 2);
    CHECK(list.count == 2);
    CHECK(strcmp(list.items[0].did, "did:plc:ann") == 0);
    CHECK(strcmp(list.items[0].name, "Ann") == 0);
    CHECK(strcmp(list.items[0].handle, "@ann.test") == 0);
    CHECK(strcmp(list.items[1].name, "bob.test") == 0);
    CHECK(strcmp(list.cursor, "next") == 0);
    CHECK(list.has_more);
    CHECK(indigo_chat_join_requests_can_page(&list));

    CHECK(indigo_chat_join_requests_find(&list, "did:plc:bob") != NULL);
    CHECK(indigo_chat_join_requests_find(&list, "did:plc:none") == NULL);
    CHECK(indigo_chat_join_requests_move(&list, 9, 2));
    CHECK(list.selected == 1 && list.scroll == 0);
    CHECK(indigo_chat_join_requests_remove(&list, "did:plc:ann"));
    CHECK(list.count == 1);
    CHECK(strcmp(list.items[0].did, "did:plc:bob") == 0);
    CHECK(list.selected == 0);

    page.cursor = NULL;
    memset(&list, 0, sizeof list);
    indigo_chat_join_requests_append_from_wolfram(&list, &page);
    CHECK(!list.has_more);
    CHECK(list.cursor[0] == '\0');
}

static void
test_chat_long_id(void)
{
    char longid[200];
    wf_agent_profile_view m[2];
    wf_chat_convo convos[2];
    wf_chat_convo_list page;
    indigo_chat_inbox got;

    /* An id longer than the bridge accepts is left out, not shown with a cut id. */
    memset(longid, 'x', 199);
    longid[199] = '\0';
    memset(m, 0, sizeof m);
    m[0].did = (char *)"did:plc:me";
    m[1].did = (char *)"did:plc:ann";
    m[1].handle = (char *)"ann.test";
    memset(convos, 0, sizeof convos);
    convos[0].id = longid;
    convos[0].members = m;
    convos[0].member_count = 2;
    convos[1].id = (char *)"short-id";
    convos[1].members = m;
    convos[1].member_count = 2;
    memset(&page, 0, sizeof page);
    page.convos = convos;
    page.convo_count = 2;

    memset(&got, 0, sizeof got);
    CHECK(indigo_chat_inbox_append_from_wolfram(&got, &page, "did:plc:me") == 1);
    CHECK(got.count == 1);
    CHECK(strcmp(got.items[0].id, "short-id") == 0);
}

static void
test_chat_requests_label(void)
{
    char buf[64];

    CHECK(indigo_chat_requests_label(0, buf, sizeof buf));
    CHECK(strcmp(buf, "No requests") == 0);
    CHECK(indigo_chat_requests_label(-3, buf, sizeof buf));
    CHECK(strcmp(buf, "No requests") == 0);
    CHECK(indigo_chat_requests_label(1, buf, sizeof buf));
    CHECK(strcmp(buf, "1 request") == 0);
    CHECK(indigo_chat_requests_label(2, buf, sizeof buf));
    CHECK(strcmp(buf, "2 requests") == 0);
    CHECK(indigo_chat_requests_label(30, buf, sizeof buf));
    CHECK(strcmp(buf, "30 requests") == 0);

    /* The cap counts the terminator: "No requests" needs 12 bytes, "1 request" 10. */
    CHECK(indigo_chat_requests_label(0, buf, 12));
    CHECK(!indigo_chat_requests_label(0, buf, 11));
    CHECK(buf[0] == '\0');
    CHECK(indigo_chat_requests_label(1, buf, 10));
    CHECK(!indigo_chat_requests_label(1, buf, 9));
    CHECK(!indigo_chat_requests_label(2, buf, 0));
    CHECK(!indigo_chat_requests_label(2, NULL, sizeof buf));
}

static void
test_canvas_basics(void)
{
    indigo_canvas c;

    indigo_canvas_init(&c, 100, 50);
    CHECK(indigo_canvas_rect(&c, 1, 2, 3, 4, 0));
    CHECK(indigo_canvas_text(&c, 5, 6, 1.0f, 0, "hi %d", 42));
    CHECK(c.count == 2);
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[1]), "hi 42") == 0);
    {
        uint8_t modules[21 * 21] = {0};
        modules[0] = 1;
        CHECK(indigo_canvas_qr(&c, 10, 20, 2, 21, modules));
        CHECK(c.cmds[2].kind == INDIGO_CMD_QR);
        CHECK(c.cmds[2].qr_size == 21);
        CHECK(c.qr_size == 21 && c.qr[0] == 1);
    }
    CHECK(!c.overflow);
}

static void
test_canvas_text_fast_paths(void)
{
    indigo_canvas c;

    indigo_canvas_init(&c, 100, 50);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "literal"));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[0]), "literal") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "A  %s", "label"));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[1]), "A  label") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "pre %s post", "mid"));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[2]), "pre mid post") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%.*s%s", 3, "abcdef", "!"));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[3]), "abc!") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "100%% done"));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[4]), "100% done") == 0);
    /* The counter shapes are formatted without libc. */
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%u / %u", 3u, 7u));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[5]), "3 / 7") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%u replies", 0u));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[6]), "0 replies") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%d/%u", -5, 5u));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[7]), "-5/5") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%u", 4294967295u));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[8]), "4294967295") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%s%s", "a", "b"));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[9]), "ab") == 0);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%u%%", 115u));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[10]), "115%") == 0);
    /* A width or a precision still means exactly what libc says it means. */
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%.3s|%05u", "abcdef", 42u));
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[11]), "abc|00042") == 0);
    CHECK(c.count == 12);
}

static void
test_canvas_reinit_resets_state(void)
{
    indigo_canvas c;
    uint8_t modules[21 * 21] = {0};

    indigo_canvas_init(&c, 100, 50);
    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "stale"));
    CHECK(indigo_canvas_image(&c, 0, 0, 8, 8, "https://cdn.example/a.jpg", 0));
    modules[0] = 1;
    CHECK(indigo_canvas_qr(&c, 10, 20, 2, 21, modules));
    c.overflow = true;

    indigo_canvas_init(&c, 200, 100);
    CHECK(c.width == 200 && c.height == 100);
    CHECK(c.count == 0 && c.text_len == 0);
    CHECK(c.text[0] == '\0');
    CHECK(c.image_count == 0 && c.span_count == 0 && c.qr_size == 0);
    CHECK(!c.overflow);

    CHECK(indigo_canvas_text(&c, 0, 0, 1.0f, 0, "fresh"));
    CHECK(c.count == 1);
    CHECK(strcmp(indigo_canvas_cmd_text(&c, &c.cmds[0]), "fresh") == 0);
}

static void
test_canvas_overflow_is_bounded(void)
{
    indigo_canvas c;
    int accepted = 0;

    indigo_canvas_init(&c, 10, 10);

    for (int i = 0; i < INDIGO_CANVAS_MAX_CMDS + 10; i++) {
        accepted += indigo_canvas_rect(&c, 0, 0, 1, 1, 0) ? 1 : 0;
    }

    CHECK(accepted == INDIGO_CANVAS_MAX_CMDS);
    CHECK(c.overflow);

    indigo_canvas_init(&c, 10, 10);
    char big[INDIGO_CANVAS_TEXT_BYTES + 8];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    CHECK(!indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%s", big));
    CHECK(c.overflow);
    CHECK(c.count == 0);

    /* The small formatter measures both strings before it writes, so a format
     * that cannot fit fails without leaving a half-written command behind. */
    indigo_canvas_init(&c, 10, 10);
    CHECK(!indigo_canvas_text(&c, 0, 0, 1.0f, 0, "%s%s", big, big));
    CHECK(c.overflow);
    CHECK(c.count == 0);
}

static void
test_app_navigation(void)
{
    static indigo_app app;
    indigo_input in = {0};

    indigo_app_init(&app);
    CHECK(app.screen == INDIGO_SCREEN_SIGNIN);
    app.screen = INDIGO_SCREEN_HOME;

    /* Nothing is selected on an empty timeline, so A does nothing. */
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_HOME);

    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);

    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_HOME);

    in = (indigo_input) {0};
    CHECK(!indigo_app_should_quit(&app));
    in.quit = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_should_quit(&app));
}

static void
test_touch_navigation(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_rect menu = indigo_layout_button_rect(INDIGO_ACTION_MENU);
    indigo_rect back = indigo_layout_button_rect(INDIGO_ACTION_BACK);

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    in.touch_pressed = true;
    in.touch_x = (int) (menu.x + menu.w / 2);
    in.touch_y = (int) (menu.y + menu.h / 2);
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);

    /* The menu has five rows rather than the timeline's three. A drag that
     * starts on one of them scrolls the menu; the same drag from Close does
     * not. */
    {
        indigo_rect row = indigo_layout_button_rect(INDIGO_ACTION_MENU0);

        in = (indigo_input) {0};
        in.drag_start_x = (int) (row.x + row.w / 2);
        in.drag_start_y = (int) (row.y + row.h / 2);
        in.drag_rows = 2;
        indigo_app_update(&app, &in);
        CHECK(app.menu.selected == 2);

        in.drag_start_x = (int) (back.x + back.w / 2);
        in.drag_start_y = (int) (back.y + back.h / 2);
        in.drag_rows = 1;
        indigo_app_update(&app, &in);
        CHECK(app.menu.selected == 2);

        in.drag_start_x = (int) (row.x + row.w / 2);
        in.drag_start_y = (int) (row.y + row.h / 2);
        in.drag_rows = -2;
        indigo_app_update(&app, &in);
        CHECK(app.menu.selected == 0);
    }

    /* Releasing a drag on a row must not also choose it. */
    {
        indigo_rect row = indigo_layout_button_rect(INDIGO_ACTION_MENU0);

        in = (indigo_input) {.touch_released = true, .touch_dragged = true};
        in.touch_x = (int) (row.x + row.w / 2);
        in.touch_y = (int) (row.y + row.h / 2);
        indigo_app_update(&app, &in);
        CHECK(app.screen == INDIGO_SCREEN_MENU);
        CHECK(app.menu.selected == 0);
    }

    in = (indigo_input) {.touch_pressed = true, .touch_x = (int) (back.x + back.w / 2),
                         .touch_y = (int) (back.y + back.h / 2)};
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_HOME);

    /* A held touch must not re-trigger. */
    app.screen = INDIGO_SCREEN_PROFILE;
    app.history[0] = INDIGO_SCREEN_HOME;
    app.history_count = 1;
    in.touch_pressed = false;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_PROFILE);
}

static bool
overlap(indigo_rect a, indigo_rect b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

static void
test_buttons_spaced_and_on_screen(void)
{
    static const indigo_action home_ui[] = {
        INDIGO_ACTION_ROW0, INDIGO_ACTION_ROW1, INDIGO_ACTION_ROW2,
        INDIGO_ACTION_LIKE, INDIGO_ACTION_REPOST, INDIGO_ACTION_OPEN, INDIGO_ACTION_REFRESH,
        INDIGO_ACTION_MENU};
    static const indigo_action pills[] = {
        INDIGO_ACTION_LIKE, INDIGO_ACTION_REPOST, INDIGO_ACTION_OPEN, INDIGO_ACTION_REFRESH};
    enum { N = sizeof home_ui / sizeof home_ui[0], P = sizeof pills / sizeof pills[0] };

    for (int i = 0; i < N; i++) {
        indigo_rect r = indigo_layout_button_rect(home_ui[i]);

        CHECK(r.x >= 0 && r.x + r.w <= INDIGO_BOTTOM_WIDTH);
        CHECK(r.y >= 0 && r.y + r.h <= INDIGO_BOTTOM_HEIGHT);
        CHECK(r.h >= 34.0f);
        for (int j = i + 1; j < N; j++) {
            CHECK(!overlap(r, indigo_layout_button_rect(home_ui[j])));
        }
        CHECK(indigo_layout_hit(INDIGO_SCREEN_HOME, (int) (r.x + r.w / 2),
                                (int) (r.y + r.h / 2)) == home_ui[i]);
    }

    /* Pills are 6px apart; the gap between them is dead space. */
    for (int i = 0; i + 1 < P; i++) {
        indigo_rect a = indigo_layout_button_rect(pills[i]);
        indigo_rect b = indigo_layout_button_rect(pills[i + 1]);

        CHECK(b.x - (a.x + a.w) >= 6.0f);
        CHECK(indigo_layout_hit(INDIGO_SCREEN_HOME, (int) (a.x + a.w + 3), (int) a.y + 5) ==
              INDIGO_ACTION_NONE);
    }
    /* The profile stacks five rows of buttons and still has to leave room for
     * a status line. Asserting only that each rect is on screen would have
     * missed a status line pushed past the bottom edge. */
    {
        static const indigo_action prof[] = {
            INDIGO_ACTION_FOLLOW, INDIGO_ACTION_MUTE, INDIGO_ACTION_BLOCK,
            INDIGO_ACTION_FOLLOWERS, INDIGO_ACTION_FOLLOWING, INDIGO_ACTION_POSTS,
            INDIGO_ACTION_PINNED, INDIGO_ACTION_BACK};
        float lowest = 0.0f;

        for (int i = 0; i < (int) (sizeof prof / sizeof prof[0]); i++) {
            indigo_rect r = indigo_layout_button_rect(prof[i]);

            CHECK(r.x >= 0 && r.x + r.w <= INDIGO_BOTTOM_WIDTH);
            CHECK(r.y >= 0 && r.y + r.h <= INDIGO_BOTTOM_HEIGHT);
            CHECK(r.h >= 34.0f);
            for (int j = i + 1; j < (int) (sizeof prof / sizeof prof[0]); j++) {
                CHECK(!overlap(r, indigo_layout_button_rect(prof[j])));
            }
            if (r.y + r.h > lowest) {
                lowest = r.y + r.h;
            }
        }
        /* Back sits in the header bar, so the row-based buttons end at Posts. */
        float rows_lowest = 0.0f;

        for (int i = 0; i < 7; i++) {
            indigo_rect r = indigo_layout_button_rect(prof[i]);

            if (r.y + r.h > rows_lowest) {
                rows_lowest = r.y + r.h;
            }
        }
        /* One 0.6-scale text line plus a little clearance. A status line
         * pushed past the bottom edge is invisible, which is how the last
         * version of this screen lost its error messages. */
        CHECK(rows_lowest + 20.0f <= INDIGO_BOTTOM_HEIGHT);
    }

    CHECK(indigo_layout_hit(INDIGO_SCREEN_HOME, 0, 0) == INDIGO_ACTION_NONE);
    CHECK(indigo_layout_hit(INDIGO_SCREEN_PROFILE, 160, 20) == INDIGO_ACTION_NONE);
    CHECK(indigo_layout_hit(INDIGO_SCREEN_MENU, 160, 20) == INDIGO_ACTION_NONE);
}

static unsigned
count_text(const indigo_canvas *c, const char *needle)
{
    unsigned n = 0;

    for (unsigned i = 0; i < c->count; i++) {
        if (c->cmds[i].kind == INDIGO_CMD_TEXT &&
            strstr(indigo_canvas_cmd_text(c, &c->cmds[i]), needle)) {
            n++;
        }
    }

    return n;
}

static void
test_layout_invariants(void)
{
    static indigo_canvas top;
    static indigo_canvas bottom;

    for (int screen = 0; screen <= INDIGO_SCREEN_SEARCH; screen++) {
        static indigo_app app;
        indigo_input in = {0};

        indigo_app_init(&app);
        app.screen = (indigo_screen) screen;
        indigo_layout_build(&app, &in, &top, &bottom);

        CHECK(top.width == 400 && top.height == 240);
        CHECK(bottom.width == 320 && bottom.height == 240);
        CHECK(!top.overflow && !bottom.overflow);

        const indigo_canvas *both[] = {&top, &bottom};

        for (int k = 0; k < 2; k++) {
            for (unsigned i = 0; i < both[k]->count; i++) {
                const indigo_cmd *cmd = &both[k]->cmds[i];

                if (cmd->kind == INDIGO_CMD_RECT) {
                    CHECK(cmd->x >= 0 && cmd->y >= 0);
                    CHECK(cmd->x + cmd->w <= (float) both[k]->width);
                    CHECK(cmd->y + cmd->h <= (float) both[k]->height);
                } else {
                    CHECK(cmd->x >= 0 && cmd->y >= 0);
                    CHECK(cmd->x < (float) both[k]->width && cmd->y < (float) both[k]->height);
                }
            }
        }

        /* START is hinted exactly where it exits: sign-in, Home and the menu. */
        CHECK(count_text(&top, "START") + count_text(&bottom, "START") ==
              (screen == INDIGO_SCREEN_SIGNIN || screen == INDIGO_SCREEN_HOME ||
               screen == INDIGO_SCREEN_BOOKMARKS || screen == INDIGO_SCREEN_MENU
                   ? 1u
                   : 0u));
    }
}

static indigo_post
make_post(const char *uri, const char *text)
{
    indigo_post p = {0};

    indigo_copy_utf8(p.uri, sizeof p.uri, uri);
    indigo_copy_utf8(p.cid, sizeof p.cid, "bafycid");
    indigo_copy_utf8(p.handle, sizeof p.handle, "rhi.example.social");
    indigo_copy_utf8(p.text, sizeof p.text, text);
    return p;
}

static void
test_drag_scrolls_feeds(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_rect row = indigo_layout_button_rect(INDIGO_ACTION_ROW0);
    indigo_rect like = indigo_layout_button_rect(INDIGO_ACTION_LIKE);
    indigo_post p;
    char uri[48];

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    for (int i = 0; i < 8; i++) {
        snprintf(uri, sizeof uri, "at://a/app.bsky.feed.post/%d", i);
        p = make_post(uri, "post");
        indigo_timeline_append(&app.timeline, &p);
    }
    CHECK(app.timeline.selected == 0);

    /* A drag that began on a row moves the selection by the rows it covered: up is
     * forward, down is back, and it stops at the ends. */
    in.drag_start_x = (int) (row.x + row.w / 2);
    in.drag_start_y = (int) (row.y + row.h / 2);
    in.drag_rows = 2;
    indigo_app_update(&app, &in);
    CHECK(app.timeline.selected == 2);
    in.drag_rows = -1;
    indigo_app_update(&app, &in);
    CHECK(app.timeline.selected == 1);
    in.drag_rows = 50;
    indigo_app_update(&app, &in);
    CHECK(app.timeline.selected == 7);
    in.drag_rows = -50;
    indigo_app_update(&app, &in);
    CHECK(app.timeline.selected == 0);

    /* A frame with no movement, and a drag that began on a button, move nothing. */
    in.drag_rows = 0;
    indigo_app_update(&app, &in);
    CHECK(app.timeline.selected == 0);
    in.drag_start_x = (int) (like.x + like.w / 2);
    in.drag_start_y = (int) (like.y + like.h / 2);
    in.drag_rows = 3;
    indigo_app_update(&app, &in);
    CHECK(app.timeline.selected == 0);
}

static void
test_thread_navigation(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_post posts[3];

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    posts[0] = make_post("at://a/app.bsky.feed.post/1", "one");
    indigo_timeline_append(&app.timeline, &posts[0]);

    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_THREAD);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_THREAD);
    CHECK(strcmp(app.request_post_uri, "at://a/app.bsky.feed.post/1") == 0);

    posts[1] = make_post("at://a/app.bsky.feed.post/0", "parent");
    posts[2] = make_post("at://a/app.bsky.feed.post/2", "reply");
    {
        indigo_post list[3] = {posts[1], posts[0], posts[2]};

        indigo_app_thread_loaded(&app, list, 3, 1, posts[1].uri);
    }
    CHECK(app.thread.count == 3);
    CHECK(app.thread.selected == 1);

    /* Like on the thread updates the timeline copy too. */
    in = (indigo_input) {0};
    in.like = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_LIKE);
    CHECK(app.thread.posts[1].like_pending);
    CHECK(app.timeline.posts[0].like_pending);

    /* B returns to where the thread was opened from. */
    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_HOME);
}

static void
test_thread_mute_state(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_post p = make_post("at://did:plc:me/app.bsky.feed.post/1", "one");

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    indigo_copy_utf8(p.handle, sizeof p.handle, "someone.test");
    indigo_copy_utf8(app.signin.account, sizeof app.signin.account, "me.test");
    indigo_timeline_append(&app.thread, &p);
    app.thread_focus = 0;
    indigo_copy_utf8(app.thread_root, sizeof app.thread_root, p.uri);
    CHECK(!indigo_app_thread_muted(&app));

    /* The fourth pill is the toggle on someone else's post; a press asks for
     * the root, and only the root. */
    {
        indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_MUTE_THREAD);

        in = (indigo_input) {0};
        in.touch_pressed = true;
        in.touch_x = (int) (r.x + r.w / 2);
        in.touch_y = (int) (r.y + r.h / 2);
        indigo_app_update(&app, &in);
    }
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_THREAD_MUTE);
    CHECK(app.request_thread_mute);
    CHECK(strcmp(app.request_post_uri, p.uri) == 0);

    /* A failure leaves the open thread, its row and its scroll alone, and is
     * said where the person is looking. */
    app.request = INDIGO_REQUEST_NONE;
    indigo_app_thread_mute_failed(&app, "The service refused.");
    CHECK(app.screen == INDIGO_SCREEN_THREAD);
    CHECK(app.thread.selected == 0);
    CHECK(app.thread.scroll == 0);
    CHECK(app.thread.count == 1);
    CHECK(!indigo_app_thread_muted(&app));
    CHECK(app.thread.status_is_error);
    CHECK(strcmp(app.thread.status, "The service refused.") == 0);

    /* Success is reflected only when the done event arrives, and only for the
     * root it addressed. */
    indigo_app_thread_mute_done(&app, p.uri, true);
    CHECK(indigo_app_thread_muted(&app));
    indigo_copy_utf8(app.thread_root, sizeof app.thread_root,
                     "at://did:plc:me/app.bsky.feed.post/9");
    CHECK(!indigo_app_thread_muted(&app));
}

static void
test_delete_post_confirmation(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_post p = make_post("at://did:plc:me/app.bsky.feed.post/1", "my post");
    indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_DELETE);
    indigo_field field;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    strcpy(app.signin.account, "me.test");
    strcpy(p.handle, "me.test");
    indigo_timeline_append(&app.thread, &p);

    /* Opening the prompt is inert, and Back cancels without a request. */
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + r.w / 2);
    in.touch_y = (int) (r.y + r.h / 2);
    indigo_app_update(&app, &in);
    CHECK(app.confirm_delete);
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_NONE);
    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(!app.confirm_delete);
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_NONE);

    /* A physical confirmation is the only point that creates the request. */
    in = (indigo_input) {0};
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + r.w / 2);
    in.touch_y = (int) (r.y + r.h / 2);
    indigo_app_update(&app, &in);
    CHECK(app.confirm_delete);
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(!app.confirm_delete);
    CHECK(indigo_app_take_request(&app, &field) == INDIGO_REQUEST_DELETE_POST);
    CHECK(strcmp(app.request_post_uri, p.uri) == 0);

    /* A post by a different handle never gets the delete action. */
    strcpy(app.signin.account, "someone.else");
    in = (indigo_input) {0};
    in.page_down = true;
    indigo_app_update(&app, &in);
    CHECK(!app.confirm_delete);
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_NONE);
}

static void
test_delete_post_result_removes_stale_rows(void)
{
    static indigo_app app;
    indigo_post p = make_post("at://did:plc:me/app.bsky.feed.post/1", "my post");

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    app.history[0] = INDIGO_SCREEN_HOME;
    app.history_count = 1;
    indigo_timeline_append(&app.timeline, &p);
    indigo_timeline_append(&app.thread, &p);
    indigo_app_delete_done(&app, p.uri);
    CHECK(app.timeline.count == 0);
    CHECK(app.thread.count == 0);
    CHECK(app.screen == INDIGO_SCREEN_HOME);
    CHECK(strcmp(app.timeline.status, "Post deleted.") == 0);
}

static void
test_compose_thread_draft(void)
{
    indigo_compose c = {0};
    const char *texts[INDIGO_THREAD_POSTS_MAX];

    c.mode = INDIGO_COMPOSE_POST;
    CHECK(indigo_compose_can_extend(&c));
    CHECK(!indigo_compose_extend(&c));

    snprintf(c.text, sizeof c.text, "first");
    CHECK(indigo_compose_extend(&c));
    CHECK(c.thread_count == 1);
    CHECK(c.text[0] == '\0');
    CHECK(!c.status_is_error);
    snprintf(c.text, sizeof c.text, "second");
    CHECK(indigo_compose_extend(&c));
    snprintf(c.text, sizeof c.text, "third");
    CHECK(indigo_compose_thread_texts(&c, texts) == 3);
    CHECK(strcmp(texts[0], "first") == 0);
    CHECK(strcmp(texts[1], "second") == 0);
    CHECK(strcmp(texts[2], "third") == 0);

    /* The current post counts toward the eight-post limit. */
    while (indigo_compose_can_extend(&c)) {
        snprintf(c.text, sizeof c.text, "more");
        CHECK(indigo_compose_extend(&c));
    }
    CHECK(c.thread_count == INDIGO_THREAD_POSTS_MAX - 1);
    snprintf(c.text, sizeof c.text, "last");
    CHECK(!indigo_compose_can_extend(&c));
    CHECK(indigo_compose_thread_texts(&c, texts) == INDIGO_THREAD_POSTS_MAX);
    CHECK(strcmp(texts[INDIGO_THREAD_POSTS_MAX - 1], "last") == 0);

    /* Images, replies and quotes cannot be extended into a thread. */
    memset(&c, 0, sizeof c);
    c.mode = INDIGO_COMPOSE_POST;
    snprintf(c.image, sizeof c.image, "/photo.jpg");
    CHECK(!indigo_compose_can_extend(&c));
    c.image[0] = '\0';
    c.has_target = true;
    c.mode = INDIGO_COMPOSE_REPLY;
    CHECK(!indigo_compose_can_extend(&c));
    c.mode = INDIGO_COMPOSE_QUOTE;
    CHECK(!indigo_compose_can_extend(&c));
    CHECK(indigo_compose_thread_texts(NULL, texts) == 0);
}

static void
test_compose_reply_gate(void)
{
    indigo_compose c = {0};

    c.mode = INDIGO_COMPOSE_POST;

    /* Everyone is the default, and no threadgate at all already means it. */
    CHECK(c.reply_gate == INDIGO_REPLY_GATE_EVERYONE);
    CHECK(strcmp(indigo_compose_gate_label(&c), "Everyone") == 0);
    CHECK(strcmp(indigo_compose_gate_short(&c), "Everyone") == 0);
    CHECK(indigo_compose_can_gate(&c));

    /* The choice cycles and wraps back round. */
    indigo_compose_gate_cycle(&c);
    CHECK(c.reply_gate == INDIGO_REPLY_GATE_FOLLOWED_MENTIONED);
    CHECK(strcmp(indigo_compose_gate_label(&c), "People you follow and mention") == 0);
    CHECK(strcmp(indigo_compose_gate_short(&c), "Follows + mentions") == 0);

    indigo_compose_gate_cycle(&c);
    CHECK(c.reply_gate == INDIGO_REPLY_GATE_NOBODY);
    CHECK(strcmp(indigo_compose_gate_label(&c), "Nobody") == 0);
    CHECK(strcmp(indigo_compose_gate_short(&c), "Nobody") == 0);

    indigo_compose_gate_cycle(&c);
    CHECK(c.reply_gate == INDIGO_REPLY_GATE_EVERYONE);

    /* Mid-send the choice is frozen, as the reply/quote switch is, but the
     * pill keeps showing it rather than snapping to "Plain post" under the
     * thumb that just hit Post. */
    c.sending = true;
    CHECK(indigo_compose_can_gate(&c));
    c.reply_gate = INDIGO_REPLY_GATE_NOBODY;
    indigo_compose_gate_cycle(&c);
    CHECK(c.reply_gate == INDIGO_REPLY_GATE_NOBODY);
    c.sending = false;

    /* Neither a reply nor a quote is offered the choice. */
    c.has_target = true;
    c.mode = INDIGO_COMPOSE_REPLY;
    CHECK(!indigo_compose_can_gate(&c));
    indigo_compose_gate_cycle(&c);
    CHECK(c.reply_gate == INDIGO_REPLY_GATE_NOBODY);

    c.mode = INDIGO_COMPOSE_QUOTE;
    CHECK(!indigo_compose_can_gate(&c));
    indigo_compose_gate_cycle(&c);
    CHECK(c.reply_gate == INDIGO_REPLY_GATE_NOBODY);
}

static void
test_new_post_reply_gate(void)
{
    static indigo_app app;
    indigo_input in = {0};

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;

    /* B on Home opens the menu, and Compose is the first thing in it. */
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);

    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);
    CHECK(app.compose.mode == INDIGO_COMPOSE_POST);
    CHECK(!app.compose.has_target);

    /* With no target there is no reply/quote to switch, so Y picks the gate. */
    CHECK(app.compose.reply_gate == INDIGO_REPLY_GATE_EVERYONE);

    in = (indigo_input) {0};
    in.like = true;
    indigo_app_update(&app, &in);
    CHECK(app.compose.reply_gate == INDIGO_REPLY_GATE_FOLLOWED_MENTIONED);
    indigo_app_update(&app, &in);
    CHECK(app.compose.reply_gate == INDIGO_REPLY_GATE_NOBODY);
    indigo_app_update(&app, &in);
    CHECK(app.compose.reply_gate == INDIGO_REPLY_GATE_EVERYONE);

    /* The pill under the draft is that same control, by touch. */
    in = (indigo_input) {0};
    in.touch_pressed = true;
    in.touch_x = 80;
    in.touch_y = 162;
    indigo_app_update(&app, &in);
    CHECK(app.compose.reply_gate == INDIGO_REPLY_GATE_FOLLOWED_MENTIONED);

    /* A reply keeps Y on the reply/quote switch and leaves the gate alone. */
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_HOME);
}

/* Advance width of one glyph, as wrap.h prices it for line breaking. */
static unsigned
advance_count(const char *s)
{
    unsigned n = 0;

    for (; *s; s++) {
        if (((unsigned char) *s & 0xC0) != 0x80) {
            n++;
        }
    }
    return n;
}

/* The reply gate's three wordings all have to fit the compose pill, and the
 * longest is easy to lengthen by accident, so check every one of them. */
/* Attaching an image: the picker is the menu screen filled with the folder's
 * pictures, choosing one asks for alt text, and the same control takes it off.
 * Which files count (type, size, dotfiles) is Wolfram's and tested there; here,
 * that Indigo wires the folder, the compose state and the request. */
/* The file operations every store shares. */
static void
test_store_file(void)
{
    const char *path = "build-host/file-test.dat";
    char bad[64];
    char buf[16];
    size_t n = 99;
    FILE *f;

    snprintf(bad, sizeof bad, "%s.bad", path);
    mkdir("build-host", 0777);
    indigo_file_remove(path);
    indigo_file_remove(bad);

    CHECK(indigo_file_read(path, buf, sizeof buf, &n) == INDIGO_STORE_MISSING && n == 0);
    CHECK(indigo_file_remove(path) == INDIGO_STORE_OK);

    CHECK(indigo_file_write_atomic(path, "hello", 5) == INDIGO_STORE_OK);
    CHECK(indigo_file_read(path, buf, sizeof buf, &n) == INDIGO_STORE_OK);
    CHECK(n == 5 && memcmp(buf, "hello", 5) == 0);

    /* A second write replaces the first and leaves no temporary file behind. */
    CHECK(indigo_file_write_atomic(path, "abc", 3) == INDIGO_STORE_OK);
    CHECK(indigo_file_read(path, buf, sizeof buf, &n) == INDIGO_STORE_OK && n == 3);
    f = fopen("build-host/file-test.dat.tmp", "rb");
    CHECK(f == NULL);
    if (f) {
        fclose(f);
    }

    /* A file longer than the buffer comes back as exactly the buffer. */
    CHECK(indigo_file_write_atomic(path, "0123456789", 10) == INDIGO_STORE_OK);
    CHECK(indigo_file_read(path, buf, 4, &n) == INDIGO_STORE_OK && n == 4);

    /* A damaged file moves aside, replacing an earlier one. */
    indigo_file_set_aside(path);
    f = fopen(path, "rb");
    CHECK(f == NULL);
    if (f) {
        fclose(f);
    }
    CHECK(indigo_file_read(bad, buf, sizeof buf, &n) == INDIGO_STORE_OK && n == 10);
    CHECK(indigo_file_write_atomic(path, "x", 1) == INDIGO_STORE_OK);
    indigo_file_set_aside(path);
    CHECK(indigo_file_read(bad, buf, sizeof buf, &n) == INDIGO_STORE_OK && n == 1);

    /* Bad arguments are an I/O error, not a crash. */
    CHECK(indigo_file_write_atomic(NULL, "x", 1) == INDIGO_STORE_IO);
    CHECK(indigo_file_write_atomic(path, NULL, 1) == INDIGO_STORE_IO);
    CHECK(indigo_file_read(path, NULL, 4, &n) == INDIGO_STORE_IO);
    indigo_file_set_aside(NULL);

    indigo_file_remove(bad);
}

static void
test_attach_image(void)
{
    char dir[] = "build-host/attach-test";
    char path[256];
    static indigo_app app;
    indigo_input in = {0};

    mkdir("build-host", 0777);
    mkdir(dir, 0777);
    snprintf(path, sizeof path, "%s/b.png", dir);
    FILE *f = fopen(path, "wb");
    if (f) {
        fputs("png", f);
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/a.jpg", dir);
    f = fopen(path, "wb");
    if (f) {
        fputs("jpg", f);
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/notes.txt", dir);
    f = fopen(path, "wb");
    if (f) {
        fputs("x", f);
        fclose(f);
    }

    indigo_app_init(&app);
    indigo_copy_utf8(app.images_dir, sizeof app.images_dir, dir);
    app.screen = INDIGO_SCREEN_HOME;
    indigo_copy_utf8(app.compose.text, sizeof app.compose.text, "a post with a picture");
    app.screen = INDIGO_SCREEN_COMPOSE;
    app.compose.mode = INDIGO_COMPOSE_POST;
    CHECK(!indigo_compose_has_image(&app.compose));

    /* Select opens the picker: two pictures in name order, then Close. */
    in.refresh = true;
    indigo_app_update(&app, &in);
    in.refresh = false;
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.picking_image);
    CHECK(strcmp(app.menu.title, "Images") == 0);
    CHECK(app.menu.count == 3);
    CHECK(strcmp(app.menu.items[0].label, "a.jpg") == 0);
    CHECK(strcmp(app.menu.items[1].label, "b.png") == 0);
    CHECK(app.menu.items[2].kind == INDIGO_MENU_CLOSE);

    /* Choosing the second one attaches it and asks for alt text. */
    in.down = true;
    indigo_app_update(&app, &in);
    in.down = false;
    in.confirm = true;
    indigo_app_update(&app, &in);
    in.confirm = false;
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);
    CHECK(indigo_compose_has_image(&app.compose));
    CHECK(strcmp(indigo_compose_image_name(&app.compose), "b.png") == 0);
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_EDIT_IMAGE_ALT);
    indigo_app_take_request(&app, NULL);
    indigo_app_set_image_alt(&app, "a small test picture");
    CHECK(strcmp(app.compose.image_alt, "a small test picture") == 0);

    /* The controls draw, and the same one takes the picture off again. */
    {
        indigo_canvas top;
        indigo_canvas bot;

        indigo_layout_build(&app, &in, &top, &bot);
        CHECK(!top.overflow && !bot.overflow);
    }
    in.refresh = true;
    indigo_app_update(&app, &in);
    in.refresh = false;
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);
    CHECK(!indigo_compose_has_image(&app.compose));
    CHECK(app.compose.image_alt[0] == '\0');

    /* An empty folder still has a way out. */
    snprintf(path, sizeof path, "%s/a.jpg", dir);
    remove(path);
    snprintf(path, sizeof path, "%s/b.png", dir);
    remove(path);
    in.refresh = true;
    indigo_app_update(&app, &in);
    in.refresh = false;
    CHECK(app.menu.count == 1 && app.menu.items[0].kind == INDIGO_MENU_CLOSE);
    in.confirm = true;
    indigo_app_update(&app, &in);
    in.confirm = false;
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);

    /* A published post forgets the picture so the next one does not carry it. */
    indigo_copy_utf8(app.compose.image, sizeof app.compose.image, "/x/y.png");
    app.compose.sending = true;
    indigo_app_publish_done(&app);
    CHECK(!indigo_compose_has_image(&app.compose));

    snprintf(path, sizeof path, "%s/notes.txt", dir);
    remove(path);
    remove(dir);
}

/* The picker also lists the camera's DCIM/<folder>/<image> files, after the
 * app folder's own, and choosing one attaches its full path. */
static void
test_attach_camera_folder(void)
{
    char camera[] = "build-host/attach-camera";
    char appdir[] = "build-host/attach-camera-app";
    char path[256];
    static indigo_app app;
    indigo_input in = {0};
    FILE *f;

    mkdir("build-host", 0777);
    mkdir(camera, 0777);
    mkdir(appdir, 0777);
    snprintf(path, sizeof path, "%s/100NIN01", camera);
    mkdir(path, 0777);
    snprintf(path, sizeof path, "%s/100NIN01/IMG_0002.JPG", camera);
    f = fopen(path, "wb");
    if (f) {
        fputs("jpg", f);
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/100NIN01/notes.txt", camera);
    f = fopen(path, "wb");
    if (f) {
        fputs("x", f);
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/top.png", camera);
    f = fopen(path, "wb");
    if (f) {
        fputs("png", f);
        fclose(f);
    }

    indigo_app_init(&app);
    indigo_copy_utf8(app.images_dir, sizeof app.images_dir, appdir);
    indigo_copy_utf8(app.camera_dir, sizeof app.camera_dir, camera);
    app.screen = INDIGO_SCREEN_COMPOSE;
    app.compose.mode = INDIGO_COMPOSE_POST;
    indigo_copy_utf8(app.compose.text, sizeof app.compose.text, "a post with a camera picture");

    in.refresh = true;
    indigo_app_update(&app, &in);
    in.refresh = false;
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.picking_image);
    /* Nothing in the app folder; the camera's picture and top-level picture,
     * in name order, then Close. The text file is not an image. */
    CHECK(app.menu.count == 3);
    CHECK(strcmp(app.menu.items[0].label, "100NIN01/IMG_0002.JPG") == 0);
    CHECK(app.menu.items[0].camera);
    CHECK(strcmp(app.menu.items[1].label, "top.png") == 0);
    CHECK(app.menu.items[1].camera);
    CHECK(app.menu.items[2].kind == INDIGO_MENU_CLOSE);

    /* Choosing the subfolder picture attaches its full path. */
    in.confirm = true;
    indigo_app_update(&app, &in);
    in.confirm = false;
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);
    CHECK(indigo_compose_has_image(&app.compose));
    snprintf(path, sizeof path, "%s/100NIN01/IMG_0002.JPG", camera);
    CHECK(strcmp(app.compose.image, path) == 0);
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_EDIT_IMAGE_ALT);
    indigo_app_take_request(&app, NULL);

    /* An app-folder picture is still under the app folder. */
    snprintf(path, sizeof path, "%s/own.jpg", appdir);
    f = fopen(path, "wb");
    if (f) {
        fputs("jpg", f);
        fclose(f);
    }
    indigo_compose_clear_image(&app.compose);
    app.screen = INDIGO_SCREEN_COMPOSE;
    in.refresh = true;
    indigo_app_update(&app, &in);
    in.refresh = false;
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.count == 4);
    CHECK(strcmp(app.menu.items[0].label, "own.jpg") == 0);
    CHECK(!app.menu.items[0].camera);
    in.confirm = true;
    indigo_app_update(&app, &in);
    in.confirm = false;
    snprintf(path, sizeof path, "%s/own.jpg", appdir);
    CHECK(strcmp(app.compose.image, path) == 0);

    snprintf(path, sizeof path, "%s/own.jpg", appdir);
    remove(path);
    snprintf(path, sizeof path, "%s/100NIN01/IMG_0002.JPG", camera);
    remove(path);
    snprintf(path, sizeof path, "%s/100NIN01/notes.txt", camera);
    remove(path);
    snprintf(path, sizeof path, "%s/100NIN01", camera);
    remove(path);
    snprintf(path, sizeof path, "%s/top.png", camera);
    remove(path);
    remove(camera);
    remove(appdir);
}

static void
test_compose_gate_text_fits(void)
{
    static const char *drafts[] = {
        "",
        "A draft that runs long enough to fill every line the compose box allows, "
        "so the gate line below it is pushed as far down as it will go.",
    };
    static indigo_app app;
    indigo_input in = {0};

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_COMPOSE;
    app.compose.mode = INDIGO_COMPOSE_POST;

    for (unsigned d = 0; d < sizeof drafts / sizeof drafts[0]; d++) {
        indigo_copy_utf8(app.compose.text, sizeof app.compose.text, drafts[d]);

        for (unsigned g = 0; g < (unsigned) INDIGO_REPLY_GATE_COUNT; g++) {
            indigo_canvas top;
            indigo_canvas bot;
            const indigo_canvas *screens[2];

            app.compose.reply_gate = (indigo_reply_gate) g;
            indigo_layout_build(&app, &in, &top, &bot);
            screens[0] = &top;
            screens[1] = &bot;

            for (unsigned s = 0; s < 2; s++) {
                const indigo_canvas *c = screens[s];

                CHECK(!c->overflow);
                for (unsigned i = 0; i < c->count; i++) {
                    const indigo_cmd *cmd = &c->cmds[i];
                    double right;

                    if (cmd->kind != INDIGO_CMD_TEXT) {
                        continue;
                    }
                    right = (double) cmd->x +
                            (double) advance_count(indigo_canvas_cmd_text(c, cmd)) *
                                (double) INDIGO_CHAR_WIDTH * (double) cmd->scale;
                    /* No text may run off the edge of its own screen. */
                    CHECK(right <= (double) c->width);
                }
            }
        }
    }
}

static void
test_compose_flow(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_post target = make_post("at://a/app.bsky.feed.post/1", "hello");

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    indigo_timeline_append(&app.thread, &target);
    indigo_copy_utf8(app.thread_uri, sizeof app.thread_uri, target.uri);

    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);
    CHECK(app.compose.mode == INDIGO_COMPOSE_REPLY);
    CHECK(app.compose.has_target);

    /* Nothing to send until there is text. */
    in = (indigo_input) {0};
    in.repost = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);

    indigo_app_set_draft(&app, "my reply");
    in.like = true;
    in.repost = false;
    indigo_app_update(&app, &in);
    CHECK(app.compose.mode == INDIGO_COMPOSE_QUOTE);
    indigo_app_update(&app, &in);
    CHECK(app.compose.mode == INDIGO_COMPOSE_REPLY);

    /* Cancelling keeps the draft. */
    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_THREAD);
    CHECK(strcmp(app.compose.text, "my reply") == 0);

    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);
    in = (indigo_input) {0};
    in.repost = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_PUBLISH);
    CHECK(app.compose.sending);

    /* A failure keeps the draft and the screen. */
    indigo_app_publish_failed(&app, "Could not reach the network.");
    CHECK(!app.compose.sending);
    CHECK(app.compose.status_is_error);
    CHECK(strcmp(app.compose.text, "my reply") == 0);
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);

    /* Success clears the draft and leaves compose. */
    app.compose.sending = true;
    indigo_app_publish_done(&app);
    CHECK(app.compose.text[0] == '\0');
    CHECK(app.screen == INDIGO_SCREEN_THREAD);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_THREAD);
}

static void
test_compose_thread_touch_flow(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field field;
    indigo_rect thread_button;
    indigo_rect send_button;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_COMPOSE;
    app.compose.mode = INDIGO_COMPOSE_POST;
    snprintf(app.compose.text, sizeof app.compose.text, "first post");
    thread_button = indigo_layout_button_rect(INDIGO_ACTION_THREAD_EXTEND);
    CHECK(indigo_layout_hit_app(&app, (int) (thread_button.x + thread_button.w / 2),
                                (int) (thread_button.y + thread_button.h / 2)) ==
          INDIGO_ACTION_THREAD_EXTEND);
    in.touch_pressed = true;
    in.touch_x = (int) (thread_button.x + thread_button.w / 2);
    in.touch_y = (int) (thread_button.y + thread_button.h / 2);
    indigo_app_update(&app, &in);
    CHECK(app.compose.thread_count == 1);
    CHECK(strcmp(app.compose.thread_texts[0], "first post") == 0);
    CHECK(app.compose.text[0] == '\0');

    /* The same row is a full-width image control on replies and quotes. */
    app.compose.has_target = true;
    CHECK(indigo_layout_hit_app(&app, 290, 130) == INDIGO_ACTION_ATTACH);
    app.compose.has_target = false;
    snprintf(app.compose.text, sizeof app.compose.text, "second post");
    send_button = indigo_layout_button_rect(INDIGO_ACTION_SEND);
    in = (indigo_input) {0};
    in.touch_pressed = true;
    in.touch_x = (int) (send_button.x + send_button.w / 2);
    in.touch_y = (int) (send_button.y + send_button.h / 2);
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &field) == INDIGO_REQUEST_PUBLISH);
    CHECK(app.compose.sending);
}

static void
test_partial_thread_publish_clears_draft(void)
{
    static indigo_app app;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_COMPOSE;
    app.history[0] = INDIGO_SCREEN_HOME;
    app.history_count = 1;
    app.compose.mode = INDIGO_COMPOSE_POST;
    app.compose.thread_count = 1;
    snprintf(app.compose.thread_texts[0], sizeof app.compose.thread_texts[0], "already posted");
    snprintf(app.compose.text, sizeof app.compose.text, "not posted");
    app.compose.sending = true;

    indigo_app_publish_partial(&app, "Only 1 of 2 thread posts were published.");
    CHECK(app.compose.thread_count == 0);
    CHECK(app.compose.thread_texts[0][0] == '\0');
    CHECK(app.compose.text[0] == '\0');
    CHECK(!app.compose.sending);
    CHECK(app.screen == INDIGO_SCREEN_HOME);
    CHECK(strcmp(app.timeline.status, "Only 1 of 2 thread posts were published.") == 0);
    CHECK(app.timeline.status_is_error);
}

static void
test_chat_group(void)
{
    wf_agent_profile_view me = { (char *)"did:plc:me", (char *)"me.test",
                                 (char *)"Me", NULL, NULL, false };
    wf_agent_profile_view ann = { (char *)"did:plc:ann", (char *)"ann.test",
                                  (char *)"Ann", NULL, NULL, false };
    wf_agent_profile_view bob = { (char *)"did:plc:bob", (char *)"bob.test",
                                  NULL, NULL, NULL, false };
    wf_agent_profile_view important[2] = { me, ann };
    wf_agent_profile_view all[3] = { me, ann, bob };
    wf_chat_convo convo;
    wf_chat_convo_members members;
    indigo_chat_group group;

    memset(&convo, 0, sizeof convo);
    convo.id = (char *)"convo-group";
    convo.group_name = (char *)"Weekend crew";
    convo.members = important;
    convo.member_count = 2;
    convo.group_member_count = 3;
    convo.has_group_member_count = 1;
    convo.join_link_code = (char *)"join-code";
    convo.join_link_status = (char *)"enabled";
    convo.has_join_link = 1;

    memset(&group, 0, sizeof group);
    indigo_chat_group_from_convo(&group, &convo, "convo-group");
    CHECK(group.loaded);
    CHECK(strcmp(group.convo_id, "convo-group") == 0);
    CHECK(strcmp(group.name, "Weekend crew") == 0);
    CHECK(group.count == 2);
    CHECK(group.total == 3);
    CHECK(group.join_link_enabled);
    CHECK(strcmp(group.join_link_code, "join-code") == 0);
    CHECK(strcmp(group.join_link_url, "https://bsky.app/chat/join-code") == 0);

    memset(&members, 0, sizeof members);
    members.members = all;
    members.member_count = 3;
    indigo_chat_group_from_members(&group, &members);
    CHECK(group.count == 3);
    CHECK(strcmp(group.members[2].name, "bob.test") == 0);
    CHECK(indigo_chat_group_member_index(&group, "did:plc:bob") == 2);
    CHECK(indigo_chat_group_member_index(&group, "did:plc:none") == -1);

    CHECK(indigo_chat_group_move(&group, 9, 2));
    CHECK(group.selected == 2 && group.scroll == 1);
    CHECK(indigo_chat_group_select(&group, 0, 2));
    CHECK(group.selected == 0 && group.scroll == 0);

    CHECK(wf_chat_join_link_url("abc", group.join_link_url, sizeof group.join_link_url));
    CHECK(strcmp(group.join_link_url, "https://bsky.app/chat/abc") == 0);
    CHECK(!wf_chat_join_link_url("", group.join_link_url, sizeof group.join_link_url));
    CHECK(!wf_chat_join_link_url("abc", group.join_link_url, 4));
    indigo_chat_group_reset(&group);
    CHECK(!group.loaded && group.count == 0 && group.convo_id[0] == '\0');
}

static void
test_chat_group_flow(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_chat_group loaded;

    /* ZR on Messages starts a group: name first, then members. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_MESSAGES;
    in.zr = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_CHAT_GROUP_NAME);
    CHECK(app.group_edit == INDIGO_CHAT_GROUP_EDIT_CREATE_NAME);

    indigo_app_set_chat_group_name(&app, "Weekend crew");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_CHAT_GROUP_MEMBERS);
    CHECK(app.group_edit == INDIGO_CHAT_GROUP_EDIT_CREATE_MEMBERS);
    CHECK(strcmp(app.group_name, "Weekend crew") == 0);

    indigo_app_set_chat_group_members(&app, "@ann.test, did:plc:bob");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_GROUP_CREATE);
    CHECK(app.group_pending);

    indigo_app_chat_group_create_done(&app, "convo-group");
    CHECK(!app.group_pending);
    CHECK(app.screen == INDIGO_SCREEN_CHAT_THREAD);
    CHECK(app.chat_is_group);
    CHECK(strcmp(app.chat_thread.title, "Weekend crew") == 0);
    CHECK(strcmp(app.request_post_uri, "convo-group") == 0);
    CHECK(app.group_name[0] == '\0' && app.group_members[0] == '\0');

    /* ZR in the group opens its settings, which asks for the detail. */
    app.request = INDIGO_REQUEST_NONE;
    in = (indigo_input) {0};
    in.zr = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_CHAT_GROUP);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_GROUP_INFO);
    CHECK(strcmp(app.group.convo_id, "convo-group") == 0);

    memset(&loaded, 0, sizeof loaded);
    loaded.loaded = true;
    indigo_copy_utf8(loaded.convo_id, sizeof loaded.convo_id, "convo-group");
    indigo_copy_utf8(loaded.name, sizeof loaded.name, "Weekend crew");
    loaded.count = 2;
    loaded.total = 2;
    indigo_copy_utf8(loaded.members[0].did, sizeof loaded.members[0].did, "did:plc:me");
    indigo_copy_utf8(loaded.members[1].did, sizeof loaded.members[1].did, "did:plc:ann");
    indigo_copy_utf8(loaded.members[1].name, sizeof loaded.members[1].name, "Ann");
    indigo_app_group_loaded(&app, &loaded);
    CHECK(!app.group_pending);
    CHECK(app.group.selected == 0);

    /* A opens the rename keyboard; the new name submits the edit. */
    app.request = INDIGO_REQUEST_NONE;
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_CHAT_GROUP_NAME);
    CHECK(app.group_edit == INDIGO_CHAT_GROUP_EDIT_RENAME);
    CHECK(strcmp(app.group_name, "Weekend crew") == 0);
    indigo_app_set_chat_group_name(&app, "Weekend crew 2");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_GROUP_RENAME);
    indigo_app_chat_group_done(&app);
    CHECK(strcmp(app.group_status, "Group updated.") == 0);

    /* Y opens the add-members keyboard, X removes the selected member, and ZR
     * asks for the join link. */
    app.request = INDIGO_REQUEST_NONE;
    in = (indigo_input) {0};
    in.like = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_CHAT_GROUP_MEMBERS);
    CHECK(app.group_edit == INDIGO_CHAT_GROUP_EDIT_ADD);
    indigo_app_set_chat_group_members(&app, "did:plc:bob");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_GROUP_ADD);

    app.request = INDIGO_REQUEST_NONE;
    app.group_pending = false;
    in = (indigo_input) {0};
    in.repost = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_GROUP_REMOVE);

    app.request = INDIGO_REQUEST_NONE;
    app.group_pending = false;
    in = (indigo_input) {0};
    in.zr = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_JOIN_LINK);

    /* An empty member list is refused before a job is started. */
    indigo_app_set_chat_group_members(&app, "   ");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);
    CHECK(app.group_status_is_error);
}

static void
test_chat_thread_and_open(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_chat_thread page;
    indigo_chat_thread t;

    /* The list state: moving clamps, selecting keeps the row in its window, and
     * clearing keeps nothing of a previous page. */
    memset(&t, 0, sizeof t);
    t.count = 4;
    CHECK(indigo_chat_thread_move(&t, 9, 2));
    CHECK(t.selected == 3 && t.scroll == 2);
    CHECK(!indigo_chat_thread_move(&t, 1, 2));
    CHECK(indigo_chat_thread_select(&t, 0, 2) && t.scroll == 0);
    indigo_chat_thread_clear(&t);
    CHECK(t.count == 0 && t.selected == 0 && !t.loading);

    /* A loaded page keeps the screen's title and shows the newest message. */
    indigo_app_init(&app);
    snprintf(app.chat_thread.title, sizeof app.chat_thread.title, "%s", "Bob");
    memset(&page, 0, sizeof page);
    page.count = 3;
    indigo_copy_utf8(page.items[0].text, sizeof page.items[0].text, "Hello");
    indigo_copy_utf8(page.items[2].text, sizeof page.items[2].text, "See you");
    page.items[1].mine = true;
    indigo_app_chat_thread_loaded(&app, &page);
    CHECK(app.chat_thread.count == 3);
    CHECK(app.chat_thread.selected == 2);
    CHECK(strcmp(app.chat_thread.title, "Bob") == 0);
    CHECK(!app.chat_thread.loading);

    indigo_app_chat_thread_failed(&app, "Offline.");
    CHECK(app.chat_thread.status_is_error);
    CHECK(strcmp(app.chat_thread.status, "Offline.") == 0);

    /* Confirm on an inbox row opens the conversation, read-only, and asks for it. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_MESSAGES;
    app.messages.count = 1;
    indigo_copy_utf8(app.messages.items[0].id, sizeof app.messages.items[0].id, "convo-bob");
    indigo_copy_utf8(app.messages.items[0].name, sizeof app.messages.items[0].name, "Bob");
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_CHAT_THREAD);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_THREAD);
    CHECK(strcmp(app.request_post_uri, "convo-bob") == 0);
    CHECK(strcmp(app.chat_thread.title, "Bob") == 0);
    CHECK(app.chat_thread.loading);
}

static void
test_chat_start_and_decisions(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_chat_join_requests page;

    /* X on the inbox opens the target keyboard; a valid target starts a job. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_MESSAGES;
    in.repost = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_CHAT_TARGET);
    CHECK(f == INDIGO_FIELD_SERVICE); /* unused by this request */

    indigo_app_set_chat_target(&app, "  @bob.example ");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_START);
    CHECK(strcmp(app.chat_target, "bob.example") == 0);
    CHECK(app.chat_start_pending);
    CHECK(app.screen == INDIGO_SCREEN_MESSAGES);

    indigo_app_chat_start_done(&app, "convo-bob");
    CHECK(app.screen == INDIGO_SCREEN_CHAT_THREAD);
    CHECK(strcmp(app.request_post_uri, "convo-bob") == 0);
    CHECK(strcmp(app.chat_thread.title, "bob.example") == 0);
    CHECK(!app.chat_is_group);
    CHECK(app.chat_target[0] == '\0');

    /* An invalid target never starts a job and says what it wants. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_MESSAGES;
    indigo_app_set_chat_target(&app, "not a handle");
    CHECK(!app.chat_start_pending);
    CHECK(app.messages.status_is_error);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);

    /* A request is accepted into a loaded inbox and leaves the request list. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_CHAT_REQUESTS;
    app.requests.count = 2;
    app.requests.unread = 5;
    indigo_copy_utf8(app.requests.items[0].id, sizeof app.requests.items[0].id, "req-a");
    indigo_copy_utf8(app.requests.items[0].name, sizeof app.requests.items[0].name, "Ann");
    app.requests.items[0].unread = 3;
    indigo_copy_utf8(app.requests.items[1].id, sizeof app.requests.items[1].id, "req-b");
    indigo_copy_utf8(app.requests.items[1].name, sizeof app.requests.items[1].name, "Bob");
    app.requests.items[1].unread = 2;
    app.messages.count = 1;
    indigo_copy_utf8(app.messages.items[0].id, sizeof app.messages.items[0].id, "old");

    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_ACCEPT);
    CHECK(app.chat_decision_pending);
    CHECK(strcmp(app.chat_decision_id, "req-a") == 0);
    indigo_app_chat_request_done(&app, true);
    CHECK(!app.chat_decision_pending);
    CHECK(app.requests.count == 1);
    CHECK(strcmp(app.requests.items[0].id, "req-b") == 0);
    CHECK(app.requests_count == 1);
    CHECK(app.messages.count == 2);
    CHECK(strcmp(app.messages.items[0].id, "req-a") == 0);
    CHECK(strcmp(app.requests.status, "Request accepted.") == 0);

    /* X declines the highlighted request without touching the inbox. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_CHAT_REQUESTS;
    app.requests.count = 1;
    indigo_copy_utf8(app.requests.items[0].id, sizeof app.requests.items[0].id, "req-c");
    app.messages.count = 1;
    in = (indigo_input) {0};
    in.repost = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_DECLINE);
    indigo_app_chat_request_done(&app, false);
    CHECK(app.requests.count == 0);
    CHECK(app.messages.count == 1);
    CHECK(strcmp(app.requests.status, "Request declined.") == 0);

    /* X on a group conversation opens its pending join requests. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_CHAT_THREAD;
    app.chat_is_group = true;
    indigo_copy_utf8(app.request_post_uri, sizeof app.request_post_uri, "convo-g");
    in = (indigo_input) {0};
    in.repost = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_JOIN_REQUESTS);
    CHECK(app.screen == INDIGO_SCREEN_CHAT_JOIN_REQUESTS);
    CHECK(strcmp(app.join_requests.convo_id, "convo-g") == 0);

    memset(&page, 0, sizeof page);
    page.count = 2;
    indigo_copy_utf8(page.items[0].did, sizeof page.items[0].did, "did:plc:ann");
    indigo_copy_utf8(page.items[0].name, sizeof page.items[0].name, "Ann");
    indigo_copy_utf8(page.items[1].did, sizeof page.items[1].did, "did:plc:bob");
    indigo_copy_utf8(page.items[1].name, sizeof page.items[1].name, "Bob");
    indigo_app_join_requests_loaded(&app, &page);
    CHECK(app.join_requests.count == 2);

    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_JOIN_APPROVE);
    CHECK(strcmp(app.chat_decision_id, "did:plc:ann") == 0);
    indigo_app_chat_join_decision_done(&app, true);
    CHECK(app.join_requests.count == 1);
    CHECK(strcmp(app.join_requests.items[0].did, "did:plc:bob") == 0);
    CHECK(strcmp(app.join_requests.status, "Request approved.") == 0);

    in = (indigo_input) {0};
    in.repost = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_JOIN_REJECT);
    indigo_app_chat_join_decision_done(&app, false);
    CHECK(app.join_requests.count == 0);
    CHECK(strcmp(app.join_requests.status, "Request rejected.") == 0);
}

static void
test_chat_screens_use_both(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;

    /* Every direct message screen reads on the top display and offers the list
     * and its actions on the bottom one; neither is left blank. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_MESSAGES;
    app.messages.count = 1;
    indigo_copy_utf8(app.messages.items[0].name, sizeof app.messages.items[0].name, "Ann");
    indigo_copy_utf8(app.messages.items[0].preview, sizeof app.messages.items[0].preview,
                     "see you");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(top.width == INDIGO_TOP_WIDTH && bottom.width == INDIGO_BOTTOM_WIDTH);
    CHECK(text_commands(&top) >= 2);
    CHECK(text_commands(&bottom) >= 2);

    app.screen = INDIGO_SCREEN_CHAT_REQUESTS;
    app.requests.count = 1;
    indigo_copy_utf8(app.requests.items[0].name, sizeof app.requests.items[0].name, "Bob");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_commands(&top) >= 2);
    CHECK(text_commands(&bottom) >= 2);

    app.screen = INDIGO_SCREEN_CHAT_THREAD;
    app.chat_thread.count = 1;
    indigo_copy_utf8(app.chat_thread.items[0].text, sizeof app.chat_thread.items[0].text,
                     "hello");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_commands(&top) >= 2);
    CHECK(text_commands(&bottom) >= 2);

    app.screen = INDIGO_SCREEN_CHAT_JOIN_REQUESTS;
    app.join_requests.count = 1;
    indigo_copy_utf8(app.join_requests.items[0].name,
                     sizeof app.join_requests.items[0].name, "Rhiannon");
    indigo_copy_utf8(app.join_requests.items[0].handle,
                     sizeof app.join_requests.items[0].handle, "@rhi.example.social");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_commands(&top) >= 2);
    CHECK(text_commands(&bottom) >= 2);

    app.screen = INDIGO_SCREEN_CHAT_GROUP;
    app.group.loaded = true;
    indigo_copy_utf8(app.group.name, sizeof app.group.name, "Weekend crew");
    app.group.count = 1;
    app.group.total = 1;
    indigo_copy_utf8(app.group.members[0].name, sizeof app.group.members[0].name, "Ann");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_commands(&top) >= 2);
    CHECK(text_commands(&bottom) >= 2);
}

static unsigned
display_content(const indigo_canvas *c)
{
    unsigned n = 0;

    for (unsigned i = 0; i < c->count; i++) {
        if (c->cmds[i].kind != INDIGO_CMD_RECT) {
            n++;
        }
    }
    return n;
}

static void
test_every_screen_uses_both_displays(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;

    /* The contract in AGENTS.md section 6: every screen has content on both
     * displays, and the image viewer's top display is a picture rather than
     * text. Build each screen from the state the layout expects. */
    indigo_app_init(&app);
    indigo_copy_utf8(app.image.url, sizeof app.image.url,
                     "https://cdn.example/img.jpg");
    app.image.aspect_w = 4;
    app.image.aspect_h = 3;
    indigo_copy_utf8(app.menu.title, sizeof app.menu.title, "Post");

    for (int screen = INDIGO_SCREEN_SIGNIN; screen < INDIGO_SCREEN_COUNT; screen++) {
        app.screen = (indigo_screen) screen;
        indigo_layout_build(&app, &in, &top, &bottom);
        CHECK(top.width == INDIGO_TOP_WIDTH && top.height == INDIGO_TOP_HEIGHT);
        CHECK(bottom.width == INDIGO_BOTTOM_WIDTH && bottom.height == INDIGO_BOTTOM_HEIGHT);
        CHECK(display_content(&top) >= 2 ||
              (app.screen == INDIGO_SCREEN_IMAGE && top.image_count > 0));
        CHECK(display_content(&bottom) >= 2);
    }
}

static void
test_chat_reply(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;

    /* A reply must hold something other than spaces, and fit the buffer. */
    CHECK(!indigo_chat_reply_valid(NULL));
    CHECK(!indigo_chat_reply_valid(""));
    CHECK(!indigo_chat_reply_valid(" \t\n "));
    CHECK(indigo_chat_reply_valid(" on my way "));

    /* A is the keyboard; Y sends a reply that is there and nothing else in flight. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_CHAT_THREAD;
    snprintf(app.request_post_uri, sizeof app.request_post_uri, "%s", "convo-bob");
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_REPLY);

    in = (indigo_input) {0};
    in.like = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_NONE);
    CHECK(!app.chat_thread.sending);

    snprintf(app.chat_thread.reply, sizeof app.chat_thread.reply, "%s", "on my way");
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_SEND);
    CHECK(app.chat_thread.sending);

    /* A failed send keeps the reply and says why. */
    indigo_app_chat_send_failed(&app, "Offline.");
    CHECK(!app.chat_thread.sending);
    CHECK(strcmp(app.chat_thread.reply, "on my way") == 0);
    CHECK(app.chat_thread.status_is_error);
    CHECK(strcmp(app.chat_thread.status, "Offline.") == 0);

    /* A sent reply clears the draft and asks for the thread again. */
    app.chat_thread.sending = true;
    indigo_app_chat_send_done(&app);
    CHECK(!app.chat_thread.sending);
    CHECK(app.chat_thread.reply[0] == '\0');
    CHECK(!app.chat_thread.status_is_error);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_THREAD);
    CHECK(app.chat_thread.loading);
}

static void
test_messages_list(void)
{
    indigo_chat_inbox m;

    memset(&m, 0, sizeof m);
    m.count = 3;
    CHECK(indigo_chat_inbox_move(&m, 1, 2));
    CHECK(m.selected == 1);
    CHECK(indigo_chat_inbox_move(&m, 5, 2));
    CHECK(m.selected == 2);
    CHECK(m.scroll == 1);
    CHECK(!indigo_chat_inbox_move(&m, 1, 2));
    CHECK(indigo_chat_inbox_select(&m, 0, 2));
    CHECK(m.scroll == 0);
    CHECK(!indigo_chat_inbox_select(&m, 9, 2));

    /* Clearing takes the rows and the list state, so a new page starts at the top. */
    m.loading = true;
    snprintf(m.status, sizeof m.status, "%s", "old");
    m.cursor[0] = 'x';
    indigo_chat_inbox_clear(&m);
    CHECK(m.count == 0 && m.selected == 0 && m.scroll == 0);
    CHECK(!m.loading && m.status[0] == '\0' && m.cursor[0] == '\0');
}

static void
test_messages_loaded_and_failed(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_chat_inbox page;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    /* The menu starts on New post; Messages is the third row. */
    in = (indigo_input) {0};
    in.down = true;
    indigo_app_update(&app, &in);
    in = (indigo_input) {0};
    in.down = true;
    indigo_app_update(&app, &in);
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MESSAGES);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_CHAT_INBOX);
    CHECK(app.messages.loading);

    memset(&page, 0, sizeof page);
    page.count = 1;
    page.unread = 2;
    page.has_more = true;
    snprintf(page.items[0].name, sizeof page.items[0].name, "%s", "Ann");
    snprintf(page.items[0].preview, sizeof page.items[0].preview, "%s", "see you");
    page.items[0].unread = 2;
    snprintf(page.cursor, sizeof page.cursor, "%s", "next");
    indigo_app_messages_loaded(&app, &page);
    CHECK(app.messages.count == 1);
    CHECK(app.messages.unread == 2);
    CHECK(!app.messages.loading);
    CHECK(app.messages.has_more);
    CHECK(strcmp(app.messages.cursor, "next") == 0);
    CHECK(strcmp(app.messages.items[0].name, "Ann") == 0);

    /* A failed refresh keeps the rows already on screen and says why. */
    indigo_app_messages_failed(&app, "Network is down.");
    CHECK(app.messages.count == 1);
    CHECK(!app.messages.loading);
    CHECK(app.messages.status_is_error);
    CHECK(strcmp(app.messages.status, "Network is down.") == 0);

    /* An empty page says so instead of showing a blank list. */
    memset(&page, 0, sizeof page);
    indigo_app_messages_loaded(&app, &page);
    CHECK(app.messages.count == 0);
    CHECK(strcmp(app.messages.status, "No messages yet.") == 0);
}

static void
test_notifications(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_notification items[3] = {0};
    indigo_notification more[1] = {0};
    static indigo_notification many[INDIGO_NOTIFICATION_MAX];

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    in = (indigo_input) {0};
    in.down = true;
    indigo_app_update(&app, &in);
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_NOTIFICATIONS);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NOTIFICATIONS);

    items[0].kind = INDIGO_NOTE_FOLLOW;
    indigo_copy_utf8(items[0].handle, sizeof items[0].handle, "rhi.example.social");
    items[1].kind = INDIGO_NOTE_REPLY;
    indigo_copy_utf8(items[1].target_uri, sizeof items[1].target_uri, "at://a/app.bsky.feed.post/9");
    items[2].kind = INDIGO_NOTE_MENTION;
    indigo_copy_utf8(items[2].target_uri, sizeof items[2].target_uri,
                     "at://a/app.bsky.feed.post/10");
    indigo_app_notifications_loaded(&app, items, 3, "next-page");
    CHECK(app.notifications.count == 3);
    CHECK(strcmp(app.notifications.cursor, "next-page") == 0);
    CHECK(app.notifications.has_more);

    /* Paging is deliberate: moving onto a middle row asks for nothing. */
    in = (indigo_input) {0};
    in.down = true;
    indigo_app_update(&app, &in);
    CHECK(app.notifications.selected == 1);
    CHECK(app.request == INDIGO_REQUEST_NONE);

    /* Reaching the last row asks for the page the cursor names. */
    indigo_app_update(&app, &in);
    CHECK(app.notifications.selected == 2);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NOTIFICATIONS_MORE);

    /* The page lands appended, and a page with no cursor ends the paging. */
    more[0].kind = INDIGO_NOTE_LIKE;
    indigo_copy_utf8(more[0].handle, sizeof more[0].handle, "later.example");
    indigo_app_notifications_loaded(&app, more, 1, NULL);
    CHECK(app.notifications.count == 4);
    CHECK(strcmp(app.notifications.items[3].handle, "later.example") == 0);
    CHECK(!app.notifications.has_more);
    CHECK(!indigo_notifications_wants_page(&app.notifications));

    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_THREAD);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_THREAD);

    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_NOTIFICATIONS);

    /* A refresh replaces the list and resets the cursor rather than appending
     * the new first page under the old rows. */
    indigo_notifications_begin_fetch(&app.notifications, true);
    CHECK(app.notifications.loading);
    CHECK(app.notifications.count == 0);
    indigo_app_notifications_loaded(&app, more, 1, "another");
    CHECK(app.notifications.count == 1);
    CHECK(app.notifications.selected == 0);
    CHECK(app.notifications.scroll == 0);
    CHECK(strcmp(app.notifications.cursor, "another") == 0);
    CHECK(app.notifications.has_more);

    /* A failed page leaves what is already readable on screen. */
    indigo_app_notifications_failed(&app, "Network is down.");
    CHECK(!app.notifications.loading);
    CHECK(app.notifications.status_is_error);
    CHECK(app.notifications.count == 1);
    CHECK(!app.notifications.has_more);
    CHECK(strcmp(app.notifications.status, "Network is down.") == 0);
    CHECK(!indigo_notifications_wants_page(&app.notifications));

    /* An empty first page says so instead of showing a blank list. */
    indigo_notifications_begin_fetch(&app.notifications, true);
    indigo_app_notifications_loaded(&app, NULL, 0, NULL);
    CHECK(app.notifications.count == 0);
    CHECK(!app.notifications.has_more);
    CHECK(strcmp(app.notifications.status, "No notifications yet.") == 0);

    /* The window is 30 rows: a full list takes no more, and a cursor that would
     * ask for rows with nowhere to go is not kept. */
    indigo_notifications_begin_fetch(&app.notifications, true);
    for (unsigned i = 0; i < INDIGO_NOTIFICATION_MAX; i++) {
        memset(&many[i], 0, sizeof many[i]);
        many[i].kind = INDIGO_NOTE_LIKE;
    }
    indigo_app_notifications_loaded(&app, many, INDIGO_NOTIFICATION_MAX, "more");
    CHECK(app.notifications.count == INDIGO_NOTIFICATION_MAX);
    CHECK(!app.notifications.has_more);
    CHECK(!indigo_notifications_wants_page(&app.notifications));

    /* A page that arrives with two rows of room adds two and stops. */
    indigo_notifications_begin_fetch(&app.notifications, true);
    indigo_app_notifications_loaded(&app, many, INDIGO_NOTIFICATION_MAX - 2, "more");
    CHECK(app.notifications.count == INDIGO_NOTIFICATION_MAX - 2);
    CHECK(app.notifications.has_more);
    indigo_notifications_begin_fetch(&app.notifications, false);
    indigo_app_notifications_loaded(&app, many, 5, "still");
    CHECK(app.notifications.count == INDIGO_NOTIFICATION_MAX);
    CHECK(!app.notifications.has_more);
}

static void
test_normalise_service(void)
{
    char out[INDIGO_SERVICE_MAX];

    CHECK(indigo_normalise_service("https://bsky.social", out, sizeof out) == INDIGO_INPUT_OK);
    CHECK(strcmp(out, "https://bsky.social") == 0);
    CHECK(indigo_normalise_service("  bsky.social/  ", out, sizeof out) == INDIGO_INPUT_OK);
    CHECK(strcmp(out, "https://bsky.social") == 0);
    CHECK(indigo_normalise_service("pds.example.org", out, sizeof out) == INDIGO_INPUT_OK);
    CHECK(strcmp(out, "https://pds.example.org") == 0);
    CHECK(indigo_normalise_service("https://pds.example.org:8443//", out, sizeof out) == INDIGO_INPUT_OK);
    CHECK(strcmp(out, "https://pds.example.org:8443") == 0);

    /* Plain http is only for loopback, so credentials never go out in clear. */
    CHECK(indigo_normalise_service("http://pds.example.org", out, sizeof out) == INDIGO_INPUT_BAD_SCHEME);
    CHECK(indigo_normalise_service("http://localhost:2583", out, sizeof out) == INDIGO_INPUT_OK);
    CHECK(strcmp(out, "http://localhost:2583") == 0);
    CHECK(indigo_normalise_service("http://localhost.evil.example", out, sizeof out) == INDIGO_INPUT_BAD_SCHEME);
    CHECK(indigo_normalise_service("ftp://x.example", out, sizeof out) == INDIGO_INPUT_BAD_SCHEME);

    CHECK(indigo_normalise_service("", out, sizeof out) == INDIGO_INPUT_EMPTY);
    CHECK(indigo_normalise_service("   ", out, sizeof out) == INDIGO_INPUT_EMPTY);
    CHECK(indigo_normalise_service("https://", out, sizeof out) == INDIGO_INPUT_EMPTY);
    CHECK(indigo_normalise_service("a b.example", out, sizeof out) == INDIGO_INPUT_BAD_CHARS);
    CHECK(indigo_normalise_service("https://bsky.social", out, 8) == INDIGO_INPUT_TOO_LONG);
}

static void
test_normalise_handle(void)
{
    char out[INDIGO_HANDLE_MAX];

    CHECK(indigo_normalise_handle("@ewancroft.uk", out, sizeof out) == INDIGO_INPUT_OK);
    CHECK(strcmp(out, "ewancroft.uk") == 0);
    CHECK(indigo_normalise_handle(" me@ewancroft.uk \n", out, sizeof out) == INDIGO_INPUT_OK);
    CHECK(strcmp(out, "me@ewancroft.uk") == 0);
    CHECK(indigo_normalise_handle("@", out, sizeof out) == INDIGO_INPUT_EMPTY);
    CHECK(indigo_normalise_handle("two words", out, sizeof out) == INDIGO_INPUT_BAD_CHARS);
    CHECK(indigo_normalise_handle("did:plc:abc", out, 4) == INDIGO_INPUT_TOO_LONG);
}

static void
test_signin_fields(void)
{
    indigo_signin s;
    char shown[64];

    indigo_signin_init(&s);
    CHECK(strcmp(s.service, INDIGO_DEFAULT_SERVICE) == 0);
    CHECK(!indigo_signin_ready(&s));

    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_HANDLE, "@ewancroft.uk") == INDIGO_INPUT_OK);
    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_PASSWORD, "abcd-efgh-ijkl-mnop\n") == INDIGO_INPUT_OK);
    CHECK(strcmp(s.password, "abcd-efgh-ijkl-mnop") == 0);
    CHECK(indigo_signin_ready(&s));
    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_PASSWORD, "") == INDIGO_INPUT_EMPTY);
    CHECK(strcmp(s.password, "abcd-efgh-ijkl-mnop") == 0);

    /* A password sign-in is ready from the handle alone: the PDS is
     * discovered, so no Service is needed. An empty handle never is. */
    indigo_signin_init(&s);
    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_HANDLE, "ewancroft.uk") == INDIGO_INPUT_OK);
    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_PASSWORD, "abcd-efgh-ijkl-mnop") == INDIGO_INPUT_OK);
    s.service[0] = '\0';
    CHECK(indigo_signin_ready(&s));
    s.handle[0] = '\0';
    CHECK(!indigo_signin_ready(&s));
    indigo_signin_init(&s);
    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_HANDLE, "ewancroft.uk") == INDIGO_INPUT_OK);
    CHECK(indigo_signin_ready(&s));
    /* Without a password the browser (OAuth node) sign-in needs a Service. */
    s.service[0] = '\0';
    CHECK(!indigo_signin_ready(&s));
    indigo_signin_init(&s);
    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_PASSWORD, "abcd-efgh-ijkl-mnop") == INDIGO_INPUT_OK);
    CHECK(!indigo_signin_ready(&s));

    indigo_signin_init(&s);
    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_HANDLE, "@ewancroft.uk") == INDIGO_INPUT_OK);
    CHECK(indigo_signin_set_field(&s, INDIGO_FIELD_PASSWORD, "abcd-efgh-ijkl-mnop\n") == INDIGO_INPUT_OK);

    /* The password is never shown, only its length. */
    indigo_signin_display(&s, INDIGO_FIELD_PASSWORD, shown, sizeof shown);
    CHECK(strlen(shown) == strlen("abcd-efgh-ijkl-mnop"));
    CHECK(strspn(shown, "*") == strlen(shown));
    indigo_signin_display(&s, INDIGO_FIELD_HANDLE, shown, sizeof shown);
    CHECK(strcmp(shown, "ewancroft.uk") == 0);
}

static void
test_signin_flow(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_rect r;

    indigo_app_init(&app);
    CHECK(app.screen == INDIGO_SCREEN_SIGNIN);

    /* Tapping a field asks the platform for text entry. */
    r = indigo_layout_button_rect(INDIGO_ACTION_FIELD_HANDLE);
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_FIELD);
    CHECK(f == INDIGO_FIELD_HANDLE);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);

    CHECK(!indigo_app_set_field(&app, INDIGO_FIELD_SERVICE, "http://pds.example.org"));
    CHECK(app.signin.status_is_error);
    CHECK(strcmp(app.signin.service, INDIGO_DEFAULT_SERVICE) == 0);
    CHECK(indigo_app_set_field(&app, INDIGO_FIELD_SERVICE, "pds.example.org"));
    CHECK(!app.signin.status_is_error && app.signin.status[0] == '\0');
    CHECK(strcmp(app.signin.service, "https://pds.example.org") == 0);
    indigo_signin_set_field(&app.signin, INDIGO_FIELD_SERVICE, INDIGO_DEFAULT_SERVICE);

    /* Signing in with an empty form is refused with a message, not sent. */
    r = indigo_layout_button_rect(INDIGO_ACTION_SIGN_IN);
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);
    CHECK(app.signin.status_is_error && app.signin.status[0]);

    indigo_signin_set_field(&app.signin, INDIGO_FIELD_HANDLE, "ewancroft.uk");
    indigo_signin_set_field(&app.signin, INDIGO_FIELD_PASSWORD, "aaaa-bbbb-cccc-dddd");
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_SIGN_IN);

    /* While busy, further taps are ignored. */
    indigo_app_begin_sign_in(&app, "Signing in...");
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);

    /* A failure returns to the form and keeps the handle but explains why. */
    indigo_app_sign_in_failed(&app, "Wrong handle or app password.");
    CHECK(app.screen == INDIGO_SCREEN_SIGNIN);
    CHECK(app.signin.phase == INDIGO_PHASE_IDLE);
    CHECK(app.signin.status_is_error);
    CHECK(strcmp(app.signin.handle, "ewancroft.uk") == 0);

    /* Success wipes the password from memory and moves to Home. */
    indigo_app_sign_in_succeeded(&app, "ewancroft.uk");
    CHECK(app.screen == INDIGO_SCREEN_HOME);
    CHECK(app.signin.password[0] == '\0');
    CHECK(strcmp(app.signin.account, "ewancroft.uk") == 0);

    /* Open the More menu the way the person does: with nothing selected it
     * holds only the app actions, and Sign out is the sixth (Find people and
     * Find posts sit between Notifications and My profile). */
    in = (indigo_input) {0};
    r = indigo_layout_button_rect(INDIGO_ACTION_MENU);
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.count == 19);
    CHECK(app.menu.items[2].kind == INDIGO_MENU_MESSAGES);
    CHECK(app.menu.items[4].kind == INDIGO_MENU_FIND_POSTS);
    CHECK(app.menu.items[5].kind == INDIGO_MENU_LISTS);
    CHECK(app.menu.items[6].kind == INDIGO_MENU_FEEDS);
    CHECK(app.menu.items[7].kind == INDIGO_MENU_BOOKMARKS);
    CHECK(app.menu.items[8].kind == INDIGO_MENU_MUTED);
    CHECK(app.menu.items[9].kind == INDIGO_MENU_BLOCKED);
    CHECK(app.menu.items[10].kind == INDIGO_MENU_QUEUE);
    CHECK(app.menu.items[11].kind == INDIGO_MENU_DRAFTS);
    CHECK(app.menu.items[13].kind == INDIGO_MENU_SETTINGS);
    CHECK(app.menu.items[15].kind == INDIGO_MENU_CREDITS);
    CHECK(app.menu.items[16].kind == INDIGO_MENU_UPDATE);
    CHECK(app.menu.items[17].kind == INDIGO_MENU_SIGN_OUT);
    CHECK(strcmp(app.menu.items[12].label, "My profile") == 0);

    /* Sign out is the eighteenth item, so it sits below the window until the
     * selection is moved onto it. */
    for (unsigned i = 0; i < 17; i++) {
        in = (indigo_input) {0};
        in.down = true;
        indigo_app_update(&app, &in);
    }
    in = (indigo_input) {0};
    r = indigo_layout_button_rect(INDIGO_ACTION_MENU4);
    in.touch_released = true;
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_SIGN_OUT);
    indigo_app_signed_out(&app, "Signed out.");
    CHECK(app.screen == INDIGO_SCREEN_SIGNIN);
    CHECK(app.signin.account[0] == '\0');
}

static void
test_signin_targets_spaced(void)
{
    static const indigo_action a[] = {INDIGO_ACTION_FIELD_SERVICE, INDIGO_ACTION_FIELD_HANDLE,
                                      INDIGO_ACTION_FIELD_PASSWORD, INDIGO_ACTION_SIGN_IN};

    for (unsigned i = 0; i < 4; i++) {
        indigo_rect r = indigo_layout_button_rect(a[i]);

        CHECK(r.x >= 0 && r.x + r.w <= INDIGO_BOTTOM_WIDTH);
        CHECK(r.y + r.h <= INDIGO_BOTTOM_HEIGHT);
        CHECK(r.h >= 36.0f);
        if (i > 0) {
            indigo_rect p = indigo_layout_button_rect(a[i - 1]);

            CHECK(r.y - (p.y + p.h) >= 8.0f);
        }
    }
}

static void
fill_session(indigo_saved_session *s)
{
    memset(s, 0, sizeof *s);
    strcpy(s->service, "https://pds.example.org");
    strcpy(s->session, "{\"accessJwt\":\"aaa\",\"refreshJwt\":\"ddd\"}");
}

static void
test_session_codec(void)
{
    static indigo_saved_session in, out;
    static char buf[INDIGO_SESSION_FILE_MAX];
    size_t len = 0;

    fill_session(&in);
    CHECK(indigo_session_encode(&in, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
    CHECK(indigo_session_decode(buf, len, &out) == INDIGO_CODEC_OK);
    CHECK(strcmp(out.service, in.service) == 0);
    CHECK(strcmp(out.session, in.session) == 0);

    /* Every truncation of a valid file is rejected, never half-loaded. */
    for (size_t cut = 0; cut < len; cut++) {
        indigo_codec_status st = indigo_session_decode(buf, cut, &out);

        CHECK(st != INDIGO_CODEC_OK);
        CHECK(out.session[0] == '\0');
    }

    CHECK(indigo_session_decode("", 0, &out) == INDIGO_CODEC_EMPTY);
    CHECK(indigo_session_decode("garbage\n", 8, &out) == INDIGO_CODEC_CORRUPT);
    CHECK(indigo_session_decode("indigo-session 9\nend\n", 21, &out) == INDIGO_CODEC_BAD_VERSION);
    {
        const char *noend = "indigo-session 1\nservice=x\nsession=z\n";
        const char *ok = "indigo-session 1\nfuture=1\nservice=x\nsession=z\nend\n";

        CHECK(indigo_session_decode(noend, strlen(noend), &out) == INDIGO_CODEC_CORRUPT);
        CHECK(indigo_session_decode(ok, strlen(ok), &out) == INDIGO_CODEC_OK);
    }

    /* Values that could forge extra lines are refused on the way in. */
    strcpy(in.session, "a\nrefresh=evil");
    CHECK(indigo_session_encode(&in, buf, sizeof buf, &len) == INDIGO_CODEC_CORRUPT);
    fill_session(&in);
    in.session[0] = '\0';
    CHECK(indigo_session_encode(&in, buf, sizeof buf, &len) == INDIGO_CODEC_INCOMPLETE);
    fill_session(&in);
    CHECK(indigo_session_encode(&in, buf, 20, &len) == INDIGO_CODEC_TOO_BIG);

    indigo_session_wipe(&out);
    CHECK(out.service[0] == '\0' && out.session[0] == '\0');
}

static const indigo_cmd *
find_qr(const indigo_canvas *c)
{
    for (size_t i = 0; i < c->count; i++) {
        if (c->cmds[i].kind == INDIGO_CMD_QR) {
            return &c->cmds[i];
        }
    }
    return NULL;
}

static void
test_pairing_qr(void)
{
    static indigo_app app;
    static indigo_canvas top, bottom;
    indigo_input input = {0};
    char url[300];

    indigo_app_init(&app);
    indigo_app_set_pairing(&app, "https://node.example.org/pair/ABCD-1234", "ABCD-1234");
    CHECK(app.signin.qr_size > 0);
    indigo_layout_build(&app, &input, &top, &bottom);
    const indigo_cmd *qr = find_qr(&top);
    CHECK(qr != NULL && !top.overflow);
    /* At least three pixels a module, quiet zone included, on a 240px screen. */
    CHECK(qr && qr->w >= 3.0f);
    CHECK(qr && (app.signin.qr_size + 8) * (int) qr->w <= INDIGO_TOP_HEIGHT);
    CHECK(!bottom.overflow);

    /* The longest address a code holds is 271 bytes; past that it is typed. */
    memset(url, 'a', sizeof url);
    memcpy(url, "https://", 8);
    url[271] = '\0';
    indigo_app_set_pairing(&app, url, "CODE");
    CHECK(app.signin.qr_size == WF_QR_MAX_SIZE);
    url[271] = 'a';
    url[272] = '\0';
    indigo_app_set_pairing(&app, url, "CODE");
    CHECK(app.signin.qr_size == 0);
    indigo_layout_build(&app, &input, &top, &bottom);
    CHECK(find_qr(&top) == NULL && !bottom.overflow);

    indigo_app_set_pairing(&app, "", "");
    CHECK(app.signin.qr_size == 0 && app.signin.pair_url[0] == '\0');
}

/* The proposed hosted client metadata: what Indigo will ask to be allowed. */
static void
test_oauth_client_metadata(void)
{
    static char json[8192];
    FILE *f = fopen("meta/oauth/client-metadata.json", "rb");
    size_t n;

    CHECK(f != NULL);
    if (!f) {
        return;
    }
    n = fread(json, 1, sizeof json - 1, f);
    fclose(f);
    CHECK(n > 0 && n < sizeof json - 1);
    json[n] = '\0';
    CHECK(strstr(json, "\"scope\": \"atproto ") != NULL);
    CHECK(strstr(json, "blob:image/*") != NULL);
    /* The paths the shared relay contract names (docs/OAUTH.md). */
    CHECK(strstr(json, "https://croft.click/oauth/indigo/client-metadata.json") != NULL);
    CHECK(strstr(json, "https://croft.click/oauth/indigo/callback") != NULL);
    CHECK(strstr(json, "transition:") == NULL);
    CHECK(strstr(json, "\"token_endpoint_auth_method\": \"none\"") != NULL);
    CHECK(strstr(json, "\"dpop_bound_access_tokens\": true") != NULL);
}

static void
test_session_store(void)
{
    static indigo_saved_session in, out;
    char dir[64], path[256], bad[300], cmd[300];

    snprintf(dir, sizeof dir, "build-host/store-test");
    snprintf(cmd, sizeof cmd, "rm -rf %s && mkdir -p %s", dir, dir);
    CHECK(system(cmd) == 0);
    snprintf(path, sizeof path, "%s/session", dir);
    snprintf(bad, sizeof bad, "%s.bad", path);

    CHECK(indigo_session_store_load(path, &out) == INDIGO_STORE_MISSING);

    fill_session(&in);
    CHECK(indigo_session_store_save(path, &in) == INDIGO_STORE_OK);
    CHECK(indigo_session_store_save(path, &in) == INDIGO_STORE_OK); /* overwrite */
    CHECK(indigo_session_store_load(path, &out) == INDIGO_STORE_OK);
    CHECK(strcmp(out.session, in.session) == 0);

    CHECK(indigo_session_store_clear(path) == INDIGO_STORE_OK);
    CHECK(indigo_session_store_load(path, &out) == INDIGO_STORE_MISSING);
    CHECK(indigo_session_store_clear(path) == INDIGO_STORE_OK); /* idempotent */

    /* A power cut between removing the old file and renaming the new one
     * leaves only the temporary, which the next load puts back. */
    {
        char part[300], aside[300];
        FILE *side;

        snprintf(part, sizeof part, "%s.tmp", path);
        snprintf(aside, sizeof aside, "%s.bad", path);
        CHECK(indigo_session_store_save(path, &in) == INDIGO_STORE_OK);
        CHECK(rename(path, part) == 0);
        CHECK(indigo_session_store_load(path, &out) == INDIGO_STORE_OK);
        CHECK(strcmp(out.session, in.session) == 0);

        /* A stale temporary never overrides a whole file. */
        side = fopen(part, "wb");
        CHECK(side != NULL);
        if (side) {
            fputs("half", side);
            fclose(side);
        }
        CHECK(indigo_session_store_load(path, &out) == INDIGO_STORE_OK);

        /* Sign-out leaves no copy of the tokens behind. */
        side = fopen(aside, "wb");
        CHECK(side != NULL);
        if (side) {
            fputs("old token", side);
            fclose(side);
        }
        CHECK(indigo_session_store_clear(path) == INDIGO_STORE_OK);
        CHECK((side = fopen(part, "rb")) == NULL);
        CHECK((side = fopen(aside, "rb")) == NULL);
        CHECK(indigo_session_store_load(path, &out) == INDIGO_STORE_MISSING);
    }

    /* A corrupt file is recoverable and kept aside rather than destroyed. */
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f) {
        fputs("not a session file", f);
        fclose(f);
    }
    CHECK(indigo_session_store_load(path, &out) == INDIGO_STORE_UNREADABLE);
    CHECK(indigo_session_store_load(path, &out) == INDIGO_STORE_MISSING);
    f = fopen(bad, "rb");
    CHECK(f != NULL);
    if (f) {
        fclose(f);
    }

    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    CHECK(system(cmd) == 0);
}

static void
test_settings_defaults_and_clamp(void)
{
    indigo_settings s;

    indigo_settings_defaults(&s);
    CHECK(s.theme == INDIGO_THEME_DARK);
    CHECK(s.text_scale == INDIGO_TEXT_SCALE_NORMAL);
    CHECK(!s.reduce_motion);
    CHECK(!s.high_contrast);
    CHECK(!s.large_targets);
    CHECK(s.diagnostics); /* on unless asked otherwise, as it was before */
    CHECK(s.default_feed[0] == '\0');

    /* Nothing out of range may survive clamp, whoever filled the struct. */
    s.theme = (indigo_theme) 99;
    s.text_scale = (indigo_text_scale) 101;
    memset(s.default_feed, 'a', sizeof s.default_feed);
    indigo_settings_clamp(&s);
    CHECK(s.theme == INDIGO_THEME_DARK);
    CHECK(s.text_scale == INDIGO_TEXT_SCALE_NORMAL);
    CHECK(s.default_feed[INDIGO_SETTINGS_FEED_MAX - 1] == '\0');

    /* AUTO is a legacy file value, not a state the UI can show. */
    s.theme = INDIGO_THEME_AUTO;
    indigo_settings_clamp(&s);
    CHECK(s.theme == INDIGO_THEME_DARK);
}

static void
test_settings_codec(void)
{
    static indigo_settings in, out;
    static char buf[INDIGO_SETTINGS_FILE_MAX];
    size_t len = 0;

    indigo_settings_defaults(&in);
    /* Alt text is off by default: a reader looking at a photograph does not
     * also want its description. */
    CHECK(!in.alt_text);
    in.theme = INDIGO_THEME_DARK;
    in.text_scale = INDIGO_TEXT_SCALE_LARGE;
    in.reduce_motion = true;
    in.high_contrast = true;
    in.large_targets = true;
    in.alt_text = true;
    in.diagnostics = true;
    snprintf(in.default_feed, sizeof in.default_feed,
             "at://did:plc:abc123/app.bsky.feed.generator/daily");

    CHECK(indigo_settings_encode(&in, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
    CHECK(indigo_settings_decode(buf, len, &out) == INDIGO_CODEC_OK);
    CHECK(out.theme == in.theme);
    CHECK(out.text_scale == in.text_scale);
    CHECK(out.reduce_motion == in.reduce_motion);
    CHECK(out.high_contrast == in.high_contrast);
    CHECK(out.large_targets == in.large_targets);
    CHECK(out.alt_text == in.alt_text);
    CHECK(out.diagnostics == in.diagnostics);
    CHECK(strcmp(out.default_feed, in.default_feed) == 0);

    /* Every truncation of a valid file is rejected, never half-loaded, and
     * still leaves out usable at its defaults. */
    for (size_t cut = 0; cut < len; cut++) {
        indigo_codec_status st = indigo_settings_decode(buf, cut, &out);

        CHECK(st != INDIGO_CODEC_OK);
        CHECK(out.default_feed[INDIGO_SETTINGS_FEED_MAX - 1] == '\0');
        CHECK(out.text_scale == INDIGO_TEXT_SCALE_NORMAL);
    }

    CHECK(indigo_settings_decode("", 0, &out) == INDIGO_CODEC_EMPTY);
    CHECK(indigo_settings_decode("garbage\n", 8, &out) == INDIGO_CODEC_CORRUPT);

    /* Unknown keys are skipped so a file from a newer Indigo still loads. */
    {
        const char *noend = "indigo-settings 1\ntheme=1\n";
        const char *ok = "indigo-settings 1\nfuture=1\ntheme=1\nend\n";

        CHECK(indigo_settings_decode(noend, strlen(noend), &out) ==
              INDIGO_CODEC_CORRUPT);
        CHECK(indigo_settings_decode(ok, strlen(ok), &out) == INDIGO_CODEC_OK);
        CHECK(out.theme == INDIGO_THEME_LIGHT);
    }

    /* Keys the file omits take their defaults rather than failing the file. */
    {
        const char *partial = "indigo-settings 1\nlarge_targets=1\nalt_text=1\nend\n";

        CHECK(indigo_settings_decode(partial, strlen(partial), &out) ==
              INDIGO_CODEC_OK);
        CHECK(out.large_targets);
        CHECK(out.alt_text);
        CHECK(out.theme == INDIGO_THEME_DARK);
        CHECK(out.text_scale == INDIGO_TEXT_SCALE_NORMAL);
        CHECK(out.default_feed[0] == '\0');
    }

    /* One unusable value must not cost the user the rest of the file. */
    {
        const char *mixed = "indigo-settings 1\ntheme=9\ntext_scale=101\n"
                            "high_contrast=yes\nlarge_targets=1\nalt_text=2\nend\n";

        CHECK(indigo_settings_decode(mixed, strlen(mixed), &out) ==
              INDIGO_CODEC_OK);
        CHECK(out.theme == INDIGO_THEME_DARK);              /* out of range */
        CHECK(out.text_scale == INDIGO_TEXT_SCALE_NORMAL);  /* in range, but
                                                             * not a scale */
        CHECK(!out.high_contrast);                          /* not a boolean */
        CHECK(!out.alt_text);                               /* not a boolean */
        CHECK(out.large_targets);                           /* the good one */
    }

    /* Signed, spaced and oversized numbers are all refused the same way. */
    {
        const char *junk = "indigo-settings 1\ntheme=+1\ntext_scale=9999\n"
                           "reduce_motion=2\nend\n";

        CHECK(indigo_settings_decode(junk, strlen(junk), &out) == INDIGO_CODEC_OK);
        CHECK(out.theme == INDIGO_THEME_DARK);
        CHECK(out.text_scale == INDIGO_TEXT_SCALE_NORMAL);
        CHECK(!out.reduce_motion);
    }

    /* A file last edited on a CRLF machine still loads. */
    {
        const char *crlf = "indigo-settings 1\r\ntheme=2\r\nend\r\n";

        CHECK(indigo_settings_decode(crlf, strlen(crlf), &out) == INDIGO_CODEC_OK);
        CHECK(out.theme == INDIGO_THEME_DARK);
    }

    /* A legacy Auto value loads as the Dark the old build actually drew. */
    {
        const char *legacy = "indigo-settings 1\ntheme=0\nend\n";

        CHECK(indigo_settings_decode(legacy, strlen(legacy), &out) == INDIGO_CODEC_OK);
        CHECK(out.theme == INDIGO_THEME_DARK);
    }

    /* A feed longer than the field can hold is dropped, not truncated into
     * something that would resolve to the wrong feed. */
    {
        char feed[201];
        char big[INDIGO_SETTINGS_FILE_MAX];
        char *tail;
        int w;

        memset(feed, 'x', 200);
        feed[200] = '\0';
        tail = strcpy(big, "indigo-settings 1\ndefault_feed=");
        tail += strlen(tail);
        w = snprintf(tail, sizeof big - (size_t) (tail - big), "%s\nend\n", feed);
        CHECK(w > 0);
        CHECK(indigo_settings_decode(big, (size_t) (tail - big) + (size_t) w,
                                     &out) == INDIGO_CODEC_OK);
        CHECK(out.default_feed[0] == '\0');
    }

    /* Values that could forge extra lines are refused on the way in. */
    snprintf(in.default_feed, sizeof in.default_feed, "at://x\ntheme=2");
    CHECK(indigo_settings_encode(&in, buf, sizeof buf, &len) ==
          INDIGO_CODEC_CORRUPT);

    indigo_settings_defaults(&in);
    CHECK(indigo_settings_encode(&in, buf, 20, &len) == INDIGO_CODEC_TOO_BIG);

    /* encode clamps, so a caller that skipped clamp cannot write a file this
     * decoder would have to reject. */
    in.theme = (indigo_theme) 42;
    in.text_scale = (indigo_text_scale) 7;
    CHECK(indigo_settings_encode(&in, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
    CHECK(indigo_settings_decode(buf, len, &out) == INDIGO_CODEC_OK);
    CHECK(out.theme == INDIGO_THEME_DARK);
    CHECK(out.text_scale == INDIGO_TEXT_SCALE_NORMAL);
}

static void
test_draft_store(void)
{
    char buf[2048];
    char out[1024];
    char dir[64], path[256], bad[300], cmd[300];
    size_t len = 0;
    const char *text = "Line one\nline two with \xc3\xa9 and \xf0\x9f\x98\x80";

    /* Round trip, including newlines and multibyte text. */
    CHECK(indigo_draft_encode(text, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
    CHECK(indigo_draft_decode(buf, len, out, sizeof out) == INDIGO_CODEC_OK);
    CHECK(strcmp(out, text) == 0);

    /* Every strict prefix is refused and leaves out alone. */
    for (size_t n = 0; n < len; n++) {
        strcpy(out, "sentinel");
        CHECK(indigo_draft_decode(buf, n, out, sizeof out) != INDIGO_CODEC_OK);
        CHECK(strcmp(out, "sentinel") == 0);
    }
    CHECK(indigo_draft_decode("indigo-draft 2\nlen=1\nx\nend\n", 27, out, sizeof out) ==
          INDIGO_CODEC_BAD_VERSION);
    CHECK(indigo_draft_decode("garbage that is not a draft", 27, out, sizeof out) ==
          INDIGO_CODEC_CORRUPT);
    /* A declared length larger than the buffer is refused, not trusted. */
    CHECK(indigo_draft_decode("indigo-draft 1\nlen=999999\n", 27, out, 16) ==
          INDIGO_CODEC_TOO_BIG);
    CHECK(indigo_draft_encode("0123456789", buf, 20, &len) == INDIGO_CODEC_TOO_BIG);

    snprintf(dir, sizeof dir, "build-host/draft-test");
    snprintf(cmd, sizeof cmd, "rm -rf %s && mkdir -p %s", dir, dir);
    CHECK(system(cmd) == 0);
    snprintf(path, sizeof path, "%s/draft.dat", dir);
    snprintf(bad, sizeof bad, "%s.bad", path);

    CHECK(indigo_draft_store_load(path, out, sizeof out) == INDIGO_STORE_MISSING);
    CHECK(out[0] == '\0');
    CHECK(indigo_draft_store_save(path, text) == INDIGO_STORE_OK);
    CHECK(indigo_draft_store_load(path, out, sizeof out) == INDIGO_STORE_OK);
    CHECK(strcmp(out, text) == 0);

    /* An empty draft removes the file, and removing nothing is not an error. */
    CHECK(indigo_draft_store_save(path, "") == INDIGO_STORE_OK);
    CHECK(indigo_draft_store_load(path, out, sizeof out) == INDIGO_STORE_MISSING);
    CHECK(indigo_draft_store_save(path, "") == INDIGO_STORE_OK);

    /* A damaged file is moved aside, not deleted, and loads as empty. */
    {
        FILE *f = fopen(path, "wb");

        CHECK(f != NULL);
        if (f) {
            fputs("indigo-draft 1\nlen=50\nshort", f);
            fclose(f);
        }
    }
    CHECK(indigo_draft_store_load(path, out, sizeof out) == INDIGO_STORE_UNREADABLE);
    CHECK(out[0] == '\0');
    {
        FILE *f = fopen(bad, "rb");

        CHECK(f != NULL);
        if (f) {
            fclose(f);
        }
    }
    CHECK(indigo_draft_store_load(path, out, sizeof out) == INDIGO_STORE_MISSING);
}

/* The offline compose queue: order kept, nothing published on its own, and text
 * refused rather than cut. */
/* The queue file: what is saved comes back exactly, a cut-short file is refused
 * whole, and a damaged file is set aside rather than deleted. */
static void
test_queue_store(void)
{
    static indigo_post_queue q, back;
    static char buf[16384];
    size_t len = 0;
    const char *path = "build-host/queue-test.dat";

    indigo_queue_init(&q);
    CHECK(indigo_queue_add(&q, "first\nline\twith a tab \\ slash", 100));
    CHECK(indigo_queue_add(&q, "plain", 200));
    CHECK(indigo_queue_encode(&q, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
    CHECK(indigo_queue_decode(buf, len, &back) == INDIGO_CODEC_OK);
    CHECK(back.count == 2);
    CHECK(strcmp(back.items[0].text, q.items[0].text) == 0);
    CHECK(back.items[1].queued_at == 200);

    CHECK(indigo_queue_decode(buf, len - 4, &back) != INDIGO_CODEC_OK);
    CHECK(back.count == 0);

    remove(path);
    CHECK(indigo_queue_store_load(path, &back) == INDIGO_STORE_MISSING);
    CHECK(back.count == 0);
    CHECK(indigo_queue_store_save(path, &q) == INDIGO_STORE_OK);
    CHECK(indigo_queue_store_load(path, &back) == INDIGO_STORE_OK);
    CHECK(back.count == 2);

    {
        FILE *f = fopen(path, "wb");
        CHECK(f != NULL);
        if (f) {
            fputs("indigo-queue 1\n12\tcut sho", f);
            fclose(f);
        }
        CHECK(indigo_queue_store_load(path, &back) == INDIGO_STORE_UNREADABLE);
        CHECK(back.count == 0);
        CHECK(fopen(path, "rb") == NULL);
        remove("build-host/queue-test.dat.bad");
    }
}

/* Saved drafts are a list, not the single autosave draft: they round-trip
 * text and reply/quote context, never enter the send queue, and resume by
 * taking their one copy out of the list. */
static void
test_saved_drafts(void)
{
    static indigo_saved_drafts in, out;
    static char buf[262144];
    size_t len = 0;
    indigo_saved_draft d, bad_draft;
    static indigo_app app;
    indigo_input input = {0};

    indigo_saved_drafts_init(&in);
    memset(&d, 0, sizeof d);
    indigo_copy_utf8(d.text, sizeof d.text, "a draft\nwith a tab\tand \\ slash");
    d.saved_at = 123;
    d.mode = INDIGO_COMPOSE_POST;
    CHECK(indigo_saved_drafts_add(&in, &d));
    memset(&d, 0, sizeof d);
    indigo_copy_utf8(d.text, sizeof d.text, "reply text");
    d.saved_at = 456;
    d.mode = INDIGO_COMPOSE_REPLY;
    d.reply_gate = INDIGO_REPLY_GATE_NOBODY;
    d.has_target = true;
    indigo_copy_utf8(d.target_uri, sizeof d.target_uri, "at://a/post/1");
    indigo_copy_utf8(d.target_cid, sizeof d.target_cid, "cid1");
    indigo_copy_utf8(d.target_handle, sizeof d.target_handle, "alice.test");
    indigo_copy_utf8(d.root_uri, sizeof d.root_uri, "at://a/post/root");
    indigo_copy_utf8(d.root_cid, sizeof d.root_cid, "rootcid");
    CHECK(indigo_saved_drafts_add(&in, &d));
    CHECK(in.count == 2);
    CHECK(strcmp(indigo_saved_drafts_get(&in, 1)->target_handle, "alice.test") == 0);

    /* A reply without its root is not a restorable draft. */
    bad_draft = d;
    bad_draft.root_uri[0] = '\0';
    CHECK(!indigo_saved_draft_valid(&bad_draft));
    CHECK(!indigo_saved_drafts_add(&in, &bad_draft));
    CHECK(in.count == 2);
    CHECK(indigo_saved_drafts_get(&in, 9) == NULL);

    CHECK(indigo_drafts_encode(&in, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
    CHECK(indigo_drafts_decode(buf, len, &out) == INDIGO_CODEC_OK);
    CHECK(out.count == 2);
    CHECK(strcmp(out.items[0].text, in.items[0].text) == 0);
    CHECK(out.items[0].saved_at == 123);
    CHECK(out.items[1].reply_gate == INDIGO_REPLY_GATE_NOBODY);
    CHECK(strcmp(out.items[1].root_cid, "rootcid") == 0);

    CHECK(indigo_drafts_decode(buf, len - 4, &out) == INDIGO_CODEC_INCOMPLETE);
    CHECK(out.count == 0);
    CHECK(indigo_drafts_decode("indigo-drafts 2\n", 15, &out) ==
          INDIGO_CODEC_BAD_VERSION);
    CHECK(indigo_drafts_decode("not a draft", 11, &out) == INDIGO_CODEC_CORRUPT);

    /* Through the filesystem: missing is empty, a truncated file is set aside. */
    {
        const char *path = "build-host/drafts-test.dat";
        FILE *f;

        mkdir("build-host", 0777);
        remove(path);
        remove("build-host/drafts-test.dat.bad");
        CHECK(indigo_drafts_store_load(path, &out) == INDIGO_STORE_MISSING);
        CHECK(out.count == 0);
        CHECK(indigo_drafts_store_save(path, &in) == INDIGO_STORE_OK);
        CHECK(indigo_drafts_store_load(path, &out) == INDIGO_STORE_OK);
        CHECK(out.count == 2);
        f = fopen(path, "wb");
        CHECK(f != NULL);
        if (f) {
            fputs("indigo-drafts 1\n123\t0", f);
            fclose(f);
        }
        CHECK(indigo_drafts_store_load(path, &out) == INDIGO_STORE_UNREADABLE);
        CHECK(out.count == 0);
        CHECK(fopen(path, "rb") == NULL);
        remove("build-host/drafts-test.dat.bad");
    }

    /* The compose path saves locally, leaves the queue alone, clears the text
     * only after the write, and restores reply context when resumed. The host
     * test makes the fixed SDMC folder so the same path the console uses can
     * be exercised without a card. */
    CHECK(system("rm -rf sdmc: && mkdir -p sdmc:/3ds/indigo") == 0);
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_COMPOSE;
    app.compose.mode = INDIGO_COMPOSE_REPLY;
    app.compose.has_target = true;
    indigo_copy_utf8(app.compose.text, sizeof app.compose.text, "reply text");
    indigo_copy_utf8(app.compose.target.uri, sizeof app.compose.target.uri, "at://a/post/1");
    indigo_copy_utf8(app.compose.target.cid, sizeof app.compose.target.cid, "cid1");
    indigo_copy_utf8(app.compose.target.handle, sizeof app.compose.target.handle,
                     "alice.test");
    indigo_copy_utf8(app.compose.root_uri, sizeof app.compose.root_uri, "at://a/post/root");
    indigo_copy_utf8(app.compose.root_cid, sizeof app.compose.root_cid, "rootcid");
    app.compose.reply_gate = INDIGO_REPLY_GATE_NOBODY;
    indigo_app_save_compose_draft(&app);
    CHECK(app.drafts.count == 1);
    CHECK(app.queue.count == 0);
    CHECK(app.request == INDIGO_REQUEST_NONE);
    CHECK(app.compose.text[0] == '\0');
    CHECK(app.compose.status[0] != '\0');

    app.screen = INDIGO_SCREEN_DRAFTS;
    app.draft_selected = 0;
    input = (indigo_input) {0};
    input.confirm = true;
    indigo_app_update_drafts(&app, &input);
    CHECK(app.screen == INDIGO_SCREEN_COMPOSE);
    CHECK(app.drafts.count == 0);
    CHECK(strcmp(app.compose.text, "reply text") == 0);
    CHECK(app.compose.mode == INDIGO_COMPOSE_REPLY);
    CHECK(app.compose.has_target);
    CHECK(strcmp(app.compose.target.handle, "alice.test") == 0);
    CHECK(strcmp(app.compose.root_cid, "rootcid") == 0);
    CHECK(app.compose.reply_gate == INDIGO_REPLY_GATE_NOBODY);

    /* An image or thread is refused rather than silently dropped. */
    app.compose.image[0] = 'x';
    app.compose.image[1] = '\0';
    indigo_app_save_compose_draft(&app);
    CHECK(app.drafts.count == 0);
    CHECK(app.compose.status_is_error);
    CHECK(system("rm -rf sdmc:") == 0);
}

/* The Queued posts send path, without a network: a send takes the post out of
 * the queue and into flight, a second send is refused while it is out, a failure
 * puts the text back with the reason, and a success clears the compose buffer
 * and leaves the queue as it was. */
static void
test_queue_send_path(void)
{
    static indigo_app app;

    indigo_app_init(&app);
    indigo_queue_init(&app.queue);
    CHECK(indigo_queue_add(&app.queue, "first draft", 100));
    CHECK(indigo_queue_add(&app.queue, "second draft", 200));

    indigo_app_queue_send(&app, 0);
    CHECK(app.queue_send_pending);
    CHECK(app.compose.sending);
    CHECK(app.request == INDIGO_REQUEST_PUBLISH);
    CHECK(strcmp(app.compose.text, "first draft") == 0);
    CHECK(app.queue.count == 1);
    CHECK(strcmp(app.queue_inflight.text, "first draft") == 0);

    /* A second send while the first is in flight changes nothing. */
    indigo_app_queue_send(&app, 0);
    CHECK(app.queue.count == 1);
    CHECK(strcmp(app.queue_status, "A queued post is already being sent.") == 0);

    /* Failure: the text goes back to the end of the queue, with the reason. */
    CHECK(indigo_app_queue_publish_failed(&app, "Server said no."));
    app.request = INDIGO_REQUEST_NONE; /* the job finished; the connection is free */
    CHECK(!app.queue_send_pending);
    CHECK(!app.compose.sending);
    CHECK(app.compose.text[0] == '\0');
    CHECK(app.queue.count == 2);
    CHECK(strcmp(app.queue.items[1].text, "first draft") == 0);
    CHECK(strcmp(app.queue_status, "Server said no.") == 0);
    CHECK(app.queue_status_is_error);

    /* Retry the same post, and success: the queue keeps the other one. */
    indigo_app_queue_send(&app, 1);
    CHECK(strcmp(app.compose.text, "first draft") == 0);
    CHECK(indigo_app_queue_publish_done(&app));
    CHECK(!app.queue_send_pending);
    CHECK(app.compose.text[0] == '\0');
    CHECK(app.queue.count == 1);
    CHECK(strcmp(app.queue.items[0].text, "second draft") == 0);
    CHECK(strcmp(app.queue_status, "Sent from the queue.") == 0);

    /* A result with nothing in flight is not ours to handle. */
    CHECK(!indigo_app_queue_publish_done(&app));
    CHECK(!indigo_app_queue_publish_failed(&app, "stray"));
}

static void
test_post_queue(void)
{
    static indigo_post_queue q;
    static indigo_queued_post got;
    char big[INDIGO_QUEUE_TEXT_MAX + 1];

    indigo_queue_init(&q);
    CHECK(indigo_queue_get(&q, 0) == NULL);
    CHECK(!indigo_queue_add(&q, "", 1));
    CHECK(!indigo_queue_add(&q, NULL, 1));
    CHECK(q.count == 0);

    CHECK(indigo_queue_add(&q, "first", 100));
    CHECK(indigo_queue_add(&q, "second", 200));
    CHECK(indigo_queue_add(&q, "third", 300));
    CHECK(strcmp(indigo_queue_get(&q, 0)->text, "first") == 0);
    CHECK(indigo_queue_get(&q, 2)->queued_at == 300);
    CHECK(indigo_queue_get(&q, 3) == NULL);

    /* Discarding the middle post keeps the others in order. */
    CHECK(indigo_queue_discard(&q, 1));
    CHECK(q.count == 2);
    CHECK(strcmp(indigo_queue_get(&q, 1)->text, "third") == 0);
    CHECK(!indigo_queue_discard(&q, 5));

    /* Taking hands one post over for the person to send, and removes it. A
     * failed send is retried by putting the post back. */
    CHECK(indigo_queue_take(&q, 0, &got));
    CHECK(strcmp(got.text, "first") == 0);
    CHECK(q.count == 1);
    CHECK(!indigo_queue_take(&q, 4, &got));
    CHECK(indigo_queue_add(&q, got.text, got.queued_at));
    CHECK(q.count == 2);

    /* Over-long text is refused, not cut. */
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    CHECK(!indigo_queue_add(&q, big, 400));
    CHECK(q.count == 2);

    /* Full at INDIGO_QUEUE_MAX: the next add is refused and nothing moves. */
    indigo_queue_init(&q);
    for (unsigned i = 0; i < INDIGO_QUEUE_MAX; i++) {
        CHECK(indigo_queue_add(&q, "p", (long long) i));
    }
    CHECK(!indigo_queue_add(&q, "overflow", 999));
    CHECK(q.count == INDIGO_QUEUE_MAX);
    CHECK(indigo_queue_get(&q, INDIGO_QUEUE_MAX - 1)->queued_at ==
          (long long) (INDIGO_QUEUE_MAX - 1));
}

static void
test_cache_codec(void)
{
    static indigo_cache_timeline in, out;
    static char buf[INDIGO_CACHE_FILE_MAX];
    size_t len = 0;

    indigo_cache_timeline_clear(&in);
    snprintf(in.posts[0].uri, sizeof in.posts[0].uri, "at://did:plc:abc/app.bsky.feed.post/3kx1");
    snprintf(in.posts[0].cid, sizeof in.posts[0].cid, "bafyreia1");
    /* Newline, tab, backslash and a carriage return must survive the round
     * trip without splitting the record. */
    snprintf(in.posts[0].text, sizeof in.posts[0].text, "line one\nline\ttwo \\ back\r end");
    snprintf(in.posts[1].uri, sizeof in.posts[1].uri, "at://did:plc:abc/app.bsky.feed.post/3kx2");
    snprintf(in.posts[1].cid, sizeof in.posts[1].cid, "bafyreia2");
    snprintf(in.posts[1].text, sizeof in.posts[1].text, "caf\xc3\xa9 \xe2\x9c\x93");
    /* A display name may hold a tab and a line break; it is escaped, so the
     * record survives as one line. The handle is written plain. */
    snprintf(in.posts[0].handle, sizeof in.posts[0].handle, "alice.test");
    snprintf(in.posts[0].display_name, sizeof in.posts[0].display_name, "Al\tice\nA.");
    snprintf(in.posts[1].handle, sizeof in.posts[1].handle, "bob.test");
    in.count = 2;

    CHECK(indigo_cache_encode(&in, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
    CHECK(len > 0 && len <= INDIGO_CACHE_FILE_MAX);
    CHECK(indigo_cache_decode(buf, len, &out) == INDIGO_CODEC_OK);
    CHECK(out.count == 2);
    CHECK(strcmp(out.posts[0].uri, in.posts[0].uri) == 0);
    CHECK(strcmp(out.posts[0].cid, in.posts[0].cid) == 0);
    CHECK(strcmp(out.posts[0].text, in.posts[0].text) == 0);
    CHECK(strcmp(out.posts[1].text, in.posts[1].text) == 0);
    CHECK(strcmp(out.posts[0].handle, "alice.test") == 0);
    CHECK(strcmp(out.posts[0].display_name, "Al\tice\nA.") == 0);
    CHECK(strcmp(out.posts[1].handle, "bob.test") == 0);

    /* A file cut short anywhere is refused whole, and leaves nothing behind. */
    for (size_t cut = 0; cut < len; cut++) {
        indigo_codec_status st = indigo_cache_decode(buf, cut, &out);

        CHECK(st != INDIGO_CODEC_OK);
        CHECK(out.count == 0);
    }

    CHECK(indigo_cache_decode("", 0, &out) == INDIGO_CODEC_EMPTY);
    CHECK(indigo_cache_decode("garbage\n", 8, &out) == INDIGO_CODEC_CORRUPT);
    {
        const char *ver = "indigo-cache 2\nend\n";
        const char *noend = "indigo-cache 1\n";
        const char *badesc = "indigo-cache 1\npost\tat://x\tc\tbad\\q\nend\n";
        const char *nofield = "indigo-cache 1\npost\tat://x\tc\nend\n";

        CHECK(indigo_cache_decode(ver, strlen(ver), &out) == INDIGO_CODEC_BAD_VERSION);
        CHECK(indigo_cache_decode(noend, strlen(noend), &out) == INDIGO_CODEC_INCOMPLETE);
        CHECK(indigo_cache_decode(badesc, strlen(badesc), &out) == INDIGO_CODEC_CORRUPT);
        CHECK(indigo_cache_decode(nofield, strlen(nofield), &out) == INDIGO_CODEC_CORRUPT);
        CHECK(indigo_cache_decode("indigo-cache 1\nend\n", 19, &out) == INDIGO_CODEC_OK);
        CHECK(out.count == 0);
    }

    /* A field that would break its line is refused, not written. */
    {
        static indigo_cache_timeline bad;

        indigo_cache_timeline_clear(&bad);
        snprintf(bad.posts[0].uri, sizeof bad.posts[0].uri, "at://a\tb");
        snprintf(bad.posts[0].cid, sizeof bad.posts[0].cid, "c");
        bad.count = 1;
        CHECK(indigo_cache_encode(&bad, buf, sizeof buf, &len) == INDIGO_CODEC_INCOMPLETE);

        snprintf(bad.posts[0].uri, sizeof bad.posts[0].uri, "%s", "");
        CHECK(indigo_cache_encode(&bad, buf, sizeof buf, &len) == INDIGO_CODEC_INCOMPLETE);

        bad.count = INDIGO_CACHE_POSTS_MAX + 1;
        CHECK(indigo_cache_encode(&bad, buf, sizeof buf, &len) == INDIGO_CODEC_TOO_BIG);
    }

    /* The longest text a post can hold, multi-byte characters included, comes
     * back byte for byte. */
    {
        static indigo_cache_timeline widest;
        size_t n = 0;

        indigo_cache_timeline_clear(&widest);
        snprintf(widest.posts[0].uri, sizeof widest.posts[0].uri, "at://u");
        snprintf(widest.posts[0].cid, sizeof widest.posts[0].cid, "c");
        widest.posts[0].text[n++] = 'a';
        for (int i = 0; i < 149; i++) {
            widest.posts[0].text[n++] = '\xc3';
            widest.posts[0].text[n++] = '\xa9';
        }
        widest.posts[0].text[n] = '\0';
        widest.count = 1;

        CHECK(strlen(widest.posts[0].text) == INDIGO_CACHE_TEXT_MAX - 1);
        CHECK(indigo_cache_encode(&widest, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
        CHECK(indigo_cache_decode(buf, len, &out) == INDIGO_CODEC_OK);
        CHECK(strcmp(out.posts[0].text, widest.posts[0].text) == 0);
    }

    /* A full page of worst-case posts still fits the store's buffer. */
    {
        static indigo_cache_timeline full;
        char wide[INDIGO_CACHE_TEXT_MAX];

        indigo_cache_timeline_clear(&full);
        memset(wide, '\\', sizeof wide - 1);
        wide[sizeof wide - 1] = '\0';
        for (size_t i = 0; i < INDIGO_CACHE_POSTS_MAX; i++) {
            memset(full.posts[i].uri, 'u', INDIGO_CACHE_URI_MAX - 1);
            memset(full.posts[i].cid, 'c', INDIGO_CACHE_CID_MAX - 1);
            snprintf(full.posts[i].text, sizeof full.posts[i].text, "%s", wide);
        }
        full.count = INDIGO_CACHE_POSTS_MAX;

        CHECK(indigo_cache_encode(&full, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
        CHECK(len <= INDIGO_CACHE_FILE_MAX);
        CHECK(indigo_cache_decode(buf, len, &out) == INDIGO_CODEC_OK);
        CHECK(out.count == INDIGO_CACHE_POSTS_MAX);
    }
}

static void
test_timeline_cache(void)
{
    static indigo_timeline t;
    static indigo_cache_timeline c, back;
    static indigo_timeline restored;

    indigo_timeline_init(&t);
    /* The first page of a reset fetch is the one the cache keeps. */
    indigo_timeline_begin_fetch(&t, true);
    for (unsigned i = 0; i < 3; i++) {
        indigo_post p;

        memset(&p, 0, sizeof p);
        snprintf(p.uri, sizeof p.uri, "at://did:plc:x/app.bsky.feed.post/%u", i);
        snprintf(p.cid, sizeof p.cid, "bafy%u", i);
        snprintf(p.handle, sizeof p.handle, "user%u.test", i);
        snprintf(p.display_name, sizeof p.display_name, "User %u", i);
        snprintf(p.text, sizeof p.text, "post %u\nsecond line", i);
        /* Embeds and counts are not cached; they must come back empty. */
        p.like_count = 9;
        p.embed_kind = INDIGO_EMBED_IMAGE;
        CHECK(indigo_timeline_append(&t, &p));
    }
    CHECK(indigo_timeline_finish_fetch(&t, "page-2") == true);

    /* A later page is not a fresh timeline, and a failed fetch is not one. */
    indigo_timeline_begin_fetch(&t, false);
    CHECK(indigo_timeline_finish_fetch(&t, "page-3") == false);
    indigo_timeline_begin_fetch(&t, true);
    indigo_timeline_fail_fetch(&t, "Network error.");
    indigo_timeline_begin_fetch(&t, false);
    CHECK(indigo_timeline_finish_fetch(&t, "page-4") == false);

    indigo_timeline_begin_fetch(&t, true);
    for (unsigned i = 0; i < 3; i++) {
        indigo_post p;

        memset(&p, 0, sizeof p);
        snprintf(p.uri, sizeof p.uri, "at://did:plc:x/app.bsky.feed.post/%u", i);
        snprintf(p.cid, sizeof p.cid, "bafy%u", i);
        snprintf(p.handle, sizeof p.handle, "user%u.test", i);
        snprintf(p.display_name, sizeof p.display_name, "User %u", i);
        snprintf(p.text, sizeof p.text, "post %u\nsecond line", i);
        CHECK(indigo_timeline_append(&t, &p));
    }
    CHECK(indigo_timeline_finish_fetch(&t, "page-2") == true);

    indigo_timeline_cache_capture(&t, &c);
    CHECK(c.count == 3);
    CHECK(strcmp(c.posts[1].handle, "user1.test") == 0);

    /* Restoring fills the rows back in, without a cursor, so nothing fetches
     * on its own. Counts and embeds are back at their empty values. */
    indigo_timeline_init(&restored);
    CHECK(indigo_timeline_cache_restore(&restored, &c) == 3);
    CHECK(restored.count == 3);
    CHECK(strcmp(restored.posts[2].text, "post 2\nsecond line") == 0);
    CHECK(strcmp(restored.posts[2].display_name, "User 2") == 0);
    CHECK(restored.posts[2].like_count == 0);
    CHECK(restored.posts[2].embed_kind == INDIGO_EMBED_NONE);
    CHECK(restored.cursor[0] == '\0');
    CHECK(!indigo_timeline_wants_page(&restored));

    /* Through the codec and back, the rows are unchanged. */
    {
        static char buf[INDIGO_CACHE_FILE_MAX];
        size_t len = 0;

        CHECK(indigo_cache_encode(&c, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
        CHECK(indigo_cache_decode(buf, len, &back) == INDIGO_CODEC_OK);
        CHECK(back.count == 3);
        CHECK(strcmp(back.posts[0].display_name, "User 0") == 0);
    }
}

static void
test_cache_store(void)
{
    static indigo_cache_timeline in, out;
    const char *path = "build-host/cache-test.json";

    indigo_cache_timeline_clear(&in);
    snprintf(in.posts[0].uri, sizeof in.posts[0].uri, "at://u/1");
    snprintf(in.posts[0].cid, sizeof in.posts[0].cid, "c1");
    snprintf(in.posts[0].text, sizeof in.posts[0].text, "hello");
    in.count = 1;

    remove(path);
    CHECK(indigo_cache_store_load(path, &out) == INDIGO_STORE_MISSING);
    CHECK(indigo_cache_store_save(path, &in) == INDIGO_STORE_OK);
    CHECK(indigo_cache_store_load(path, &out) == INDIGO_STORE_OK);
    CHECK(out.count == 1 && strcmp(out.posts[0].text, "hello") == 0);

    /* A damaged cache is set aside, not deleted, and the caller sees nothing. */
    {
        FILE *f = fopen(path, "wb");

        CHECK(f != NULL);
        if (f) {
            fputs("indigo-cache 1\npost\tbroken\n", f);
            fclose(f);
        }
        CHECK(indigo_cache_store_load(path, &out) == INDIGO_STORE_UNREADABLE);
        CHECK(out.count == 0);
        CHECK(fopen(path, "rb") == NULL);
        remove(path);
        remove("build-host/cache-test.json.bad");
    }
}

static void
test_settings_store(void)
{
    static indigo_settings in, out;
    char dir[64], path[256], bad[300], cmd[300];

    snprintf(dir, sizeof dir, "build-host/settings-test");
    snprintf(cmd, sizeof cmd, "rm -rf %s && mkdir -p %s", dir, dir);
    CHECK(system(cmd) == 0);
    snprintf(path, sizeof path, "%s/settings.dat", dir);
    snprintf(bad, sizeof bad, "%s.bad", path);

    /* A first run has no file, and that is not an error: the caller gets the
     * defaults and carries on. */
    CHECK(indigo_settings_store_load(path, &out) == INDIGO_STORE_MISSING);
    CHECK(out.theme == INDIGO_THEME_DARK);
    CHECK(out.default_feed[0] == '\0');

    indigo_settings_defaults(&in);
    in.theme = INDIGO_THEME_DARK;
    in.high_contrast = true;
    snprintf(in.default_feed, sizeof in.default_feed, "at://did:plc:abc/x");

    CHECK(indigo_settings_store_save(path, &in) == INDIGO_STORE_OK);
    CHECK(indigo_settings_store_save(path, &in) == INDIGO_STORE_OK); /* overwrite */
    CHECK(indigo_settings_store_load(path, &out) == INDIGO_STORE_OK);
    CHECK(out.theme == INDIGO_THEME_DARK);
    CHECK(out.high_contrast);
    CHECK(strcmp(out.default_feed, in.default_feed) == 0);

    CHECK(indigo_file_remove(path) == INDIGO_STORE_OK);
    CHECK(indigo_settings_store_load(path, &out) == INDIGO_STORE_MISSING);
    CHECK(indigo_file_remove(path) == INDIGO_STORE_OK); /* idempotent */

    /* A damaged file is kept aside rather than destroyed, and the app still
     * gets usable defaults instead of failing to boot. */
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f) {
        fputs("not a settings file", f);
        fclose(f);
    }
    CHECK(indigo_settings_store_load(path, &out) == INDIGO_STORE_UNREADABLE);
    CHECK(out.theme == INDIGO_THEME_DARK);
    CHECK(out.text_scale == INDIGO_TEXT_SCALE_NORMAL);
    CHECK(indigo_settings_store_load(path, &out) == INDIGO_STORE_MISSING);
    f = fopen(bad, "rb");
    CHECK(f != NULL);
    if (f) {
        fclose(f);
    }

    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    CHECK(system(cmd) == 0);
}

/* The palette the screens draw with comes from the settings: high contrast
 * wins over the theme, and the theme picks light or dark. The screens read it
 * through indigo_layout_palette, so this is the check that the setting has an
 * effect on what is drawn. */
static void
test_palette_follows_settings(void)
{
    indigo_settings s;
    indigo_palette dark, light, contrast;

    indigo_settings_defaults(&s);
    s.theme = INDIGO_THEME_DARK;
    dark = indigo_layout_palette(&s);
    s.theme = INDIGO_THEME_LIGHT;
    light = indigo_layout_palette(&s);
    CHECK(dark.bg_top != light.bg_top);
    CHECK(dark.text != light.text);

    CHECK(dark.card != light.card);
    CHECK(dark.link != light.link);
    CHECK(dark.error != light.error);
    CHECK(dark.liked != light.liked);
    CHECK(dark.reposted != light.reposted);

    s.high_contrast = true;
    contrast = indigo_layout_palette(&s);
    CHECK(contrast.bg_top == INDIGO_RGBA(0, 0, 0, 255));
    CHECK(contrast.text == INDIGO_RGBA(255, 255, 255, 255));
    CHECK(contrast.bg_top != light.bg_top);
    CHECK(contrast.card != dark.card);
    CHECK(contrast.link != dark.link);
}

static void
test_light_theme_reaches_the_layout(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top, bottom;
    indigo_palette light;

    /* The palette used to change only the two backgrounds, leaving white text
     * and white cards on a near-white screen. Every surface the layout draws
     * must come from the same palette. */
    indigo_app_init(&app);
    app.settings.theme = INDIGO_THEME_LIGHT;
    indigo_layout_build(&app, &in, &top, &bottom);
    light = indigo_layout_palette(&app.settings);
    CHECK(has_rect_colour(&top, light.bg_top));
    CHECK(has_rect_colour(&bottom, light.bg_bottom));
    CHECK(has_text_colour(&top, light.text));
    CHECK(has_text_colour(&bottom, light.text));
    CHECK(light.text != INDIGO_RGBA(255, 255, 255, 255));

    /* AUTO has no system theme to follow on a 3DS. It reads as Dark rather
     * than claiming to follow a setting that does not exist. */
    indigo_app_open_settings(&app);
    app.settings.theme = INDIGO_THEME_AUTO;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "Theme"));
    CHECK(text_has(&top, "Dark"));
    CHECK(!text_has(&top, "Auto"));
}

static void
test_settings_reach_the_app(void)
{
    static indigo_app app;
    indigo_settings s;
    indigo_field f;

    /* init() zeroes the struct, and a zeroed text_scale is not a scale. */
    indigo_app_init(&app);
    CHECK(app.settings.text_scale == INDIGO_TEXT_SCALE_NORMAL);
    CHECK(app.settings.diagnostics);

    indigo_settings_defaults(&s);
    s.text_scale = INDIGO_TEXT_SCALE_LARGE;
    s.high_contrast = true;
    s.default_feed[0] = '\0';
    indigo_app_set_settings(&app, &s);
    CHECK(app.settings.text_scale == INDIGO_TEXT_SCALE_LARGE);
    CHECK(app.settings.high_contrast);

    /* An out-of-range value from a caller is clamped on the way in, the same
     * as one read off disk. */
    s.text_scale = (indigo_text_scale) 101;
    indigo_app_set_settings(&app, &s);
    CHECK(app.settings.text_scale == INDIGO_TEXT_SCALE_NORMAL);

    /* No default feed means the plain Following timeline, as before. */
    indigo_app_sign_in_succeeded(&app, "me.example");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);
    CHECK(app.feed_uri[0] == '\0');

    /* A default feed is what Home opens on. It must not push a history entry,
     * or B from Home would go back to sign-in. */
    indigo_app_init(&app);
    indigo_settings_defaults(&s);
    snprintf(s.default_feed, sizeof s.default_feed,
             "at://did:plc:abc/app.bsky.feed.generator/daily");
    indigo_app_set_settings(&app, &s);
    indigo_app_sign_in_succeeded(&app, "me.example");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_FEED);
    CHECK(strcmp(app.feed_uri, s.default_feed) == 0);
    CHECK(strcmp(app.request_feed_uri, s.default_feed) == 0);
    CHECK(app.feed_name[0] != '\0');
    CHECK(app.history_count == 0);
}

static void
test_failures(void)
{

    for (int f = WF_FAIL_BAD_CREDENTIALS; f <= WF_FAIL_OTHER; f++) {
        const char *m = indigo_failure_message((wf_failure_kind) f);

        CHECK(m[0] != '\0');
        CHECK(strlen(m) < INDIGO_STATUS_MAX);
        CHECK(wf_failure_tag((wf_failure_kind) f)[0] != '\0');
    }
}

static void
test_log_file(void)
{
    char buf[128];
    FILE *f;

    mkdir("build-host", 0777);
    remove("build-host/test.log.old");
    CHECK(indigo_log_open_file("build-host/test.log"));
    indigo_log_info("first run %d", 1);
    indigo_log_shutdown();

    CHECK(indigo_log_open_file("build-host/test.log"));
    indigo_log_error("second run");
    indigo_log_shutdown();

    f = fopen("build-host/test.log.old", "r");
    CHECK(f != NULL);
    if (f) {
        CHECK(fgets(buf, sizeof buf, f) != NULL && strstr(buf, "first run 1") != NULL);
        fclose(f);
    }
    f = fopen("build-host/test.log", "r");
    CHECK(f != NULL);
    if (f) {
        CHECK(fgets(buf, sizeof buf, f) != NULL && strstr(buf, "second run") != NULL);
        fclose(f);
    }
    CHECK(!indigo_log_open_file("/nonexistent-dir/x.log"));
}

static void
test_autofill(void)
{
    indigo_signin s;

    indigo_signin_init(&s);
    CHECK(indigo_signin_apply_autofill(&s, "service=pds.example.org\nhandle=@me.example\npassword=abcd-efgh\n") == 3);
    CHECK(strcmp(s.service, "https://pds.example.org") == 0);
    CHECK(strcmp(s.handle, "me.example") == 0);
    CHECK(strcmp(s.password, "abcd-efgh") == 0);
    CHECK(indigo_signin_ready(&s));

    indigo_signin_init(&s);
    CHECK(indigo_signin_apply_autofill(&s, "junk\nhandle=\npassword=x") == 1);
    CHECK(strcmp(s.service, INDIGO_DEFAULT_SERVICE) == 0);
    CHECK(!indigo_signin_ready(&s));
    CHECK(indigo_signin_apply_autofill(&s, "") == 0);
}

static void
fake_post(indigo_post *p, unsigned i)
{
    memset(p, 0, sizeof *p);
    snprintf(p->uri, sizeof p->uri, "at://did:plc:x/app.bsky.feed.post/%u", i);
    snprintf(p->text, sizeof p->text, "post %u", i);
}

static void
test_timeline_bounds(void)
{
    indigo_timeline *t = calloc(1, sizeof *t);
    indigo_post p;

    indigo_timeline_init(t);
    for (unsigned i = 0; i < INDIGO_TIMELINE_MAX; i++) {
        fake_post(&p, i);
        CHECK(indigo_timeline_append(t, &p));
    }
    fake_post(&p, 999);
    CHECK(!indigo_timeline_append(t, &p));
    CHECK(t->count == INDIGO_TIMELINE_MAX);
    free(t);
}

static void
test_timeline_selection(void)
{
    indigo_timeline *t = calloc(1, sizeof *t);
    indigo_post p;

    indigo_timeline_init(t);
    CHECK(indigo_timeline_selected(t) == NULL);
    CHECK(!indigo_timeline_move(t, 1, 3));
    for (unsigned i = 0; i < 10; i++) {
        fake_post(&p, i);
        indigo_timeline_append(t, &p);
    }
    CHECK(!indigo_timeline_move(t, -1, 3));
    CHECK(indigo_timeline_move(t, 1, 3));
    CHECK(indigo_timeline_move(t, 1, 3));
    CHECK(t->scroll == 0);
    CHECK(indigo_timeline_move(t, 1, 3));
    CHECK(t->selected == 3 && t->scroll == 1);
    CHECK(indigo_timeline_move(t, 100, 3));
    CHECK(t->selected == 9 && t->scroll == 7);
    CHECK(!indigo_timeline_move(t, 1, 3));
    CHECK(indigo_timeline_move(t, -100, 3));
    CHECK(t->selected == 0 && t->scroll == 0);
    CHECK(strcmp(indigo_timeline_selected(t)->text, "post 0") == 0);
    free(t);
}

static void
test_timeline_paging(void)
{
    indigo_timeline *t = calloc(1, sizeof *t);
    indigo_post p;

    indigo_timeline_init(t);
    indigo_timeline_begin_fetch(t, true);
    CHECK(t->loading);
    for (unsigned i = 0; i < 10; i++) {
        fake_post(&p, i);
        indigo_timeline_append(t, &p);
    }
    indigo_timeline_finish_fetch(t, "cursor-1");
    CHECK(t->has_more && !t->loading);
    CHECK(!indigo_timeline_wants_page(t));
    indigo_timeline_select(t, 5, 3);
    CHECK(indigo_timeline_wants_page(t));
    indigo_timeline_begin_fetch(t, false);
    CHECK(!indigo_timeline_wants_page(t));
    CHECK(t->count == 10);
    indigo_timeline_fail_fetch(t, "Network error.");
    CHECK(t->status_is_error && !t->loading);
    CHECK(indigo_timeline_wants_page(t));
    indigo_timeline_begin_fetch(t, false);
    indigo_timeline_finish_fetch(t, "");
    CHECK(!t->has_more && !indigo_timeline_wants_page(t));
    indigo_timeline_begin_fetch(t, true);
    CHECK(t->count == 0 && t->cursor[0] == '\0');
    free(t);
}

static void
test_timeline_actions(void)
{
    indigo_timeline *t = calloc(1, sizeof *t);
    indigo_post p;

    indigo_timeline_init(t);
    fake_post(&p, 1);
    p.like_count = 4;
    indigo_timeline_append(t, &p);
    CHECK(indigo_timeline_set_like(t, p.uri, NULL, true));
    CHECK(t->posts[0].like_pending && t->posts[0].like_count == 4);
    CHECK(indigo_timeline_set_like(t, p.uri, "at://like/1", false));
    CHECK(!t->posts[0].like_pending && t->posts[0].like_count == 5);
    CHECK(indigo_timeline_set_like(t, p.uri, "", false));
    CHECK(t->posts[0].like_count == 4 && t->posts[0].like_uri[0] == '\0');
    CHECK(indigo_timeline_set_repost(t, p.uri, "at://rp/1", false));
    CHECK(t->posts[0].repost_count == 1);
    CHECK(!indigo_timeline_set_like(t, "at://gone", "x", false));
    free(t);
}

static void
test_bookmarks(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_post a = make_post("at://a/app.bsky.feed.post/1", "saved");
    indigo_post b = make_post("at://a/app.bsky.feed.post/2", "later");
    indigo_menu menu;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    indigo_app_sign_in_succeeded(&app, "me.example");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);
    a.bookmarked = true;
    indigo_timeline_append(&app.timeline, &a);
    indigo_timeline_append(&app.timeline, &b);

    /* The post menu names the state it would change, and the app menu has the
     * private list. */
    indigo_menu_build(&menu, &a, "me.example");
    CHECK(menu.items[2].kind == INDIGO_MENU_BOOKMARK);
    CHECK(strcmp(menu.items[2].label, "Remove bookmark") == 0);
    CHECK(menu.post_bookmarked);
    b.bookmarked = false;
    indigo_menu_build(&menu, &b, "me.example");
    CHECK(strcmp(menu.items[2].label, "Bookmark") == 0);
    CHECK(!menu.post_bookmarked);

    /* Opening the list is its own request; the first page replaces what was
     * there and reports the cursor after it. */
    indigo_app_open_bookmarks(&app);
    CHECK(app.screen == INDIGO_SCREEN_BOOKMARKS);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_BOOKMARKS);
    CHECK(app.bookmarks.loading);
    indigo_app_bookmarks_loaded(&app, &a, 1, "next");
    CHECK(app.bookmarks.count == 1);
    CHECK(app.bookmarks.posts[0].bookmarked);
    CHECK(app.bookmarks.has_more);
    CHECK(strcmp(app.bookmarks.cursor, "next") == 0);

    /* Near the end of the page, moving asks for the next one. */
    in = (indigo_input) {0};
    in.page_down = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_BOOKMARKS_MORE);
    CHECK(app.bookmarks.loading);
    b.bookmarked = true;
    indigo_app_bookmarks_loaded(&app, &b, 1, "");
    CHECK(app.bookmarks.count == 2);
    CHECK(!app.bookmarks.has_more);
    CHECK(app.bookmarks.posts[1].bookmarked);

    /* Toggling is a request keyed by the post URI; no record URI is invented.
     * A failure leaves the last confirmed state in place. */
    indigo_timeline_select(&app.bookmarks, 0, INDIGO_TIMELINE_ROWS);
    indigo_app_toggle_bookmark(&app);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_BOOKMARK);
    CHECK(!app.request_bookmark);
    CHECK(strcmp(app.request_post_uri, a.uri) == 0);
    indigo_app_bookmark_failed(&app, "Could not reach the server.");
    CHECK(app.bookmarks.posts[0].bookmarked);
    CHECK(app.bookmarks.count == 2);
    CHECK(app.bookmarks.status_is_error);

    /* Success updates every loaded copy and takes the row out of the list. */
    indigo_app_toggle_bookmark(&app);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_BOOKMARK);
    indigo_app_bookmark_done(&app, a.uri, false);
    CHECK(!app.timeline.posts[0].bookmarked);
    CHECK(app.bookmarks.count == 1);
    CHECK(strcmp(app.bookmarks.posts[0].uri, b.uri) == 0);
    CHECK(!app.bookmarks.status_is_error);

    /* Bookmarking a post adds no row on its own; the list is refetched when it
     * is opened. The flag is still visible everywhere the post is. */
    app.bookmarks.posts[0].bookmarked = false;
    app.timeline.posts[1].bookmarked = false;
    indigo_app_toggle_bookmark(&app);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_BOOKMARK);
    CHECK(app.request_bookmark);
    indigo_app_bookmark_done(&app, b.uri, true);
    CHECK(app.timeline.posts[1].bookmarked);

    /* Signing out is the end of the private list too. */
    indigo_app_signed_out(&app, "Signed out.");
    CHECK(app.bookmarks.count == 0);
}

static void
test_copy_utf8(void)
{
    char b[5];

    indigo_copy_utf8(b, sizeof b, "abcdefgh");
    CHECK(strcmp(b, "abcd") == 0);
    /* "é" is two bytes; a cut through the middle must drop it whole. */
    indigo_copy_utf8(b, sizeof b, "abc\xC3\xA9");
    CHECK(strcmp(b, "abc") == 0);
    indigo_copy_utf8(b, sizeof b, NULL);
    CHECK(b[0] == '\0');
}

static void
test_wrap(void)
{
    indigo_line l[6];
    int cut;
    unsigned n;

    n = indigo_wrap("hello brave new world", 11, l, 6, &cut);
    CHECK(n == 2 && !cut);
    CHECK(l[0].start == 0 && l[0].len == 11);
    CHECK(l[1].start == 12 && l[1].len == 9);

    n = indigo_wrap("a\n\nb", 10, l, 6, &cut);
    CHECK(n == 3 && l[1].len == 0 && l[2].start == 3);

    n = indigo_wrap("abcdefghij", 4, l, 6, &cut);
    CHECK(n == 3 && l[0].len == 4 && l[2].len == 2);

    n = indigo_wrap("one two three four five six", 8, l, 2, &cut);
    CHECK(n == 2 && cut);

    /* Never split inside a multi-byte character. */
    n = indigo_wrap("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 3, l, 6, &cut);
    CHECK(n == 2 && l[0].len == 6 && l[1].len == 2);

    /* The ASCII fast path and the decoder must agree where they meet. */
    n = indigo_wrap("ab \xE6\x97\xA5 cd", 5, l, 6, &cut);
    CHECK(n == 2 && l[0].len == 6 && l[1].start == 7);

    CHECK(indigo_wrap("", 10, l, 6, &cut) == 0);
    CHECK(indigo_wrap("x", 0, l, 6, &cut) == 0);
}

static void
test_fit_text(void)
{
    char out[64];

    indigo_fit_text(out, sizeof out, "hello brave", 8);
    CHECK(strcmp(out, "hello...") == 0);

    /* The ellipsis is part of the width, unlike appending one to a wrapped
     * line, so a fitted label never runs past the container it was sized for. */
    indigo_fit_text(out, sizeof out, "abc", 3);
    CHECK(strcmp(out, "abc") == 0);
    indigo_fit_text(out, sizeof out, "abcd", 3);
    CHECK(strcmp(out, "...") == 0);
    indigo_fit_text(out, sizeof out, "abc", 2);
    CHECK(out[0] == '\0');

    /* Cut only between UTF-8 characters. */
    indigo_fit_text(out, sizeof out, "abcd\xC3\xA9", 4);
    CHECK(strcmp(out, "a...") == 0);
    indigo_fit_text(out, sizeof out, "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 3);
    CHECK(strcmp(out, "...") == 0);

    /* Wide characters count as two units, as they do when wrapping. */
    indigo_fit_text(out, sizeof out,
                    "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", 5);
    CHECK(strcmp(out, "\xE6\x97\xA5...") == 0);

    /* A tiny destination still leaves a terminated string. */
    {
        char tiny[5];

        indigo_fit_text(tiny, sizeof tiny, "abcdef", 4);
        CHECK(strcmp(tiny, "a...") == 0);

        /* A character that does not fit ends the prefix; a later narrow one
         * must not jump the gap left by a wide one. */
        char narrow[4];

        indigo_fit_text(narrow, sizeof narrow, "a\xE6\x97\xA5" "b", 10);
        CHECK(strcmp(narrow, "a") == 0);
    }
}

/* Whether every sequence in `s` is complete. A cut through a CJK name leaves a
 * lead byte with no continuation bytes, which draws as a replacement glyph. */
static bool
utf8_complete(const char *s)
{
    const unsigned char *p = (const unsigned char *) s;

    while (*p) {
        unsigned n;

        if (*p < 0x80) {
            n = 1;
        } else if ((*p & 0xE0) == 0xC0) {
            n = 2;
        } else if ((*p & 0xF0) == 0xE0) {
            n = 3;
        } else if ((*p & 0xF8) == 0xF0) {
            n = 4;
        } else {
            return false;
        }
        for (unsigned i = 1; i < n; i++) {
            if ((p[i] & 0xC0) != 0x80) {
                return false;
            }
        }
        p += n;
    }
    return true;
}

static const indigo_cmd *
text_at(const indigo_canvas *c, float x, float y)
{
    for (unsigned i = 0; i < c->count; i++) {
        if (c->cmds[i].kind == INDIGO_CMD_TEXT && c->cmds[i].x == x &&
            c->cmds[i].y == y) {
            return &c->cmds[i];
        }
    }
    return NULL;
}

/* A name measured in bytes is not measured in pixels: thirty wide characters
 * are ninety bytes and twice the row they were cut for. Every header label
 * now ends inside the screen, between characters, and says it was cut. */
static void
test_long_utf8_labels_fit(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "hello");
    const char *long_handle =
        "a-very-long-handle-that-would-run-past-the-screen.example.social";
    char long_name[160];
    const indigo_cmd *cmd;

    long_name[0] = '\0';
    for (unsigned i = 0; i < 30; i++) {
        strcat(long_name, "\xE6\x97\xA5");
    }

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    indigo_copy_utf8(p.display_name, sizeof p.display_name, long_name);
    indigo_copy_utf8(p.handle, sizeof p.handle, long_handle);
    indigo_timeline_append(&app.timeline, &p);

    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!top.overflow);

    cmd = text_at(&top, 44, 56);
    CHECK(cmd != NULL);
    if (cmd) {
        const char *shown = indigo_canvas_cmd_text(&top, cmd);
        const size_t len = strlen(shown);

        CHECK(len > 3 && strcmp(shown + len - 3, "...") == 0);
        CHECK(utf8_complete(shown));
        CHECK(cmd->x + advance_count(shown) * INDIGO_CHAR_WIDTH * cmd->scale <=
              (float) INDIGO_TOP_WIDTH);
    }
    cmd = text_at(&top, 44, 80);
    CHECK(cmd != NULL);
    if (cmd) {
        const char *shown = indigo_canvas_cmd_text(&top, cmd);
        const size_t len = strlen(shown);

        CHECK(len > 3 && strcmp(shown + len - 3, "...") == 0);
        CHECK(utf8_complete(shown));
    }

    /* The profile header has its own width, and the same rule. */
    app.screen = INDIGO_SCREEN_PROFILE;
    app.profile.loaded = true;
    indigo_copy_utf8(app.profile.display_name, sizeof app.profile.display_name, long_name);
    indigo_copy_utf8(app.profile.handle, sizeof app.profile.handle, long_handle);
    indigo_layout_build(&app, &in, &top, &bottom);

    cmd = text_at(&top, 64, 44);
    CHECK(cmd != NULL);
    if (cmd) {
        const char *shown = indigo_canvas_cmd_text(&top, cmd);
        const size_t len = strlen(shown);

        CHECK(len > 3 && strcmp(shown + len - 3, "...") == 0);
        CHECK(utf8_complete(shown));
    }
}

static void
test_canvas_spans(void)
{
    indigo_canvas c;
    indigo_segment seg[2 * INDIGO_CANVAS_MAX_SPANS + 1];
    unsigned n;

    indigo_canvas_init(&c, 100, 50);
    CHECK(!indigo_canvas_span(&c, 0, 1, 7));
    indigo_canvas_text(&c, 0, 0, 1.0f, 1, "see example.com now");
    CHECK(indigo_canvas_span(&c, 4, 15, 2));
    n = indigo_canvas_segments(&c, &c.cmds[0], seg);
    CHECK(n == 3);
    CHECK(seg[0].start == 0 && seg[0].end == 4 && seg[0].color == 1);
    CHECK(seg[1].start == 4 && seg[1].end == 15 && seg[1].color == 2);
    CHECK(seg[2].start == 15 && seg[2].end == 19 && seg[2].color == 1);

    indigo_canvas_text(&c, 0, 0, 1.0f, 1, "plain");
    n = indigo_canvas_segments(&c, &c.cmds[1], seg);
    CHECK(n == 1 && seg[0].end == 5);

    /* A span at the very start and a second one are both honoured. */
    indigo_canvas_text(&c, 0, 0, 1.0f, 1, "@a and #b");
    CHECK(indigo_canvas_span(&c, 0, 2, 5));
    CHECK(indigo_canvas_span(&c, 7, 9, 6));
    n = indigo_canvas_segments(&c, &c.cmds[2], seg);
    CHECK(n == 3 && seg[2].color == 6 && seg[2].end == 9);
}

static void
test_home_requests(void)
{
    indigo_app *app = calloc(1, sizeof *app);
    indigo_input in = {0};
    indigo_post p;
    indigo_field f;

    indigo_app_init(app);
    indigo_app_sign_in_succeeded(app, "me.example");
    CHECK(indigo_app_take_request(app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);
    CHECK(app->timeline.loading);

    for (unsigned i = 0; i < 8; i++) {
        fake_post(&p, i);
        snprintf(p.cid, sizeof p.cid, "cid%u", i);
        indigo_timeline_append(&app->timeline, &p);
    }
    indigo_timeline_finish_fetch(&app->timeline, "next");

    /* Like, then a second press while pending does nothing. */
    in.like = true;
    indigo_app_update(app, &in);
    CHECK(app->request == INDIGO_REQUEST_LIKE);
    CHECK(strcmp(app->request_post_uri, app->timeline.posts[0].uri) == 0);
    CHECK(strcmp(app->request_post_cid, "cid0") == 0);
    CHECK(app->timeline.posts[0].like_pending);
    CHECK(indigo_app_take_request(app, &f) == INDIGO_REQUEST_LIKE);
    indigo_app_update(app, &in);
    CHECK(app->request == INDIGO_REQUEST_NONE);

    /* Once liked, the same button undoes it using the record URI. */
    indigo_timeline_set_like(&app->timeline, app->timeline.posts[0].uri, "at://like/1", false);
    indigo_app_update(app, &in);
    CHECK(app->request == INDIGO_REQUEST_UNLIKE);
    CHECK(strcmp(app->request_undo_uri, "at://like/1") == 0);
    indigo_app_take_request(app, &f);
    indigo_timeline_set_like(&app->timeline, app->timeline.posts[0].uri, "", false);

    in = (indigo_input) {0};
    in.repost = true;
    indigo_app_update(app, &in);
    CHECK(app->request == INDIGO_REQUEST_REPOST);
    indigo_app_take_request(app, &f);

    /* Moving near the end asks for the next page exactly once. */
    in = (indigo_input) {0};
    in.page_down = true;
    indigo_app_update(app, &in);
    indigo_app_update(app, &in);
    CHECK(app->timeline.selected == 6);
    CHECK(app->request == INDIGO_REQUEST_TIMELINE_MORE);
    CHECK(app->timeline.loading);
    indigo_app_take_request(app, &f);
    in = (indigo_input) {0};
    indigo_app_update(app, &in);
    CHECK(app->request == INDIGO_REQUEST_NONE);

    /* Tapping a row selects it. */
    indigo_timeline_finish_fetch(&app->timeline, "");
    in.touch_pressed = true;
    in.touch_x = 100;
    in.touch_y = (int) (indigo_layout_button_rect(INDIGO_ACTION_ROW1).y + 5);
    indigo_app_update(app, &in);
    CHECK(app->timeline.selected == app->timeline.scroll + 1);

    /* Signing out forgets the timeline. */
    indigo_app_signed_out(app, "Signed out.");
    CHECK(app->timeline.count == 0);
    free(app);
}

static void
test_facet_menu(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_menu menu;
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "hi");
    const char *text = "hi @alice.example.com and #cats see https://example.com/x";

    /* Facets come from the post with their targets; the labels are the text
     * the person can actually see in the post. */
    snprintf(p.text, sizeof p.text, "%s", text);
    p.facet_count = 3;
    p.facets[0] = (indigo_post_facet) {INDIGO_FACET_MENTION, 3, 21,
                                        "did:plc:alice0000000000000000000000"};
    p.facets[1] = (indigo_post_facet) {INDIGO_FACET_TAG, 26, 31, "cats"};
    p.facets[2] = (indigo_post_facet) {INDIGO_FACET_LINK, 36, 58, "https://example.com/x"};

    indigo_menu_build(&menu, &p, "me.example.com");
    /* Three facet targets, the three entries about the post, then the fourteen
     * app actions. */
    CHECK(menu.count == 26);
    CHECK(menu.items[0].kind == INDIGO_MENU_OPEN_MENTION);
    CHECK(strcmp(menu.items[0].label, "Profile: @alice.example.com") == 0);
    CHECK(strcmp(menu.items[0].payload, "did:plc:alice0000000000000000000000") == 0);
    CHECK(menu.items[1].kind == INDIGO_MENU_SHOW_TAG);
    CHECK(strcmp(menu.items[1].label, "Tag: #cats") == 0);
    CHECK(menu.items[2].kind == INDIGO_MENU_SHOW_LINK);
    CHECK(strcmp(menu.items[2].label, "Link: https://example.com/x") == 0);
    CHECK(menu.items[3].kind == INDIGO_MENU_LIKED_BY);
    CHECK(menu.items[4].kind == INDIGO_MENU_REPOSTED_BY);
    CHECK(menu.items[5].kind == INDIGO_MENU_BOOKMARK);
    CHECK(strcmp(menu.post_uri, p.uri) == 0);
    CHECK(menu.items[7].kind == INDIGO_MENU_COMPOSE);
    CHECK(menu.items[25].kind == INDIGO_MENU_CLOSE);
    CHECK(indigo_menu_show_link(&menu, menu.items[2].payload));
    CHECK(menu.showing_link);
    CHECK(strcmp(menu.link_url, "https://example.com/x") == 0);
    CHECK(menu.qr_size >= 21 && menu.qr_size <= WF_QR_MAX_SIZE);
    CHECK(menu.qr[0] == 1 && menu.qr[6] == 1 && menu.qr[6 * menu.qr_size] == 1);
    CHECK(menu.qr[menu.qr_size + 1] == 0);
    CHECK(!indigo_menu_show_link(&menu, "not a URL"));
    CHECK(menu.qr_size == 0);

    /* Choosing a mention opens that person's profile by did. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    indigo_app_sign_in_succeeded(&app, "me.example.com");
    indigo_timeline_append(&app.timeline, &p);
    /* Signing in asks for the first page; take it so the menu is free. */
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);
    {
        indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_MENU);

        in.touch_pressed = true;
        in.touch_x = (int) (r.x + 4);
        in.touch_y = (int) (r.y + 4);
    }
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.count == 26);
    CHECK(app.menu.items[25].kind == INDIGO_MENU_CLOSE);

    /* A link opens a QR view within the menu; Back returns to the menu rows. */
    app.menu.selected = 2;
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU && app.menu.showing_link);
    CHECK(app.menu.qr_size > 0);
    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU && !app.menu.showing_link);

    app.menu.selected = 0;
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_PROFILE);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_PROFILE);
    CHECK(strcmp(app.request_post_uri, "did:plc:alice0000000000000000000000") == 0);
}

/* "Who liked this" and "Who reposted this": the menu opens a people list
 * keyed by the post's URI, which is longer than a handle and must arrive whole. */
static void
test_liked_by_from_the_menu(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_post p = make_post("at://did:plc:alice0000000000000000000000/app.bsky.feed.post/3kabc", "hi");
    indigo_request_kind k;
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    indigo_app_sign_in_succeeded(&app, "me.example.com");
    indigo_timeline_append(&app.timeline, &p);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);
    {
        indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_MENU);

        in.touch_pressed = true;
        in.touch_x = (int) (r.x + 4);
        in.touch_y = (int) (r.y + 4);
    }
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.items[0].kind == INDIGO_MENU_LIKED_BY);

    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_LIKED_BY);
    CHECK(strcmp(indigo_search_title(&app.search), "Liked by") == 0);
    k = indigo_app_take_request(&app, &f);
    CHECK(k == INDIGO_REQUEST_PEOPLE);
    CHECK(app.request_people == INDIGO_SEARCH_LIKED_BY);
    CHECK(strcmp(app.request_subject, p.uri) == 0); /* whole, not truncated */

    /* B returns to the timeline the post is on, not past it. */
    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_HOME);
}

static void
test_report_flow(void)
{
    indigo_menu menu;
    indigo_post p = make_post("at://did:plc:alice/app.bsky.feed.post/3k", "hello");
    char did[INDIGO_PROFILE_DID_MAX];
    int report_post = -1, report_account = -1;

    /* The reasons are the standard type NSIDs, and an unknown string is not
     * accepted as one. */
    CHECK(indigo_report_reason_count() == 6);
    CHECK(strcmp(indigo_report_reason_type(0),
                 "com.atproto.moderation.defs#reasonSpam") == 0);
    CHECK(strcmp(indigo_report_reason_type(5),
                 "com.atproto.moderation.defs#reasonOther") == 0);
    CHECK(indigo_report_reason_known(indigo_report_reason_type(2)));
    CHECK(!indigo_report_reason_known("com.atproto.moderation.defs#reasonBogus"));
    CHECK(!indigo_report_reason_known(NULL));

    /* A post's authority is the account report's DID. */
    CHECK(indigo_report_author_did(p.uri, did, sizeof did));
    CHECK(strcmp(did, "did:plc:alice") == 0);
    did[0] = '\0';
    CHECK(!indigo_report_author_did("https://example.com/x", did, sizeof did));
    CHECK(!indigo_report_author_did("at://alice.example/x", did, sizeof did));
    CHECK(did[0] == '\0');

    /* A post by someone else offers both report targets. */
    p.handle[0] = '\0';
    indigo_copy_utf8(p.handle, sizeof p.handle, "alice.example");
    indigo_menu_build(&menu, &p, "me.example");
    CHECK(menu.count == 24);
    for (unsigned i = 0; i < menu.count; i++) {
        if (menu.items[i].kind == INDIGO_MENU_REPORT_POST) {
            report_post = (int) i;
        }
        if (menu.items[i].kind == INDIGO_MENU_REPORT_ACCOUNT) {
            report_account = (int) i;
        }
    }
    CHECK(report_post >= 0 && report_account == report_post + 1);
    CHECK(strcmp(menu.post_uri, p.uri) == 0);
    CHECK(strcmp(menu.post_cid, p.cid) == 0);
    CHECK(strcmp(menu.report_did, "did:plc:alice") == 0);

    /* The reason picker replaces the rows without losing the target, and the
     * confirmation names the action before anything is sent. */
    CHECK(indigo_menu_show_report_reasons(&menu, false));
    CHECK(menu.count == 7);
    CHECK(menu.items[0].kind == INDIGO_MENU_REPORT_REASON);
    CHECK(menu.items[6].kind == INDIGO_MENU_REPORT_CANCEL);
    indigo_copy_utf8(menu.report_reason, sizeof menu.report_reason,
                     menu.items[0].payload);
    CHECK(indigo_menu_show_report_confirm(&menu));
    CHECK(menu.count == 2);
    CHECK(menu.items[0].kind == INDIGO_MENU_REPORT_SEND);
    CHECK(menu.items[1].kind == INDIGO_MENU_REPORT_CANCEL);
    CHECK(strcmp(menu.title, "Send report?") == 0);

    /* Your own post has neither report entry. */
    indigo_copy_utf8(p.handle, sizeof p.handle, "me.example");
    indigo_menu_build(&menu, &p, "me.example");
    CHECK(menu.count == 22);
    for (unsigned i = 0; i < menu.count; i++) {
        CHECK(menu.items[i].kind != INDIGO_MENU_REPORT_POST);
        CHECK(menu.items[i].kind != INDIGO_MENU_REPORT_ACCOUNT);
    }
}

static void
test_facet_menu_edges(void)
{
    indigo_menu menu;
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "hi");

    /* A facet with no target is not offered: nothing could be opened. */
    snprintf(p.text, sizeof p.text, "%s", "hello @nobody.example.com");
    p.facet_count = 1;
    p.facets[0] = (indigo_post_facet) {INDIGO_FACET_MENTION, 6, 27, ""};
    indigo_menu_build(&menu, &p, "me.example.com");
    CHECK(menu.count == 23);
    CHECK(menu.items[0].kind == INDIGO_MENU_LIKED_BY);
    CHECK(menu.items[4].kind == INDIGO_MENU_COMPOSE);

    /* Byte ranges past the end of the text are ignored, not read out of
     * bounds. */
    p.facets[0] = (indigo_post_facet) {INDIGO_FACET_LINK, 400, 900, "https://example.com"};
    p.text[sizeof p.text - 1] = '\0';
    indigo_menu_build(&menu, &p, "me.example.com");
    CHECK(menu.count == 23);

    /* An empty account does not claim to know whose profile it is. */
    indigo_menu_build(&menu, NULL, "");
    CHECK(menu.count == 19);
    CHECK(strcmp(menu.items[12].label, "Your profile") == 0);
    CHECK(strcmp(menu.items[4].payload, "") == 0);

    /* More items than rows: the selection scrolls and stays in the window. */
    {
        indigo_post big = make_post("at://a/app.bsky.feed.post/2", "x");
        char text[INDIGO_POST_TEXT_MAX];
        size_t n = 0;

        big.text[0] = '\0';
        big.facet_count = 0;
        for (unsigned i = 0; i < INDIGO_POST_FACETS_MAX; i++) {
            int w = snprintf(text + n, sizeof text - n, "#tag%d ", i);

            if (w < 0 || (size_t) w >= sizeof text - n) {
                break;
            }
            n += (size_t) w;
            big.facets[big.facet_count] = (indigo_post_facet) {
                INDIGO_FACET_TAG, (unsigned) n - 5, (unsigned) n - 1, "tag"};
            big.facet_count++;
        }
        indigo_copy_utf8(big.text, sizeof big.text, text);

        indigo_menu_build(&menu, &big, "me.example.com");
        /* Eight facets, the three post actions, and every app action. */
        CHECK(menu.count == INDIGO_POST_FACETS_MAX + 23);
        CHECK(menu.count <= INDIGO_MENU_MAX);
        CHECK(menu.scroll == 0);

        /* Rows outside the count are empty rather than stale. */
        CHECK(indigo_menu_row(&menu, INDIGO_MENU_ROWS - 1, INDIGO_MENU_ROWS) != NULL);

        for (unsigned i = 0; i < INDIGO_MENU_ROWS; i++) {
            CHECK(indigo_menu_move(&menu, 1, INDIGO_MENU_ROWS));
        }
        CHECK(menu.selected == INDIGO_MENU_ROWS);
        CHECK(menu.scroll == 1);
        CHECK(indigo_menu_row(&menu, 0, INDIGO_MENU_ROWS) == &menu.items[1]);

        /* The selection stops at the last item instead of running off. */
        for (unsigned i = 0; i < INDIGO_MENU_MAX; i++) {
            indigo_menu_move(&menu, 1, INDIGO_MENU_ROWS);
        }
        CHECK(menu.selected == menu.count - 1);
        CHECK(menu.scroll + INDIGO_MENU_ROWS <= menu.count);
        CHECK(!indigo_menu_move(&menu, 1, INDIGO_MENU_ROWS));
    }
}

static void
test_menu_rows_on_screen(void)
{
    indigo_menu menu;

    indigo_menu_build(&menu, NULL, "me.example.com");

    /* Visible rows stay on the bottom screen, spaced apart, and the whole
     * menu fits under its header. */
    for (unsigned i = 0; i < INDIGO_MENU_ROWS; i++) {
        indigo_rect r = indigo_layout_button_rect((indigo_action) (INDIGO_ACTION_MENU0 + i));

        CHECK(r.x >= 0 && r.x + r.w <= INDIGO_BOTTOM_WIDTH);
        CHECK(r.y + r.h <= INDIGO_BOTTOM_HEIGHT);
        CHECK(r.h >= 34.0f);
        if (i > 0) {
            indigo_rect p = indigo_layout_button_rect((indigo_action) (INDIGO_ACTION_MENU0 + i - 1));

            CHECK(r.y - (p.y + p.h) >= 4.0f);
        }
    }
    /* INDIGO_ACTION_MENU4 is the last row the layout knows about. */
    CHECK(INDIGO_ACTION_MENU0 + INDIGO_MENU_ROWS - 1 == INDIGO_ACTION_MENU4);
}

/* A facet label is made from the post's own text, so it can be much wider than
 * a menu row. It must be ellipsized inside the row, not clipped at the screen
 * edge; opening the item still shows the whole target. */
static void
test_menu_label_stays_in_its_row(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    bool found = false;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_MENU;
    app.menu.count = 1;
    app.menu.selected = 0;
    app.menu.scroll = 0;
    indigo_copy_utf8(app.menu.title, sizeof app.menu.title, "Menu");
    app.menu.items[0].kind = INDIGO_MENU_SHOW_LINK;
    indigo_copy_utf8(app.menu.items[0].label, sizeof app.menu.items[0].label,
                     "Link: en.wikipedia.org/wiki/Liger");

    indigo_layout_build(&app, &in, &top, &bottom);
    for (unsigned i = 0; i < bottom.count; i++) {
        const indigo_cmd *cmd = &bottom.cmds[i];
        const char *text;
        float width;

        if (cmd->kind != INDIGO_CMD_TEXT) {
            continue;
        }
        text = indigo_canvas_cmd_text(&bottom, cmd);
        if (strncmp(text, "Link:", 5) != 0) {
            continue;
        }
        found = true;
        width = (float) advance_count(text) * INDIGO_CHAR_WIDTH * cmd->scale;
        CHECK(cmd->x >= MENU_X + 14);
        CHECK(cmd->x + width <= MENU_X + MENU_W - 14 + 0.01f);
        CHECK(strstr(text, "...") != NULL);
    }
    CHECK(found);
}

/* The sign-in fields hold a service URL, handle or password, all of which can
 * be longer than the row. The visible value has to stay inside its box; the
 * full value is still what the keyboard edits. */
static void
test_field_value_stays_in_its_row(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_FIELD_HANDLE);
    bool found = false;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_SIGNIN;
    memset(app.signin.handle, 'a', sizeof app.signin.handle - 1);
    app.signin.handle[sizeof app.signin.handle - 1] = '\0';

    indigo_layout_build(&app, &in, &top, &bottom);
    for (unsigned i = 0; i < bottom.count; i++) {
        const indigo_cmd *cmd = &bottom.cmds[i];
        const char *text;
        float width;

        if (cmd->kind != INDIGO_CMD_TEXT || cmd->x != r.x + 8 ||
            cmd->y != r.y + 16) {
            continue;
        }
        text = indigo_canvas_cmd_text(&bottom, cmd);
        if (text[0] != 'a') {
            continue;
        }
        found = true;
        width = (float) advance_count(text) * INDIGO_CHAR_WIDTH * cmd->scale;
        CHECK(cmd->x + width <= r.x + r.w - 8 + 0.01f);
        CHECK(strstr(text, "...") != NULL);
    }
    CHECK(found);
}

/* Which button glyphs a text command mentions. Hints are written either as
 * "B  Back" in a title bar or "B Back" on a pill, so split on spaces. */
static void
collect_glyphs(const indigo_canvas *c, bool *seen)
{
    static const char *const glyphs[] = {"A", "B", "X", "Y", "R", "SEL", "START"};

    for (unsigned i = 0; i < c->count; i++) {
        const indigo_cmd *cmd = &c->cmds[i];
        const char *p;
        char word[16];

        if (cmd->kind != INDIGO_CMD_TEXT) {
            continue;
        }
        p = indigo_canvas_cmd_text(c, cmd);
        for (const char *at = p;; at++) {
            unsigned n = 0;

            while (*at && *at != ' ' && n + 1 < sizeof word) {
                word[n++] = *at++;
            }
            word[n] = '\0';
            if (*at && *at == ' ') {
                at++;
            }
            for (unsigned g = 0; g < sizeof glyphs / sizeof glyphs[0]; g++) {
                if (n && strcmp(word, glyphs[g]) == 0) {
                    seen[g] = true;
                }
            }
            if (!*at) {
                break;
            }
        }
    }
}

/* A control is hinted once: the bottom pills name the list actions, and the
 * title bar only what they cannot. Repeating a glyph would be a second hint
 * for the same control. */
static void
check_hints_once(const indigo_app *app, const indigo_input *in, unsigned screen)
{
    indigo_canvas top;
    indigo_canvas bottom;
    bool on_top[7] = {false};
    bool on_bottom[7] = {false};

    indigo_layout_build(app, in, &top, &bottom);
    if (top.overflow || bottom.overflow) {
        s_checks++;
        s_failures++;
        fprintf(stderr, "%s:%d: display list full on screen %u\n", __FILE__, __LINE__,
                screen);
        return;
    }
    collect_glyphs(&top, on_top);
    collect_glyphs(&bottom, on_bottom);
    for (unsigned g = 0; g < sizeof on_top / sizeof on_top[0]; g++) {
        if (on_top[g] && on_bottom[g]) {
            s_checks++;
            s_failures++;
            fprintf(stderr, "%s:%d: screen %u hints one control twice\n", __FILE__,
                    __LINE__, screen);
        }
    }
}

static void
test_no_duplicate_back_hints(void)
{
    static const indigo_screen screens[] = {
        INDIGO_SCREEN_SIGNIN,  INDIGO_SCREEN_HOME,       INDIGO_SCREEN_THREAD,
        INDIGO_SCREEN_PROFILE, INDIGO_SCREEN_NOTIFICATIONS, INDIGO_SCREEN_MENU,
        INDIGO_SCREEN_COMPOSE, INDIGO_SCREEN_SEARCH,     INDIGO_SCREEN_SETTINGS,
        INDIGO_SCREEN_UPDATE};
    static indigo_app app;
    indigo_input in = {0};

    indigo_app_init(&app);
    for (unsigned s = 0; s < sizeof screens / sizeof screens[0]; s++) {
        app.screen = screens[s];
        check_hints_once(&app, &in, s);
    }
    /* A feed view is the one screen whose title is a name a person chose, and
     * its B leaves for the picker rather than the menu. */
    indigo_copy_utf8(app.feed_uri, sizeof app.feed_uri,
                     "at://did:plc:example/app.bsky.feed.xyz");
    indigo_copy_utf8(app.feed_name, sizeof app.feed_name, "Quiet posters");
    check_hints_once(&app, &in, INDIGO_SCREEN_HOME);
}

/* Nothing drawn may run off the edge of its screen: the 3DS cannot scroll a
 * status line back into view. Uses the same nominal character width the
 * layout wraps with, so it is a close bound rather than pixel truth. */
static void
check_text_on_screen(const indigo_app *app, const indigo_input *in, unsigned screen)
{
    indigo_canvas top;
    indigo_canvas bottom;
    const indigo_canvas *both[2];

    indigo_layout_build(app, in, &top, &bottom);
    both[0] = &top;
    both[1] = &bottom;
    for (int k = 0; k < 2; k++) {
        for (unsigned i = 0; i < both[k]->count; i++) {
            const indigo_cmd *cmd = &both[k]->cmds[i];
            float width;

            if (cmd->kind != INDIGO_CMD_TEXT) {
                continue;
            }
            width = (float) strlen(indigo_canvas_cmd_text(both[k], cmd)) *
                    INDIGO_CHAR_WIDTH * cmd->scale;
            s_checks++;
            if (cmd->x < 0.0f || cmd->y < 0.0f ||
                cmd->x + width > (float) both[k]->width ||
                cmd->y + INDIGO_CHAR_WIDTH * cmd->scale > (float) both[k]->height) {
                s_failures++;
                fprintf(stderr,
                        "%s:%d: text off screen on screen %u: x=%.1f y=%.1f w=%.1f "
                        "canvas=%dx%d |%s|\n",
                        __FILE__, __LINE__, screen, cmd->x, cmd->y, width,
                        both[k]->width, both[k]->height,
                        indigo_canvas_cmd_text(both[k], cmd));
            }
        }
    }
}

/* Shapes have to stay on screen too, and an image is the first thing Indigo
 * draws that is not text or a rect: an avatar can hang off the edge of a row
 * and nothing else in the layout would notice. */
static void
check_shapes_on_screen(const indigo_app *app, const indigo_input *in, unsigned screen)
{
    indigo_canvas top;
    indigo_canvas bottom;
    const indigo_canvas *both[2];

    indigo_layout_build(app, in, &top, &bottom);
    both[0] = &top;
    both[1] = &bottom;
    for (int k = 0; k < 2; k++) {
        for (unsigned i = 0; i < both[k]->count; i++) {
            const indigo_cmd *cmd = &both[k]->cmds[i];

            if (cmd->kind != INDIGO_CMD_IMAGE && cmd->kind != INDIGO_CMD_RECT) {
                continue;
            }
            s_checks++;
            if (cmd->x < 0.0f || cmd->y < 0.0f || cmd->w <= 0.0f || cmd->h <= 0.0f ||
                cmd->x + cmd->w > (float) both[k]->width ||
                cmd->y + cmd->h > (float) both[k]->height) {
                s_failures++;
                fprintf(stderr,
                        "%s:%d: shape off screen on screen %u: kind=%u x=%.1f y=%.1f "
                        "w=%.1f h=%.1f canvas=%dx%d\n",
                        __FILE__, __LINE__, screen, (unsigned) cmd->kind, cmd->x, cmd->y,
                        cmd->w, cmd->h, both[k]->width, both[k]->height);
            }
        }
    }
}

/* The image box of a post: what was drawn, where, and whether the box is the
 * shape the server said it was. A 4:3 photo drawn square is as wrong as one
 * drawn off the screen, and neither shows up in a text snapshot. */
static const indigo_cmd *
find_image(const indigo_canvas *c, const char *url)
{
    for (unsigned i = 0; i < c->count; i++) {
        if (c->cmds[i].kind == INDIGO_CMD_IMAGE &&
            strcmp(c->images[c->cmds[i].image_index].url, url) == 0) {
            return &c->cmds[i];
        }
    }
    return NULL;
}

/* Whether any text command on this canvas contains `needle`. */
static bool
text_has(const indigo_canvas *c, const char *needle)
{
    for (unsigned i = 0; i < c->count; i++) {
        const indigo_cmd *cmd = &c->cmds[i];

        if (cmd->kind != INDIGO_CMD_TEXT) {
            continue;
        }
        if (strstr(c->text + cmd->text_offset, needle)) {
            return true;
        }
    }
    return false;
}

/* How many text commands a screen drew. Every screen is expected to use both
 * displays: the top to read, the bottom to choose and act. */
static unsigned
text_commands(const indigo_canvas *c)
{
    unsigned n = 0;

    for (unsigned i = 0; i < c->count; i++) {
        if (c->cmds[i].kind == INDIGO_CMD_TEXT) {
            n++;
        }
    }
    return n;
}

static bool
has_text_colour(const indigo_canvas *c, uint32_t colour)
{
    for (unsigned i = 0; i < c->count; i++) {
        if (c->cmds[i].kind == INDIGO_CMD_TEXT && c->cmds[i].color == colour) {
            return true;
        }
    }
    return false;
}

static bool
has_rect_colour(const indigo_canvas *c, uint32_t colour)
{
    for (unsigned i = 0; i < c->count; i++) {
        if (c->cmds[i].kind == INDIGO_CMD_RECT && c->cmds[i].color == colour) {
            return true;
        }
    }
    return false;
}

/* How many lines of text the layout gave the post. The block is identified by
 * its own geometry rather than by a marker: the post's text is the only text at
 * the text column, at the post's scale, above the counters. A link card's title
 * is at a different inset and a card's own band. */
static unsigned
post_text_lines(const indigo_canvas *c)
{
    unsigned n = 0;

    for (unsigned i = 0; i < c->count; i++) {
        const indigo_cmd *cmd = &c->cmds[i];

        if (cmd->kind == INDIGO_CMD_TEXT && cmd->x == 18.0f && cmd->scale > 0.59f &&
            cmd->scale < 0.61f && cmd->y >= 90.0f && cmd->y < 200.0f) {
            n++;
        }
    }
    return n;
}

static void
test_layout_draws_post_images(void)
{
    static const char *const thumb =
        "https://cdn.example/img/feed_thumbnail/plain/did:plc:one/a@jpeg";
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_post *p;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    app.timeline.count = 1;
    p = &app.timeline.posts[0];
    indigo_copy_utf8(p->text, sizeof p->text,
                     "Look at this. It is a photograph of a bridge, taken from "
                     "the towpath, on a day when the light was doing something "
                     "interesting to the water.");
    indigo_copy_utf8(p->embed_note, sizeof p->embed_note, "[1 image]");
    indigo_copy_utf8(p->embed_thumb, sizeof p->embed_thumb, thumb);
    p->embed_kind = INDIGO_EMBED_IMAGE;
    p->embed_w = 4;
    p->embed_h = 3;

    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!top.overflow && !bottom.overflow);
    {
        const indigo_cmd *img = find_image(&top, thumb);

        CHECK(img != NULL);
        if (img) {
            /* The declared shape, inside the band, and no taller than the band
             * whatever the ratio says. */
            CHECK(fabsf(img->w - 74.67f) < 0.51f && fabsf(img->h - 56.0f) < 0.51f);
            CHECK(img->y >= 128.0f && img->y + img->h <= 194.0f);
            CHECK(img->x >= 0.0f && img->x + img->w <= (float) top.width);
            /* Centred in the band: equal space either side. */
            CHECK(fabsf(img->x - 18.0f - ((364.0f - img->w) / 2.0f)) < 0.51f);
            /* Requested at the size it is drawn at, so an avatar-sized decode
             * is not what a full box costs. */
            CHECK(fabsf((float) (img->w > img->h ? img->w : img->h) - 74.67f) < 0.51f);
        }
        /* The one-line note says less than the picture does, so a post whose
         * embed is drawn does not also print it. */
        CHECK(!text_has(&top, "[1 image]"));
                /* An image costs the post three of its five lines of text. */
        CHECK(post_text_lines(&top) == 2);
    }

    /* Portrait, square, and a wide panorama: each is fitted, none is stretched. */
    static const struct {
        unsigned w;
        unsigned h;
    } shapes[] = {{3, 4}, {1, 1}, {16, 9}, {9, 16}, {3, 1}, {1, 3}};
    for (unsigned i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
        const indigo_cmd *img;

        p->embed_w = (unsigned char) shapes[i].w;
        p->embed_h = (unsigned char) shapes[i].h;
        indigo_layout_build(&app, &in, &top, &bottom);
        img = find_image(&top, thumb);
        CHECK(img != NULL);
        if (!img) {
            continue;
        }
        /* The drawn ratio is the declared one to within a pixel of rounding,
         * and the box is inside the band whichever way it faces. */
        CHECK(fabsf(img->w / img->h - (float) shapes[i].w / (float) shapes[i].h) <
              0.06f);
        CHECK(img->h <= 60.51f && img->w <= 364.51f);
        CHECK(img->y >= 128.0f && img->y + img->h <= 194.0f);
        CHECK(img->x >= 17.0f && img->x + img->w <= 383.0f);
    }

    /* No declared ratio: a square, which is the assumption that distorts least
     * when the server says nothing at all. */
    p->embed_w = 0;
    p->embed_h = 0;
    indigo_layout_build(&app, &in, &top, &bottom);
    {
        const indigo_cmd *img = find_image(&top, thumb);

        CHECK(img != NULL);
        CHECK(img && fabsf(img->w - 56.0f) < 0.51f && fabsf(img->h - 56.0f) < 0.51f);
    }

    /* Four images, one drawn: the count is stated rather than implied. */
    p->embed_w = 4;
    p->embed_h = 3;
    p->embed_count = 4;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "+3 more"));
    p->embed_count = 1;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!text_has(&top, "more"));

    /* An image the view could not give a URL for is not drawn: the note says
     * the post has an image, which is true, and the box would be a lie. The
     * text then gets its lines back, because nothing was drawn in their place. */
    p->embed_thumb[0] = '\0';
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(find_image(&top, thumb) == NULL);
    CHECK(top.image_count == 0);
    CHECK(text_has(&top, "[1 image]"));
    {
        unsigned full = post_text_lines(&top);

        CHECK(full > 2);
        CHECK(full <= 5);
    }
}

/* A video is drawn as its poster frame with a line saying it cannot play, and
 * the line sits under the poster rather than on it. */
static void
test_layout_draws_video_poster(void)
{
    static const char *const poster = "https://video.example/hls/did:plc:one/c/thumbnail.jpg";
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_post *p;
    const indigo_cmd *img;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    app.timeline.count = 1;
    p = &app.timeline.posts[0];
    indigo_copy_utf8(p->text, sizeof p->text, "Watch this.");
    indigo_copy_utf8(p->embed_note, sizeof p->embed_note, "[video]");
    indigo_copy_utf8(p->embed_thumb, sizeof p->embed_thumb, poster);
    p->embed_kind = INDIGO_EMBED_VIDEO;
    p->embed_w = 16;
    p->embed_h = 9;

    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!top.overflow);
    img = find_image(&top, poster);
    CHECK(img != NULL);
    CHECK(text_has(&top, "can't play"));
    CHECK(!text_has(&top, "[video]"));
    for (unsigned i = 0; i < top.count && img; i++) {
        if (top.cmds[i].kind == INDIGO_CMD_TEXT &&
            strstr(top.text + top.cmds[i].text_offset, "can't play")) {
            CHECK(top.cmds[i].y >= img->y + img->h);
        }
    }

    /* The playlist's length joins the label, and the label stays above the
     * poster the same way. */
    indigo_copy_utf8(p->embed_thumb, sizeof p->embed_thumb, poster);
    indigo_copy_utf8(p->embed_duration, sizeof p->embed_duration, "1:23");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!top.overflow);
    CHECK(text_has(&top, "Video 1:23: it can't play on the 3DS"));
    img = find_image(&top, poster);
    CHECK(img != NULL);
    for (unsigned i = 0; i < top.count && img; i++) {
        if (top.cmds[i].kind == INDIGO_CMD_TEXT &&
            strstr(top.text + top.cmds[i].text_offset, "1:23")) {
            CHECK(top.cmds[i].y >= img->y + img->h);
        }
    }

    /* No poster URL, nothing to draw: the one-line note stands in for it. */
    p->embed_thumb[0] = '\0';
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "[video]"));
}

/* The playlist body is the only place a video's length is available. The
 * parser is Wolfram's and tested there; this covers Indigo's formatter and the
 * master-playlist rule, without a network. */
static void
test_video_duration(void)
{
    static const char *const master =
        "#EXTM3U\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=2000000,RESOLUTION=1280x720\nhigh/index.m3u8\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=800000,RESOLUTION=640x360\nlow/index.m3u8\n";
    static const char *const master_url = "https://video.test/pl/master.m3u8";
    char out[INDIGO_VIDEO_DURATION_TEXT_MAX];
    char variant[INDIGO_VIDEO_PLAYLIST_MAX];

    CHECK(indigo_video_duration_format(0.0, out, sizeof out));
    CHECK(strcmp(out, "0:00") == 0);
    CHECK(indigo_video_duration_format(83.4, out, sizeof out));
    CHECK(strcmp(out, "1:23") == 0);
    CHECK(indigo_video_duration_format(3723.0, out, sizeof out));
    CHECK(strcmp(out, "1:02:03") == 0);
    CHECK(!indigo_video_duration_format(-1.0, out, sizeof out));
    CHECK(out[0] == '\0');
    CHECK(!indigo_video_duration_format(NAN, out, sizeof out));
    CHECK(!indigo_video_duration_format(83.0, out, 3));
    CHECK(out[0] == '\0');

    CHECK(indigo_video_master_variant(master, strlen(master), master_url,
                                      variant, sizeof variant));
    CHECK(strcmp(variant, "https://video.test/pl/low/index.m3u8") == 0);
    CHECK(indigo_video_master_variant("#EXT-X-STREAM-INF:BANDWIDTH=1\n/root/a.m3u8\n",
                                      42, "https://video.test/pl/master.m3u8",
                                      variant, sizeof variant));
    CHECK(strcmp(variant, "https://video.test/root/a.m3u8") == 0);
    CHECK(!indigo_video_master_variant("#EXTM3U\n#EXTINF:1,\na.ts\n", 22,
                                       master_url, variant, sizeof variant));
}

static void
test_layout_draws_link_cards(void)
{
    static const char *const card_thumb =
        "https://cdn.example/img/feed_thumbnail/plain/did:plc:one/card@jpeg";
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_post *p;
    unsigned rects;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    app.timeline.count = 1;
    p = &app.timeline.posts[0];
    indigo_copy_utf8(p->text, sizeof p->text, "Worth reading, and long enough that the "
                                             "text wants more than the two lines an "
                                             "embed leaves it.");
    indigo_copy_utf8(p->embed_note, sizeof p->embed_note, "Link: A very long title");
    indigo_copy_utf8(p->embed_title, sizeof p->embed_title,
                     "The Bridges of the Tyne, one at a time");
    indigo_copy_utf8(p->embed_uri, sizeof p->embed_uri,
                     "https://example.com/bridges");
    p->embed_kind = INDIGO_EMBED_LINK;

    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!top.overflow);
    CHECK(text_has(&top, "Bridges of the Tyne"));
    CHECK(text_has(&top, "example.com/bridges"));
    CHECK(!text_has(&top, "[Link:"));
    /* A card is a surface, so it is drawn as a rect where an image would be
     * drawn as an image. */
    rects = 0;
    for (unsigned i = 0; i < top.count; i++) {
        if (top.cmds[i].kind == INDIGO_CMD_RECT && top.cmds[i].y > 100.0f &&
            top.cmds[i].w > 300.0f) {
            rects++;
        }
    }
    CHECK(rects == 1);
    CHECK(top.image_count == 0);
    CHECK(post_text_lines(&top) == 2);
    /* The card's text and its URI both stay inside the card. */
    for (unsigned i = 0; i < top.count; i++) {
        const indigo_cmd *cmd = &top.cmds[i];

        if (cmd->kind == INDIGO_CMD_TEXT && cmd->y > 120.0f && cmd->y < 195.0f) {
            CHECK(cmd->x >= 18.0f);
            CHECK(cmd->x + cmd->w <= 382.0f);
        }
    }

    /* With a thumbnail the card shows it, and gives the title less width so
     * the two cannot collide. */
    unsigned title_w_with = 0;
    for (unsigned i = 0; i < top.count; i++) {
        if (top.cmds[i].kind == INDIGO_CMD_TEXT && strstr(top.text + top.cmds[i].text_offset,
                                                          "Bridges")) {
            title_w_with = (unsigned) (top.cmds[i].x + top.cmds[i].w);
        }
    }
    indigo_copy_utf8(p->embed_thumb, sizeof p->embed_thumb, card_thumb);
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(find_image(&top, card_thumb) != NULL);
    CHECK(text_has(&top, "Bridges"));
    {
        unsigned title_w_without = 0;

        for (unsigned i = 0; i < top.count; i++) {
            if (top.cmds[i].kind == INDIGO_CMD_TEXT &&
                strstr(top.text + top.cmds[i].text_offset, "Bridges")) {
                title_w_without = (unsigned) (top.cmds[i].x + top.cmds[i].w);
            }
        }
        CHECK(title_w_without > 0 && title_w_with > 0);
        /* The image is to the right of every line of title, and the title is
         * to the left of it: they do not overlap. */
        CHECK(title_w_without <= 322);
    }

    /* A link card with no title draws the URI as its title rather than an
     * empty card. */
    p->embed_thumb[0] = '\0';
    p->embed_title[0] = '\0';
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "example.com/bridges"));

    /* A card with no URI is not a card: it falls back to the note. */
    p->embed_uri[0] = '\0';
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!text_has(&top, "bridges"));
    CHECK(text_has(&top, "Link: A very long title"));
    CHECK(post_text_lines(&top) > 2);
}

/* Alt text is carried on the post and drawn only when the setting is on. It
 * takes the lines it needs out of the bottom of the band, so the picture gets
 * what is left -- and never nothing. */
/* The text-size setting scales the post body and nothing else, keeps the block
 * inside the vertical budget the embed band is positioned against, and leaves
 * the default exactly as it was. */
static void
test_layout_text_scale(void)
{
    static const unsigned scales[] = {INDIGO_TEXT_SCALE_SMALL, INDIGO_TEXT_SCALE_NORMAL,
                                      INDIGO_TEXT_SCALE_LARGE};
    static const char *const body =
        "word word word word word word word word word word word word word word "
        "word word word word word word word word word word word word word word "
        "word word word word word word word word word word word word word word "
        "word word word word word word word word word word word word word word "
        "word word word word word word word word word word word word word word "
        "word word word word word word word word word word word word word word "
        "word word word word word word word word word word word word word word";
    float first_scale[3] = {0};
    unsigned lines[3] = {0};

    for (unsigned k = 0; k < 3; k++) {
        static indigo_app app;
        indigo_input in = {0};
        indigo_canvas top;
        indigo_canvas bottom;

        indigo_app_init(&app);
        app.screen = INDIGO_SCREEN_HOME;
        app.timeline.count = 1;
        indigo_copy_utf8(app.timeline.posts[0].text, sizeof app.timeline.posts[0].text,
                         body);
        app.settings.text_scale = (indigo_text_scale) scales[k];
        indigo_layout_build(&app, &in, &top, &bottom);
        for (unsigned i = 0; i < top.count; i++) {
            const indigo_cmd *cmd = &top.cmds[i];

            if (cmd->kind == INDIGO_CMD_TEXT && strstr(top.text + cmd->text_offset, "word")) {
                if (lines[k]++ == 0) {
                    first_scale[k] = cmd->scale;
                }
                /* Never past the five-line block's bottom edge. */
                CHECK(cmd->y + cmd->h <= 98.0f + 5.0f * 19.0f + 1.0f);
            }
        }
    }
    CHECK(first_scale[0] < first_scale[1]);
    CHECK(first_scale[1] < first_scale[2]);
    CHECK(first_scale[1] > 0.599f && first_scale[1] < 0.601f); /* default unchanged */
    CHECK(lines[1] == 5);
    CHECK(lines[2] >= 1 && lines[2] <= lines[1]);
}

static void
test_layout_draws_alt_text(void)
{
    static const char *const thumb =
        "https://cdn.example/img/feed_thumbnail/plain/did:plc:one/a@jpeg";
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_post *p;
    float full_h;
    float alt_h;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    app.timeline.count = 1;
    p = &app.timeline.posts[0];
    indigo_copy_utf8(p->text, sizeof p->text, "A photograph.");
    indigo_copy_utf8(p->embed_thumb, sizeof p->embed_thumb, thumb);
    p->embed_kind = INDIGO_EMBED_IMAGE;
    p->embed_w = 4;
    p->embed_h = 3;

    /* Off by default: nothing about the picture changes. */
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!text_has(&top, "frost on the railings"));
    CHECK(find_image(&top, thumb) != NULL);
    full_h = find_image(&top, thumb)->h;

    /* A one-sentence description costs one line. */
    indigo_copy_utf8(p->embed_alt, sizeof p->embed_alt,
                     "The river at dawn, with frost on the railings.");
    app.settings.alt_text = true;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "frost on the railings"));
    CHECK(find_image(&top, thumb) != NULL);
    alt_h = find_image(&top, thumb)->h;
    /* Smaller than it was, and still a box rather than a line. */
    CHECK(alt_h < full_h);
    CHECK(alt_h >= 29.0f);
    /* The picture and the description do not overlap: the picture's bottom is
     * above the first line of the description. */
    CHECK(find_image(&top, thumb)->y + alt_h <= 192.0f - 13.0f);

    /* A long description costs two lines, and the picture shrinks further
     * without disappearing. */
    indigo_copy_utf8(p->embed_alt, sizeof p->embed_alt,
                     "A long description that runs on past the two lines the band "
                     "has for it, so that the ellipsis is doing real work rather "
                     "than being decoration.");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "..."));
    CHECK(find_image(&top, thumb) != NULL);
    CHECK(find_image(&top, thumb)->h < alt_h);
    CHECK(find_image(&top, thumb)->h >= 29.0f);

    /* The count label moves with the band rather than sitting under it. */
    p->embed_count = 4;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "+3 more"));
    for (unsigned i = 0; i < top.count; i++) {
        if (top.cmds[i].kind == INDIGO_CMD_TEXT &&
            strstr(top.text + top.cmds[i].text_offset, "+3 more")) {
            CHECK(top.cmds[i].y + top.cmds[i].h <= 194.0f);
            CHECK(top.cmds[i].y >= find_image(&top, thumb)->y);
        }
    }

    /* Alt text on a post with a link card changes nothing: a link card's
     * picture has no alt text of its own to show. */
    p->embed_kind = INDIGO_EMBED_LINK;
    indigo_copy_utf8(p->embed_uri, sizeof p->embed_uri, "https://example.com/x");
    indigo_copy_utf8(p->embed_title, sizeof p->embed_title, "A link");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "A link"));
    CHECK(!text_has(&top, "frost on the railings"));
}

/* The settings screen names the build it is: the tag, the build number and the
 * date, all three. This is the only place any of them is printed, so it is also
 * the only thing that keeps the Makefile's three stamped strings out of the
 * linker's reach -- a build with the header generated and nothing reading it
 * ships a binary that cannot say which build it is. */
static void
test_settings_screen_shows_the_build(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;

    indigo_app_init(&app);
    indigo_app_open_settings(&app);
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!top.overflow);
    CHECK(text_has(&top, INDIGO_BUILD_COMMIT));
    CHECK(text_has(&top, "build"));
    /* The host build has no generated header, so it falls back rather than
     * failing; the numbers are the ones the fallback uses. */
    if (strcmp(INDIGO_BUILD_COMMIT, "unknown") == 0) {
        CHECK(INDIGO_BUILD_NUMBER == 0);
        CHECK(text_has(&top, INDIGO_BUILD_DATE));
    }
    /* The top screen names only the selected setting; the bottom screen names
     * all eight. Both have to use the same label for the same row, or a tile
     * changes something other than what the top screen is describing. */
    static const char *const labels[] = {
        "Theme",       "Text scale",  "Reduce motion", "High contrast",
        "Large targets", "Image alt text", "Diagnostics log", "Startup feed"};
    for (unsigned i = 0; i < sizeof labels / sizeof labels[0]; i++) {
        app.settings_selected = i;
        indigo_layout_build(&app, &in, &top, &bottom);
        CHECK(!top.overflow);
        CHECK(!bottom.overflow);
        CHECK(text_has(&top, labels[i]));
        CHECK(text_has(&bottom, labels[i]));
    }
}

static void
test_shapes_stay_on_screen(void)
{
    static const indigo_screen screens[] = {
        INDIGO_SCREEN_SIGNIN,     INDIGO_SCREEN_HOME,      INDIGO_SCREEN_THREAD,
        INDIGO_SCREEN_PROFILE,    INDIGO_SCREEN_NOTIFICATIONS, INDIGO_SCREEN_MENU,
        INDIGO_SCREEN_COMPOSE,    INDIGO_SCREEN_SEARCH,    INDIGO_SCREEN_SETTINGS,
        INDIGO_SCREEN_UPDATE};
    static const char *const url =
        "https://cdn.bsky.app/img/avatar/plain/did:plc:rhiannon/avatar@jpeg";
    static indigo_app app;
    indigo_input in = {0};

    indigo_app_init(&app);
    /* Every screen with a row, a header or a profile gets an avatar, because
     * the sweep is only worth anything against populated rows. */
    indigo_timeline_append(&app.timeline, &(indigo_post) {0});
    snprintf(app.timeline.posts[0].avatar, sizeof app.timeline.posts[0].avatar, "%s", url);
    indigo_copy_utf8(app.profile.avatar, sizeof app.profile.avatar, url);
    app.profile.loaded = true;
    indigo_copy_utf8(app.profile.display_name, sizeof app.profile.display_name, "Rhiannon");
    app.search.kind = INDIGO_SEARCH_PEOPLE;
    app.search.count = 1;
    indigo_copy_utf8(app.search.results.actors[0].avatar,
                     sizeof app.search.results.actors[0].avatar, url);
    app.search.results.actors[0].handle[0] = 'a';
    app.notifications.count = 1;
    snprintf(app.notifications.items[0].avatar, sizeof app.notifications.items[0].avatar,
             "%s", url);
    for (unsigned s = 0; s < sizeof screens / sizeof screens[0]; s++) {
        app.screen = screens[s];
        check_shapes_on_screen(&app, &in, s);
    }
}

static void
test_text_stays_on_screen(void)
{
    static const indigo_screen screens[] = {
        INDIGO_SCREEN_SIGNIN,     INDIGO_SCREEN_HOME,      INDIGO_SCREEN_THREAD,
        INDIGO_SCREEN_PROFILE,    INDIGO_SCREEN_NOTIFICATIONS, INDIGO_SCREEN_MENU,
        INDIGO_SCREEN_COMPOSE,    INDIGO_SCREEN_SEARCH,    INDIGO_SCREEN_SETTINGS,
        INDIGO_SCREEN_UPDATE};
    /* A feed name is the only title a person writes, and the bar beside it
     * holds a hint and the post counter, so its lengths are measured too: a
     * short one leaves the hint where every other screen keeps it, a long one
     * has to be cut rather than run over them. */
    static const char *const feed_names[] = {
        "Tech",
        "Quiet posters",
        "Quiet posters and writers",
        "A feed name long enough to need cutting somewhere in the middle of it",
    };
    static indigo_app app;
    indigo_input in = {0};

    indigo_app_init(&app);
    for (unsigned s = 0; s < sizeof screens / sizeof screens[0]; s++) {
        app.screen = screens[s];
        check_text_on_screen(&app, &in, s);
    }
    indigo_copy_utf8(app.feed_uri, sizeof app.feed_uri,
                     "at://did:plc:example/app.bsky.feed.xyz");
    for (unsigned n = 0; n < sizeof feed_names / sizeof feed_names[0]; n++) {
        indigo_copy_utf8(app.feed_name, sizeof app.feed_name, feed_names[n]);
        /* A feed's name titles the home screen; say so rather than relying on
         * whichever screen the loop above happened to end on. */
        app.screen = INDIGO_SCREEN_HOME;
        check_text_on_screen(&app, &in, INDIGO_SCREEN_HOME);
    }
}

static void
test_search_model(void)
{
    indigo_search s;
    indigo_actor one;

    memset(&s, 0, sizeof s);
    /* Nothing to search for, and a search already running, both refuse. */
    CHECK(!indigo_search_can_submit(&s));
    indigo_copy_utf8(s.query, sizeof s.query, "alice");
    CHECK(indigo_search_can_submit(&s));
    s.loading = true;
    CHECK(!indigo_search_can_submit(&s));
    s.loading = false;

    /* Moving an empty list does nothing rather than selecting row 0. */
    CHECK(!indigo_search_move(&s, 1, INDIGO_TIMELINE_ROWS));
    CHECK(indigo_search_selected(&s) == NULL);
    CHECK(indigo_search_row(&s, 0, INDIGO_TIMELINE_ROWS) == NULL);

    memset(&one, 0, sizeof one);
    indigo_copy_utf8(one.handle, sizeof one.handle, "alice.example.com");
    s.results.actors[0] = one;
    s.count = 1;
    CHECK(indigo_search_selected(&s) == &s.results.actors[0]);

    /* The selection stops at both ends instead of running off the list. */
    CHECK(!indigo_search_move(&s, -1, INDIGO_TIMELINE_ROWS));
    CHECK(!indigo_search_move(&s, 1, INDIGO_TIMELINE_ROWS));
    CHECK(s.selected == 0);

    /* Rows outside the count are empty rather than stale. */
    CHECK(indigo_search_row(&s, 1, INDIGO_TIMELINE_ROWS) == NULL);
    CHECK(indigo_search_row(&s, 0, 0) == NULL);

    /* Clear forgets the results but keeps the typed query: reopening search
     * should not make the person type the name again. */
    indigo_search_clear(&s);
    CHECK(s.count == 0 && s.selected == 0 && s.scroll == 0);
    CHECK(!s.searched && !s.loading && s.status[0] == '\0');
    CHECK(strcmp(s.query, "alice") == 0);
}

/* The list scrolls to keep a long result set inside the visible rows. */
static void
test_search_selection_scroll(void)
{
    indigo_search s;
    char handle[32];

    memset(&s, 0, sizeof s);
    for (unsigned i = 0; i < INDIGO_SEARCH_MAX; i++) {
        snprintf(handle, sizeof handle, "person%02u.example.com", i);
        indigo_copy_utf8(s.results.actors[i].handle, sizeof s.results.actors[i].handle, handle);
        s.count++;
    }

    for (unsigned i = 0; i < INDIGO_SEARCH_ROWS; i++) {
        CHECK(indigo_search_move(&s, 1, INDIGO_SEARCH_ROWS));
    }
    CHECK(s.selected == INDIGO_SEARCH_ROWS);
    CHECK(s.scroll == 1);
    CHECK(indigo_search_row(&s, 0, INDIGO_SEARCH_ROWS) == &s.results.actors[1]);

    /* Already at the top: up does nothing rather than going negative. */
    s.selected = 0;
    s.scroll = 0;
    CHECK(!indigo_search_move(&s, -1, INDIGO_SEARCH_ROWS));
    CHECK(s.scroll == 0);
    CHECK(s.selected == 0);
}

static void
test_search_flow(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;
    indigo_rect r;
    indigo_actor actors[2] = {0};

    indigo_app_init(&app);
    /* Signing in lands on Home and asks for the first page; take it so the
     * menu is free to answer. */
    indigo_app_sign_in_succeeded(&app, "me.example.com");
    CHECK(app.screen == INDIGO_SCREEN_HOME);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);

    /* Reached from the More menu, the same way Notifications is. */
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    /* Find people is the third row: Messages now sits above it. */
    in = (indigo_input) {0};
    in.down = true;
    indigo_app_update(&app, &in);
    in = (indigo_input) {0};
    in.down = true;
    indigo_app_update(&app, &in);
    in = (indigo_input) {0};
    in.down = true;
    indigo_app_update(&app, &in);
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);

    /* A opens the keyboard; the search itself is not started without a query. */
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_QUERY);

    /* Accepting the query runs the search in the same step. */
    indigo_app_set_query(&app, "alice");
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_SEARCH);
    CHECK(strcmp(app.search.query, "alice") == 0);
    CHECK(app.search.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_SEARCH);

    indigo_copy_utf8(actors[0].handle, sizeof actors[0].handle, "alice.example.com");
    indigo_copy_utf8(actors[0].display_name, sizeof actors[0].display_name, "Alice");
    indigo_copy_utf8(actors[1].handle, sizeof actors[1].handle, "alice2.example.com");
    indigo_app_search_loaded(&app, actors, 2, "");
    CHECK(app.search.count == 2);
    CHECK(app.search.searched);
    CHECK(!app.search.loading);

    /* SEL opens the selected person's profile, as it does on a thread. */
    in = (indigo_input) {0};
    in.refresh = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_PROFILE);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_PROFILE);
    CHECK(strcmp(app.request_post_uri, "alice.example.com") == 0);

    /* And back again returns to the results, not to Home. */
    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.count == 2);

    /* Touch does the same two things the buttons do: the query box types, and
     * the SEL pill opens the profile. */
    r = indigo_layout_button_rect(INDIGO_ACTION_FIELD_QUERY);
    in = (indigo_input) {0};
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_QUERY);

    r = indigo_layout_button_rect(INDIGO_ACTION_AUTHOR);
    in = (indigo_input) {0};
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_PROFILE);
    CHECK(strcmp(app.request_post_uri, "alice.example.com") == 0);
}

/* A new query must not leave the previous results selectable. */
static void
test_search_query_resets_results(void)
{
    static indigo_app app;
    indigo_actor actors[2] = {0};
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_SEARCH;
    indigo_copy_utf8(actors[0].handle, sizeof actors[0].handle, "alice.example.com");
    indigo_copy_utf8(actors[1].handle, sizeof actors[1].handle, "alice2.example.com");
    indigo_app_set_query(&app, "alice");
    indigo_app_take_request(&app, &f);
    indigo_app_search_loaded(&app, actors, 2, "");
    CHECK(app.search.count == 2);

    indigo_app_set_query(&app, "bob");
    CHECK(app.search.count == 0);
    CHECK(indigo_search_selected(&app.search) == NULL);
    CHECK(!app.search.searched);
}

/* Nobody matching is a real outcome, distinct from not having searched. */
static void
test_search_empty_and_failure(void)
{
    static indigo_app app;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_SEARCH;
    CHECK(!app.search.searched && app.search.status[0] == '\0');

    indigo_search_begin_page(&app.search, false);
    indigo_app_search_loaded(&app, NULL, 0, "");
    CHECK(app.search.searched);
    CHECK(app.search.count == 0);
    CHECK(strcmp(app.search.status, "Nobody matched that.") == 0);
    CHECK(!app.search.status_is_error);

    indigo_app_search_failed(&app, "No connection.");
    CHECK(!app.search.loading);
    CHECK(app.search.status_is_error);
    CHECK(strcmp(app.search.status, "No connection.") == 0);
}

/* More results than the list can hold are dropped, not overflowed. */
static void
test_search_results_bounded(void)
{
    static indigo_app app;
    indigo_actor many[INDIGO_SEARCH_MAX + 5];
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_SEARCH;
    for (unsigned i = 0; i < sizeof many / sizeof many[0]; i++) {
        memset(&many[i], 0, sizeof many[i]);
        snprintf(many[i].handle, sizeof many[i].handle, "p%03u.example.com", i);
    }
    indigo_app_set_query(&app, "p");
    indigo_app_take_request(&app, &f);
    indigo_app_search_loaded(&app, many, sizeof many / sizeof many[0], "");
    CHECK(app.search.count == INDIGO_SEARCH_MAX);
}

/* Search pages append until the cursor runs out, the list fills, or a page
 * brings back nothing new. Each of those ends the paging cleanly. */
static void
test_search_paging(void)
{
    static indigo_app app;
    indigo_actor page[2];

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_SEARCH;
    memset(page, 0, sizeof page);
    snprintf(page[0].handle, sizeof page[0].handle, "one.example.com");
    snprintf(page[1].handle, sizeof page[1].handle, "two.example.com");

    /* First page arrives with a cursor: more are wanted, but only when the
     * person scrolls near the end of what is held. */
    indigo_search_begin_page(&app.search, false);
    indigo_app_search_loaded(&app, page, 2, "cursor-1");
    CHECK(app.search.count == 2);
    CHECK(app.search.has_more);
    /* Two rows on a three-row screen sit inside the prefetch window, so the
     * next page is wanted straight away. */
    CHECK(indigo_search_wants_page(&app.search));
    app.search.selected = app.search.count - 1;
    CHECK(indigo_search_wants_page(&app.search));

    /* A second page appends rather than replacing. */
    indigo_search_begin_page(&app.search, true);
    indigo_app_search_loaded(&app, page, 2, "");
    CHECK(app.search.count == 4);
    CHECK(!app.search.has_more);
    CHECK(!indigo_search_wants_page(&app.search));

    /* An empty page on a non-empty list ends the paging even when the
     * server still offers a cursor. */
    indigo_search_begin_page(&app.search, true);
    indigo_app_search_loaded(&app, NULL, 0, "cursor-2");
    CHECK(app.search.count == 4);
    CHECK(!app.search.has_more);
}

/* The editor is a working copy: a failed write leaves both the editor and the
 * profile behind it untouched, and only a done event replaces the fields. */
static void
test_profile_editor(void)
{
    static indigo_app app;
    indigo_field f;
    indigo_input in;
    char long_name[INDIGO_POST_NAME_MAX + 1];

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    app.profile.loaded = true;
    indigo_copy_utf8(app.profile.handle, sizeof app.profile.handle, "me.test");
    indigo_copy_utf8(app.signin.account, sizeof app.signin.account, "me.test");
    indigo_copy_utf8(app.profile.display_name, sizeof app.profile.display_name, "Rhiannon");
    indigo_copy_utf8(app.profile.bio, sizeof app.profile.bio, "Old bio");

    CHECK(indigo_app_profile_is_self(&app));
    indigo_app_open_profile_edit(&app);
    CHECK(app.screen == INDIGO_SCREEN_PROFILE_EDIT);
    CHECK(app.history_count == 1);
    CHECK(strcmp(app.profile_edit.display_name, "Rhiannon") == 0);
    CHECK(strcmp(app.profile_edit.bio, "Old bio") == 0);

    memset(&in, 0, sizeof in);
    in.down = true;
    indigo_app_update_profile_edit(&app, &in);
    CHECK(app.profile_edit.selected == 1);
    memset(&in, 0, sizeof in);
    in.confirm = true;
    indigo_app_update_profile_edit(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_PROFILE_BIO);

    indigo_app_set_profile_bio(&app, "New bio");
    memset(&in, 0, sizeof in);
    in.up = true;
    indigo_app_update_profile_edit(&app, &in);
    CHECK(app.profile_edit.selected == 0);
    indigo_app_set_profile_name(&app, "Ewan");

    /* Too long is refused before a job is made, with the editor intact. */
    memset(long_name, 'a', sizeof long_name);
    long_name[INDIGO_POST_NAME_MAX] = '\0';
    CHECK(!indigo_app_profile_edit_valid(long_name, ""));
    CHECK(indigo_app_profile_edit_valid("", ""));

    memset(&in, 0, sizeof in);
    in.like = true;
    indigo_app_update_profile_edit(&app, &in);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_PROFILE_UPDATE);

    /* A failure keeps the editor, its values and its message. */
    indigo_app_profile_update_failed(&app, "No connection.");
    CHECK(app.screen == INDIGO_SCREEN_PROFILE_EDIT);
    CHECK(app.profile_edit.status_is_error);
    CHECK(strcmp(app.profile_edit.display_name, "Ewan") == 0);
    CHECK(strcmp(app.profile_edit.bio, "New bio") == 0);
    CHECK(strcmp(app.profile.display_name, "Rhiannon") == 0);

    /* Success replaces the profile and returns to it. */
    app.profile_edit.saving = true;
    indigo_app_profile_update_done(&app);
    CHECK(app.screen == INDIGO_SCREEN_PROFILE);
    CHECK(strcmp(app.profile.display_name, "Ewan") == 0);
    CHECK(strcmp(app.profile.bio, "New bio") == 0);
    CHECK(strcmp(app.profile.status, "Profile updated.") == 0);
}

/* Following is a toggle the server can disagree with, so it is tested in both
 * directions plus the failure that has to put the state back. */
static void
test_follow_toggle(void)
{
    static indigo_app app;
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;

    /* Nothing loaded means nothing to follow: the did is not known yet. */
    CHECK(indigo_layout_hit(INDIGO_SCREEN_PROFILE, 160, 70) == INDIGO_ACTION_FOLLOW);
    indigo_app_toggle_follow(&app);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);

    app.profile.loaded = true;
    snprintf(app.profile.did, sizeof app.profile.did, "did:plc:abc123");
    app.profile.followers = 12;

    /* Follow: flips at once rather than waiting for the network. */
    indigo_app_toggle_follow(&app);
    CHECK(app.profile.following);
    CHECK(app.profile.follow_busy);
    CHECK(app.request_follow);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_FOLLOW);

    /* The record URI is what makes a later unfollow possible at all. */
    indigo_app_follow_done(&app, true, "at://did:plc:abc/app.bsky.graph.follow/self/1");
    CHECK(!app.profile.follow_busy);
    CHECK(app.profile.following);
    CHECK(strcmp(app.profile.follow_uri,
                 "at://did:plc:abc/app.bsky.graph.follow/self/1") == 0);

    /* Unfollow: needs that URI, and clears it once the record is gone. */
    indigo_app_toggle_follow(&app);
    CHECK(!app.profile.following);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_FOLLOW);
    indigo_app_follow_done(&app, false, NULL);
    CHECK(!app.profile.following);
    CHECK(app.profile.follow_uri[0] == '\0');
}

static void
test_follow_failure_reverts(void)
{
    static indigo_app app;
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    app.profile.loaded = true;
    app.profile.followers = 3;

    indigo_app_toggle_follow(&app);
    CHECK(app.profile.following);
    indigo_app_take_request(&app, &f);

    /* A failed follow must not leave the UI claiming it happened. */
    indigo_app_follow_failed(&app, "No connection.");
    CHECK(!app.profile.following);
    CHECK(!app.profile.follow_busy);
    CHECK(app.profile.status_is_error);
    CHECK(strcmp(app.profile.status, "No connection.") == 0);

    /* And a failed unfollow has to put the following state back. */
    snprintf(app.profile.did, sizeof app.profile.did, "did:plc:abc123");
    snprintf(app.profile.follow_uri, sizeof app.profile.follow_uri,
             "at://did:plc:abc/app.bsky.graph.follow/self/1");
    app.profile.following = true;
    indigo_app_toggle_follow(&app);
    CHECK(!app.profile.following);
    indigo_app_take_request(&app, &f);
    indigo_app_follow_failed(&app, "Rate limited.");
    CHECK(app.profile.following);
    CHECK(strcmp(app.profile.follow_uri,
                 "at://did:plc:abc/app.bsky.graph.follow/self/1") == 0);
}

/* Following is one job at a time, and cannot start without a did. */
static void
test_follow_guards(void)
{
    static indigo_app app;
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    app.profile.loaded = true;

    /* Following with no did would reach the session and be refused there;
     * the app does not know that, so this only checks the busy guard. */
    app.profile.follow_busy = true;
    indigo_app_toggle_follow(&app);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);
    app.profile.follow_busy = false;

    /* Following but holding no record URI means unfollow has nothing to
     * delete, so the press is refused before any request is made. */
    app.profile.following = true;
    app.profile.follow_uri[0] = '\0';
    indigo_app_toggle_follow(&app);
    CHECK(app.profile.following);
    CHECK(!app.profile.follow_busy);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);
    CHECK(app.profile.status_is_error);
}

/* The Content labels submenu: a row per setting, the value each row would set
 * as its payload, the adult-off rows named as hidden, and the status title. */
static void
test_label_menu(void)
{
    indigo_menu m;
    indigo_label_snapshot s;

    memset(&s, 0, sizeof s);
    s.adult = false;
    snprintf(s.visibility[0], sizeof s.visibility[0], "%s", "hide");
    snprintf(s.visibility[1], sizeof s.visibility[1], "%s", "hide");
    snprintf(s.visibility[2], sizeof s.visibility[2], "%s", "ignore");
    snprintf(s.visibility[3], sizeof s.visibility[3], "%s", "warn");
    indigo_menu_build_labels(&m, &s, NULL);
    CHECK(m.count == 6);
    CHECK(strcmp(m.title, "Content labels") == 0);
    CHECK(m.items[0].kind == INDIGO_MENU_LABEL_SETTING);
    CHECK(strcmp(m.items[0].label, "Adult content: Off") == 0);
    CHECK(strcmp(m.items[0].payload, "adult:on") == 0);
    CHECK(strcmp(m.items[1].label, "Adult nudity and porn: Hidden (adult off)") == 0);
    CHECK(strcmp(m.items[1].payload, "porn:") == 0);
    CHECK(strcmp(m.items[3].label, "Non-sexual nudity: Show") == 0);
    CHECK(strcmp(m.items[3].payload, "nudity:hide") == 0);
    CHECK(strcmp(m.items[4].label, "Graphic media: Hidden (adult off)") == 0);
    CHECK(strcmp(m.items[4].payload, "graphic-media:") == 0);
    CHECK(m.items[5].kind == INDIGO_MENU_LABELS_BACK);

    /* With adult content on, the adult rows can be set, and a status replaces
     * the title. */
    s.adult = true;
    indigo_menu_build_labels(&m, &s, "Saved.");
    CHECK(strcmp(m.title, "Saved.") == 0);
    CHECK(strcmp(m.items[0].label, "Adult content: On") == 0);
    CHECK(strcmp(m.items[0].payload, "adult:off") == 0);
    CHECK(strcmp(m.items[1].label, "Adult nudity and porn: Hide") == 0);
    CHECK(strcmp(m.items[1].payload, "porn:warn") == 0);
}

/* Content-label covers: a warned post is shown as its cover until A reveals
 * it; an unliftable one stays covered; an unsupported label is named. */
static void
test_label_covers(void)
{
    indigo_post post;
    indigo_post shown;

    memset(&post, 0, sizeof post);
    indigo_copy_utf8(post.uri, sizeof post.uri, "at://did:plc:a/app.bsky.feed.post/1");
    indigo_copy_utf8(post.text, sizeof post.text, "hello there");
    indigo_copy_utf8(post.embed_note, sizeof post.embed_note, "[image]");

    /* Not covered: the post is itself. */
    CHECK(!indigo_post_covered(&post));
    CHECK(indigo_post_shown(&post) == &post);

    /* Warned: covered until revealed, and A can reveal it. */
    post.mod.action = INDIGO_MOD_BLUR_CONTENT;
    indigo_copy_utf8(post.mod.reason, sizeof post.mod.reason, "Content warning");
    indigo_post_reveal(NULL);
    CHECK(indigo_post_covered(&post));
    CHECK(indigo_post_can_reveal(&post));
    indigo_post_cover(&post, &shown);
    CHECK(strcmp(shown.text, "Content warning. A: show it.") == 0);
    indigo_post_reveal(post.uri);
    CHECK(!indigo_post_covered(&post));
    indigo_post_reveal(NULL);

    /* No override: the reveal is ignored. */
    post.mod.no_override = true;
    indigo_post_reveal(post.uri);
    CHECK(indigo_post_covered(&post));
    CHECK(!indigo_post_can_reveal(&post));
    indigo_post_cover(&post, &shown);
    CHECK(strcmp(shown.text, "Content warning. Indigo will not show it.") == 0);
    indigo_post_reveal(NULL);

    /* Media-only cover keeps the text and drops the embed note. */
    memset(&post.mod, 0, sizeof post.mod);
    post.mod.action = INDIGO_MOD_BLUR_MEDIA;
    indigo_copy_utf8(post.mod.reason, sizeof post.mod.reason, "Graphic media");
    indigo_post_cover(&post, &shown);
    CHECK(strstr(shown.text, "hello there") == shown.text);
    CHECK(strstr(shown.text, "Graphic media: media hidden. A: show it.") != NULL);
    CHECK(strcmp(shown.embed_note, "[media hidden]") == 0);

    /* Unsupported labels are named, not dropped. */
    memset(&post.mod, 0, sizeof post.mod);
    indigo_copy_utf8(post.mod.unsupported, sizeof post.mod.unsupported, "made-up");
    indigo_post_cover(&post, &shown);
    CHECK(strstr(shown.text, "Labelled made-up, which Indigo does not support yet.") != NULL);
    CHECK(strcmp(indigo_labels_reason("porn"), "Adult content") == 0);
    CHECK(strcmp(indigo_labels_reason("gore"), "Graphic media") == 0);
    CHECK(strcmp(indigo_labels_reason("made-up"), "made-up") == 0);
}

/* Muted words and hide-reposts. The list and the matching are Wolfram's (its own
 * vectors pin the rules); these check Indigo's side: the posts a mute is tried
 * against (text and tag facets), the loaded list, and the page filter. */
static void
test_prefs(void)
{
    indigo_prefs p;
    indigo_post post;
    const char *tags[] = {"Spoilers"};

    indigo_prefs_clear(&p);
    CHECK(!indigo_prefs_text_is_muted(&p, "anything", NULL, 0));
    CHECK(!indigo_prefs_text_is_muted(NULL, "anything", NULL, 0));

    CHECK(wf_muted_list_add(&p.muted, "cat", true, false, false, NULL));
    CHECK(wf_muted_list_add(&p.muted, "spoilers", false, true, false, NULL));
    CHECK(indigo_prefs_text_is_muted(&p, "I like my Cat.", NULL, 0));
    CHECK(!indigo_prefs_text_is_muted(&p, "a category of things", NULL, 0));
    /* A tag mute applies to the post's tag facets, not its text. */
    CHECK(indigo_prefs_text_is_muted(&p, "text", tags, 1));
    CHECK(!indigo_prefs_text_is_muted(&p, "spoilers in the text", NULL, 0));

    /* The same through a post: its tag facets are the tags. */
    memset(&post, 0, sizeof post);
    snprintf(post.text, sizeof post.text, "nothing to see");
    CHECK(!indigo_prefs_post_is_hidden(&p, &post, true));
    post.facet_count = 1;
    post.facets[0].kind = INDIGO_FACET_TAG;
    snprintf(post.facets[0].target, sizeof post.facets[0].target, "spoilers");
    CHECK(indigo_prefs_post_is_hidden(&p, &post, true));

    /* A word set to spare followed accounts hides only the others' posts; an
     * ordinary word still hides both. */
    CHECK(wf_muted_list_add(&p.muted, "nothing", true, false, true, NULL));
    post.facet_count = 0;
    CHECK(indigo_prefs_post_is_hidden(&p, &post, true));
    post.following_author = true;
    CHECK(!indigo_prefs_post_is_hidden(&p, &post, true));
    CHECK(wf_muted_list_add(&p.muted, "see", true, false, false, NULL));
    CHECK(indigo_prefs_post_is_hidden(&p, &post, true));

    /* Loading from the server's preferences: the list, the home feed's
     * hide-reposts, and an expired mute left out. */
    {
        wf_actor_preferences src;
        wf_actor_pref_feed_view fv;
        wf_actor_pref_muted_word mw[2];
        char *targets[1] = {(char *) "content"};
        char home[] = "home";
        char dog[] = "dog";
        char old[] = "old";
        char past[] = "2020-01-01T00:00:00Z";

        memset(&src, 0, sizeof src);
        memset(&fv, 0, sizeof fv);
        memset(mw, 0, sizeof mw);
        fv.feed = home;
        fv.has_hide_reposts = true;
        fv.hide_reposts = true;
        src.feed_views = &fv;
        src.feed_view_count = 1;
        mw[0].value = dog;
        mw[0].targets = targets;
        mw[0].target_count = 1;
        mw[1].value = old;
        mw[1].targets = targets;
        mw[1].target_count = 1;
        mw[1].expires_at = past;
        src.muting_keywords = mw;
        src.muting_keyword_count = 2;

        indigo_prefs_from_wolfram(&p, &src, 1791055895);
        CHECK(p.hide_reposts);
        CHECK(indigo_prefs_text_is_muted(&p, "a dog", NULL, 0));
        CHECK(!indigo_prefs_text_is_muted(&p, "an old post", NULL, 0));
        indigo_prefs_from_wolfram(&p, NULL, 0);
        CHECK(!p.hide_reposts && p.muted.count == 0);
    }

    /* Page filtering: reposts hidden on the home timeline only, muted words
     * everywhere, posts before `from` untouched. */
    indigo_post page[4];

    memset(page, 0, sizeof page);
    for (unsigned i = 0; i < 4; i++) {
        snprintf(page[i].text, sizeof page[i].text, "post %u", i);
    }
    snprintf(page[1].text, sizeof page[1].text, "a BAN here");
    snprintf(page[2].reposted_by, sizeof page[2].reposted_by, "someone");

    indigo_prefs_clear(&p);
    p.hide_reposts = true;
    CHECK(wf_muted_list_add(&p.muted, "ban", true, false, false, NULL));

    CHECK(indigo_prefs_filter_page(&p, page, 4, 1, false) == 1);
    CHECK(page[1].reposted_by[0] != '\0');
    CHECK(strcmp(page[1].text, "post 2") == 0);
    CHECK(strcmp(page[2].text, "post 3") == 0);

    CHECK(indigo_prefs_filter_page(&p, page, 3, 0, true) == 1);
    CHECK(strcmp(page[0].text, "post 0") == 0);
    CHECK(strcmp(page[1].text, "post 3") == 0);

    /* Guards: null prefs hides nothing, and `from` past the end removes
     * nothing. */
    CHECK(indigo_prefs_filter_page(NULL, page, 3, 0, true) == 0);
    CHECK(indigo_prefs_filter_page(&p, page, 3, 3, true) == 0);
    CHECK(!indigo_prefs_post_is_hidden(&p, NULL, true));
}

/* Mute is a flag and block is a record, so the two settle differently: block
 * has to keep the URI an unblock deletes. */
static void
test_mute_block_toggle(void)
{
    static indigo_app app;
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    snprintf(app.profile.did, sizeof app.profile.did, "did:plc:abc123");
    app.profile.loaded = true;

    CHECK(indigo_layout_hit(INDIGO_SCREEN_PROFILE, 80, 118) == INDIGO_ACTION_MUTE);
    CHECK(indigo_layout_hit(INDIGO_SCREEN_PROFILE, 230, 118) == INDIGO_ACTION_BLOCK);

    indigo_app_toggle_mute(&app);
    CHECK(app.profile.muted && app.profile.mute_busy);
    CHECK(app.request_graph == INDIGO_GRAPH_MUTE);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_GRAPH);
    indigo_app_graph_done(&app, INDIGO_GRAPH_MUTE, NULL);
    CHECK(app.profile.muted && !app.profile.mute_busy);

    indigo_app_toggle_mute(&app);
    CHECK(!app.profile.muted);
    indigo_app_take_request(&app, &f);
    indigo_app_graph_done(&app, INDIGO_GRAPH_UNMUTE, NULL);
    CHECK(!app.profile.muted && !app.profile.mute_busy);

    /* A block reports the record it created; without it, unblock has nothing
     * to delete and the button refuses. */
    indigo_app_toggle_block(&app);
    CHECK(app.profile.blocked && app.profile.block_busy);
    CHECK(app.request_graph == INDIGO_GRAPH_BLOCK);
    indigo_app_take_request(&app, &f);
    indigo_app_graph_done(&app, INDIGO_GRAPH_BLOCK,
                          "at://did:plc:abc/app.bsky.graph.block/self/1");
    CHECK(app.profile.blocked && !app.profile.block_busy);
    CHECK(strcmp(app.profile.block_uri,
                 "at://did:plc:abc/app.bsky.graph.block/self/1") == 0);

    indigo_app_toggle_block(&app);
    CHECK(!app.profile.blocked);
    CHECK(app.request_graph == INDIGO_GRAPH_UNBLOCK);
    indigo_app_take_request(&app, &f);
    indigo_app_graph_done(&app, INDIGO_GRAPH_UNBLOCK, NULL);
    CHECK(!app.profile.blocked);
    CHECK(app.profile.block_uri[0] == '\0');
}

static void
test_mute_block_failure_reverts(void)
{
    static indigo_app app;
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    snprintf(app.profile.did, sizeof app.profile.did, "did:plc:abc123");
    app.profile.loaded = true;

    indigo_app_toggle_mute(&app);
    indigo_app_take_request(&app, &f);
    indigo_app_graph_failed(&app, INDIGO_GRAPH_MUTE, "No connection.");
    CHECK(!app.profile.muted);
    CHECK(!app.profile.mute_busy);
    CHECK(app.profile.status_is_error);

    /* A failed block must not leave a half-made block record behind. */
    indigo_app_toggle_block(&app);
    indigo_app_take_request(&app, &f);
    indigo_app_graph_failed(&app, INDIGO_GRAPH_BLOCK, "Rate limited.");
    CHECK(!app.profile.blocked);
    CHECK(!app.profile.block_busy);
    CHECK(app.profile.block_uri[0] == '\0');
}

/* Blocked but holding no URI cannot unblock, so the press is refused before
 * any request is made rather than failing at the server. */
static void
test_block_without_uri(void)
{
    static indigo_app app;
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    app.profile.loaded = true;
    app.profile.blocked = true;
    app.profile.block_uri[0] = '\0';

    indigo_app_toggle_block(&app);
    CHECK(app.profile.blocked);
    CHECK(!app.profile.block_busy);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);
    CHECK(app.profile.status_is_error);
}

/* One job at a time: a second press while one is in flight is ignored. */
static void
test_graph_guards(void)
{
    static indigo_app app;
    indigo_field f;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    app.profile.loaded = true;

    app.profile.mute_busy = true;
    indigo_app_toggle_mute(&app);
    CHECK(!app.profile.muted);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);
    app.profile.mute_busy = false;

    app.profile.block_busy = true;
    indigo_app_toggle_block(&app);
    CHECK(!app.profile.blocked);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);
}

/* Followers and following reuse the search screen, so what matters is that
 * they arrive with the right subject, drop the previous list, and refuse to
 * pretend a query box applies to them. */
static void
test_starter_pack_model(void)
{
    char out[INDIGO_POST_URI_MAX];
    indigo_search s;
    indigo_actor a[2];

    CHECK(indigo_starter_pack_uri_from_link(
        "at://did:plc:abc/app.bsky.graph.starterpack/3kpack", out, sizeof out));
    CHECK(strcmp(out, "at://did:plc:abc/app.bsky.graph.starterpack/3kpack") == 0);
    CHECK(indigo_starter_pack_uri_from_link(
        "https://bsky.app/starter-pack/alice.example/3kpack?x=1", out, sizeof out));
    CHECK(strcmp(out, "at://alice.example/app.bsky.graph.starterpack/3kpack") == 0);
    CHECK(!indigo_starter_pack_uri_from_link(
        "https://bsky.app/profile/alice.example", out, sizeof out));
    CHECK(!indigo_starter_pack_uri_from_link(
        "at://did:plc:abc/app.bsky.feed.post/3kpack", out, sizeof out));
    CHECK(!indigo_starter_pack_uri_from_link(
        "https://bsky.app/starter-pack/alice.example/3kpack", out, 8));

    memset(&s, 0, sizeof s);
    memset(a, 0, sizeof a);
    s.kind = INDIGO_SEARCH_STARTER_PACK;
    s.count = 2;
    indigo_copy_utf8(s.pack.name, sizeof s.pack.name, "Builders");
    indigo_copy_utf8(s.pack.feeds[0], sizeof s.pack.feeds[0],
                     "at://did:plc:abc/app.bsky.feed.generator/feed");
    s.pack.feed_count = 1;
    CHECK(strcmp(indigo_search_title(&s), "Builders") == 0);
    CHECK(indigo_search_row_count(&s) == 3);
    CHECK(indigo_search_move(&s, 1, INDIGO_SEARCH_ROWS));
    CHECK(s.selected == 1);
    CHECK(indigo_search_move(&s, 1, INDIGO_SEARCH_ROWS));
    CHECK(s.selected == 2);
    CHECK(indigo_search_selected(&s) == NULL);
    CHECK(indigo_search_selected_feed(&s) == s.pack.feeds[0]);
    CHECK(indigo_search_row_feed(&s, 2, INDIGO_SEARCH_ROWS) == s.pack.feeds[0]);
    CHECK(indigo_search_row_feed(&s, 0, INDIGO_SEARCH_ROWS) == NULL);

    /* At a feed row there is no member page to request; moving back to the
     * last member with a cursor does request one. */
    s.cursor[0] = 'c';
    s.has_more = true;
    s.loading = false;
    CHECK(!indigo_search_wants_page(&s));
    s.selected = 1;
    CHECK(indigo_search_wants_page(&s));
}

static void
test_people_lists(void)
{
    static indigo_app app;
    indigo_field f;
    indigo_actor a[3];

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    snprintf(app.profile.handle, sizeof app.profile.handle, "rhi.example.social");
    app.profile.loaded = true;
    app.profile.followers = 1204;
    app.profile.follows = 310;

    CHECK(indigo_layout_hit(INDIGO_SCREEN_PROFILE, 80, 143) == INDIGO_ACTION_FOLLOWERS);
    CHECK(indigo_layout_hit(INDIGO_SCREEN_PROFILE, 230, 143) == INDIGO_ACTION_FOLLOWING);

    indigo_app_open_people(&app, INDIGO_SEARCH_FOLLOWERS, app.profile.handle);
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_FOLLOWERS);
    CHECK(strcmp(app.search.subject, "rhi.example.social") == 0);
    CHECK(app.search.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_PEOPLE);

    /* A people list is not a search: no query box, no typing. */
    CHECK(!indigo_search_is_typed(&app.search));
    CHECK(strcmp(indigo_search_title(&app.search), "Followers") == 0);
    CHECK(strcmp(indigo_search_title(&(indigo_search) {.kind = INDIGO_SEARCH_FOLLOWING}),
           "Following") == 0);
    CHECK(strcmp(indigo_search_title(&(indigo_search) {.kind = INDIGO_SEARCH_PEOPLE}),
           "Search") == 0);

    /* Switching kind must not leave the previous list under the new heading. */
    memset(a, 0, sizeof a);
    snprintf(a[0].handle, sizeof a[0].handle, "one.example");
    indigo_app_search_loaded(&app, a, 1, "");
    CHECK(app.search.count == 1);
    indigo_app_open_people(&app, INDIGO_SEARCH_FOLLOWING, app.profile.handle);
    CHECK(app.search.count == 0);
    CHECK(app.search.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_PEOPLE);

    /* Opening search from the menu resets the kind; indigo_search_clear is
     * the shared reset and must not clear the kind itself, or a people list
     * would silently become a person search. */
    indigo_search_clear(&app.search);
    CHECK(app.search.kind == INDIGO_SEARCH_FOLLOWING);
    CHECK(strcmp(indigo_search_title(&app.search), "Following") == 0);
}

/* Post search shares the screen with the people lists but not the result
 * type, so what matters is that the kind routes the request and that posts
 * are not read back through the actor accessors. */
static void
test_post_search(void)
{
    static indigo_app app;
    indigo_field f;
    indigo_post p[2];

    /* Open the More menu the way the person does, then choose "Find posts",
     * which is the fourth row. */
    indigo_app_init(&app);
    indigo_app_sign_in_succeeded(&app, "ewancroft.uk");
    {
        indigo_rect mr = indigo_layout_button_rect(INDIGO_ACTION_MENU);
        indigo_input in = {.touch_pressed = true, .touch_x = (int) (mr.x + 4),
                           .touch_y = (int) (mr.y + 4)};

        indigo_app_update(&app, &in);
    }
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.items[4].kind == INDIGO_MENU_FIND_POSTS);
    for (unsigned i = 0; i < 4; i++) {
        indigo_app_update(&app, &(indigo_input) {.down = true});
    }
    indigo_app_update(&app, &(indigo_input) {.confirm = true});
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_POSTS);
    CHECK(indigo_search_is_posts(&app.search));
    CHECK(indigo_search_is_typed(&app.search));
    CHECK(strcmp(indigo_search_title(&app.search), "Post search") == 0);

    /* Signing in asks for the home timeline, and a search will not start
     * while a request is pending. */
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);
    /* Submitting a post query asks for the post request, not the actor one. */
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_NONE);
    indigo_app_set_query(&app, "welsh borders");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_POST_SEARCH);

    memset(p, 0, sizeof p);
    snprintf(p[0].uri, sizeof p[0].uri, "at://did:plc:a/app.bsky.feed.post/1");
    snprintf(p[0].text, sizeof p[0].text, "Rivers before roads.");
    snprintf(p[0].handle, sizeof p[0].handle, "rhi.example.social");
    snprintf(p[0].display_name, sizeof p[0].display_name, "Rhiannon");
    snprintf(p[1].uri, sizeof p[1].uri, "at://did:plc:a/app.bsky.feed.post/2");
    snprintf(p[1].text, sizeof p[1].text, "Old stones and newer roads.");
    indigo_app_post_search_loaded(&app, p, 2, "");
    CHECK(app.search.count == 2);
    CHECK(app.search.searched);
    CHECK(indigo_search_selected_post(&app.search) != NULL);
    CHECK(strcmp(indigo_search_selected_post(&app.search)->text, "Rivers before roads.") == 0);
    CHECK(indigo_search_row_post(&app.search, 0, INDIGO_SEARCH_ROWS) != NULL);

    /* "No posts matched" is distinct from not having searched. */
    indigo_search_begin_page(&app.search, false);
    indigo_app_post_search_loaded(&app, NULL, 0, "");
    CHECK(app.search.count == 0);
    CHECK(app.search.searched);
    CHECK(strcmp(app.search.status, "No posts matched that.") == 0);
}

/* A person's posts reuse the post list that post search fills, reached from
 * the profile. What matters is the subject travels with the request and the
 * previous list is dropped rather than relabelled. */
static void
test_author_posts(void)
{
    static indigo_app app;
    indigo_field f;
    indigo_post p[1];

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    snprintf(app.profile.handle, sizeof app.profile.handle, "rhi.example.social");
    app.profile.loaded = true;

    CHECK(indigo_layout_hit(INDIGO_SCREEN_PROFILE, 80, 183) == INDIGO_ACTION_POSTS);

    indigo_app_open_author_posts(&app, app.profile.handle);
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_AUTHOR);
    CHECK(indigo_search_is_posts(&app.search));
    /* No query box: there is nothing to type into an author's posts. */
    CHECK(!indigo_search_is_typed(&app.search));
    CHECK(strcmp(indigo_search_title(&app.search), "Posts") == 0);
    CHECK(app.search.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_AUTHOR_FEED);

    memset(p, 0, sizeof p);
    snprintf(p[0].uri, sizeof p[0].uri, "at://did:plc:a/app.bsky.feed.post/7");
    snprintf(p[0].text, sizeof p[0].text, "Rivers before roads.");
    snprintf(p[0].handle, sizeof p[0].handle, "rhi.example.social");
    indigo_app_post_search_loaded(&app, p, 1, "");
    CHECK(app.search.count == 1);
    CHECK(!app.search.loading);
    CHECK(strcmp(indigo_search_selected_post(&app.search)->text, "Rivers before roads.") == 0);

    /* Opening someone else's posts drops the first person's. */
    indigo_app_open_author_posts(&app, "someone.else.example");
    CHECK(app.search.count == 0);
    CHECK(strcmp(app.search.subject, "someone.else.example") == 0);

    /* A tap on the header box moves to the next tab and refetches. Someone
     * else's tabs skip likes; the signed-in account's do not. */
    indigo_app_take_request(&app, &f);
    app.search.loading = false;
    CHECK(app.search.tab == WF_PROFILE_TAB_POSTS);
    indigo_app_next_author_tab(&app);
    CHECK(app.search.tab == WF_PROFILE_TAB_REPLIES);
    CHECK(strcmp(indigo_search_title(&app.search), "Replies") == 0);
    CHECK(app.search.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_AUTHOR_FEED);
    app.search.loading = false;
    indigo_app_next_author_tab(&app);
    CHECK(app.search.tab == WF_PROFILE_TAB_MEDIA);
    app.search.loading = false;
    indigo_app_next_author_tab(&app);
    CHECK(app.search.tab == WF_PROFILE_TAB_POSTS);

    snprintf(app.signin.account, sizeof app.signin.account, "Me.Example");
    indigo_app_open_author_posts(&app, "me.example");
    app.search.tab = WF_PROFILE_TAB_MEDIA;
    app.search.loading = false;
    indigo_app_next_author_tab(&app);
    CHECK(app.search.tab == WF_PROFILE_TAB_LIKES);
    CHECK(strcmp(indigo_search_title(&app.search), "Likes") == 0);

    /* Opening a person afresh starts on their posts again. */
    indigo_app_open_author_posts(&app, "someone.else.example");
    CHECK(app.search.tab == WF_PROFILE_TAB_POSTS);
}

/* The pinned post costs no request: getProfile already returned the URI, and
 * opening it needs nothing more. */
static void
test_pinned_post(void)
{
    static indigo_app app;
    indigo_field f;
    indigo_rect r;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_PROFILE;
    snprintf(app.profile.handle, sizeof app.profile.handle, "rhi.example.social");
    app.profile.loaded = true;

    r = indigo_layout_button_rect(INDIGO_ACTION_PINNED);
    /* Nothing pinned yet: the row is still on screen but holds nothing to
     * open, so a touch there must not navigate anywhere. */
    app.profile.pinned_uri[0] = '\0';
    indigo_layout_hit(INDIGO_SCREEN_PROFILE, (int) (r.x + r.w / 2),
                      (int) (r.y + r.h / 2));
    CHECK(indigo_layout_hit(INDIGO_SCREEN_PROFILE, (int) (r.x + r.w / 2),
                            (int) (r.y + r.h / 2)) == INDIGO_ACTION_PINNED);

    /* Pinned: opening it requests the thread and no extra fetch of our own. */
    snprintf(app.profile.pinned_uri, sizeof app.profile.pinned_uri,
             "at://did:plc:abc/app.bsky.feed.post/3kqz9d2f7xw4");
    {
        indigo_input in = {.touch_pressed = true,
                           .touch_x = (int) (r.x + r.w / 2),
                           .touch_y = (int) (r.y + r.h / 2)};

        indigo_app_update(&app, &in);
    }
    CHECK(app.screen == INDIGO_SCREEN_THREAD);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_THREAD);
}

/* Curated lists reuse the search screen a third time: the lists themselves are
 * a third row type, and a list's members are people, so they reuse the actor
 * rows. What matters is the navigation chain stays honest -- a list row opens
 * members, a member row opens a profile -- and that opening a second list
 * drops the first's members rather than relabelling them. */
static void
test_list_management(void)
{
    static indigo_app app;
    indigo_field f;
    indigo_list list;

    CHECK(strcmp(indigo_list_purpose_label(INDIGO_LIST_PURPOSE_CURATE),
                 "Curation") == 0);
    CHECK(strcmp(indigo_list_purpose_label(INDIGO_LIST_PURPOSE_MODERATE),
                 "Moderation") == 0);
    CHECK(strcmp(indigo_list_purpose_next(INDIGO_LIST_PURPOSE_CURATE),
                 INDIGO_LIST_PURPOSE_MODERATE) == 0);
    CHECK(indigo_search_list_edit_valid("Friends", "People I know",
                                        INDIGO_LIST_PURPOSE_CURATE));
    CHECK(indigo_search_list_edit_valid("Quiet", "",
                                        INDIGO_LIST_PURPOSE_MODERATE));
    CHECK(!indigo_search_list_edit_valid("", "", INDIGO_LIST_PURPOSE_CURATE));
    CHECK(!indigo_search_list_edit_valid("Friends", "", "wrong"));

    indigo_app_init(&app);
    indigo_app_sign_in_succeeded(&app, "ewancroft.uk");
    (void) indigo_app_take_request(&app, &f);
    indigo_app_open_lists(&app);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_LISTS);
    memset(&list, 0, sizeof list);
    snprintf(list.name, sizeof list.name, "Rivers");
    snprintf(list.description, sizeof list.description, "Walkers");
    snprintf(list.uri, sizeof list.uri,
             "at://did:plc:me/app.bsky.graph.list/rivers");
    snprintf(list.purpose, sizeof list.purpose, INDIGO_LIST_PURPOSE_MODERATE);
    indigo_app_lists_loaded(&app, &list, 1, "");

    /* Y opens the editor on the selected list and keeps its purpose. */
    indigo_app_update(&app, &(indigo_input) {.like = true});
    CHECK(app.search.list_editing);
    CHECK(!app.search.list_creating);
    CHECK(strcmp(app.search.edit_name, "Rivers") == 0);
    CHECK(strcmp(app.search.edit_purpose, INDIGO_LIST_PURPOSE_MODERATE) == 0);

    /* Left/right on the purpose field cycles; A on Name asks for the keyboard. */
    indigo_app_update(&app, &(indigo_input) {.down = true});
    indigo_app_update(&app, &(indigo_input) {.down = true});
    indigo_app_update(&app, &(indigo_input) {.page_down = true});
    CHECK(strcmp(app.search.edit_purpose, INDIGO_LIST_PURPOSE_CURATE) == 0);
    app.search.list_field = 0;
    indigo_app_update(&app, &(indigo_input) {.confirm = true});
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_EDIT_LIST_NAME);

    /* Saving stages a request; main.c performs the write. */
    indigo_app_list_set_name(&app, "Rivers and roads");
    indigo_app_update(&app, &(indigo_input) {.like = true});
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_LIST_SAVE);
    CHECK(indigo_app_list_save(&app));
}

static void
test_lists(void)
{
    static indigo_app app;
    indigo_field f;
    indigo_list lists[2];
    indigo_actor members[2];
    indigo_input in;
    indigo_rect r;

    indigo_app_init(&app);
    indigo_app_sign_in_succeeded(&app, "ewancroft.uk");
    /* Signing in asks for the timeline; take it so requests stay free. */
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);

    /* Open the More menu the way the person does, then choose "Lists", which
     * sits between "Find posts" and "My profile". */
    r = indigo_layout_button_rect(INDIGO_ACTION_MENU);
    in = (indigo_input) {.touch_pressed = true, .touch_x = (int) (r.x + 4),
                         .touch_y = (int) (r.y + 4)};
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.items[5].kind == INDIGO_MENU_LISTS);
    /* Move to Lists (index 5) and confirm. */
    for (unsigned i = 0; i < 5; i++) {
        indigo_app_update(&app, &(indigo_input) {.down = true});
    }
    indigo_app_update(&app, &(indigo_input) {.confirm = true});
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_LISTS);
    CHECK(indigo_search_is_lists(&app.search));
    CHECK(!indigo_search_is_typed(&app.search));
    CHECK(strcmp(indigo_search_title(&app.search), "Lists") == 0);
    CHECK(app.search.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_LISTS);

    memset(lists, 0, sizeof lists);
    snprintf(lists[0].name, sizeof lists[0].name, "Rivers");
    snprintf(lists[0].description, sizeof lists[0].description,
             "People who walk the Welsh borders.");
    snprintf(lists[0].uri, sizeof lists[0].uri,
             "at://did:plc:me/app.bsky.graph.list/riverfolk");
    snprintf(lists[1].name, sizeof lists[1].name, "Stones");
    snprintf(lists[1].uri, sizeof lists[1].uri,
             "at://did:plc:me/app.bsky.graph.list/oldstones");
    indigo_app_lists_loaded(&app, lists, 2, "");
    CHECK(app.search.count == 2);
    CHECK(!app.search.loading);
    CHECK(strcmp(indigo_search_selected_list(&app.search)->name, "Rivers") == 0);
    CHECK(indigo_search_row_list(&app.search, 0, INDIGO_SEARCH_ROWS) != NULL);
    CHECK(indigo_search_row_list(&app.search, 2, INDIGO_SEARCH_ROWS) == NULL);

    /* SEL opens the selected list's members, carrying its name as the title. */
    in = (indigo_input) {.refresh = true};
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_LIST_MEMBERS);
    CHECK(strcmp(indigo_search_title(&app.search), "Members") == 0);
    CHECK(strcmp(app.search.subject, "Rivers") == 0);
    CHECK(app.search.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_LIST_MEMBERS);
    CHECK(strcmp(app.request_list_uri, "at://did:plc:me/app.bsky.graph.list/riverfolk") == 0);

    /* Members are actors: the same loaded call and accessors as the people
     * lists, because the result type is the same. */
    memset(members, 0, sizeof members);
    snprintf(members[0].handle, sizeof members[0].handle, "rhi.example.social");
    snprintf(members[0].display_name, sizeof members[0].display_name, "Rhiannon");
    snprintf(members[1].handle, sizeof members[1].handle, "rhibear.example.social");
    indigo_app_search_loaded(&app, members, 2, "");
    CHECK(app.search.count == 2);
    CHECK(!app.search.loading);
    CHECK(strcmp(indigo_search_selected(&app.search)->handle, "rhi.example.social") == 0);

    /* SEL on a member opens their profile, not another list. */
    in = (indigo_input) {.refresh = true};
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_PROFILE);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_PROFILE);
    CHECK(strcmp(app.request_post_uri, "rhi.example.social") == 0);

    /* Back twice returns to the lists, which are still held: the lists array
     * is not cleared by viewing members. */
    indigo_app_update(&app, &(indigo_input) {.back = true});
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_LIST_MEMBERS);
    indigo_app_update(&app, &(indigo_input) {.back = true});
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_LISTS);
    CHECK(app.search.count == 2);
    CHECK(strcmp(indigo_search_selected_list(&app.search)->name, "Rivers") == 0);

    /* Opening a different list drops the first's members. */
    indigo_app_open_list_members(&app, lists[1].uri, lists[1].name);
    CHECK(app.search.kind == INDIGO_SEARCH_LIST_MEMBERS);
    CHECK(app.search.count == 0);
    CHECK(app.search.loading);
    CHECK(strcmp(app.search.subject, "Stones") == 0);
}

static void
test_feeds(void)
{
    static indigo_app app;
    indigo_field f;
    indigo_list feeds[2];
    indigo_input in;

    indigo_app_init(&app);
    indigo_app_sign_in_succeeded(&app, "ewancroft.uk");
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);

    /* "Feeds" sits between "Lists" and "My profile". */
    in = (indigo_input) {.touch_pressed = true};
    in.touch_x = 4;
    in.touch_y = 4;
    app.screen = INDIGO_SCREEN_HOME;
    {
        indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_MENU);

        in.touch_x = (int) (r.x + 4);
        in.touch_y = (int) (r.y + 4);
    }
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_MENU);
    CHECK(app.menu.items[6].kind == INDIGO_MENU_FEEDS);
    /* Move to Feeds (index 6) and confirm. */
    for (unsigned i = 0; i < 6; i++) {
        indigo_app_update(&app, &(indigo_input) {.down = true});
    }
    indigo_app_update(&app, &(indigo_input) {.confirm = true});
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_FEEDS);
    CHECK(indigo_search_is_lists(&app.search));
    CHECK(strcmp(indigo_search_title(&app.search), "Feeds") == 0);
    CHECK(app.search.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_FEEDS);

    memset(feeds, 0, sizeof feeds);
    snprintf(feeds[0].name, sizeof feeds[0].name, "Quiet posters");
    snprintf(feeds[0].uri, sizeof feeds[0].uri,
             "at://did:plc:me/app.bsky.feed.generator/quiet");
    snprintf(feeds[1].name, sizeof feeds[1].name, "Moon photos");
    snprintf(feeds[1].uri, sizeof feeds[1].uri,
             "at://did:plc:me/app.bsky.feed.generator/moon");
    indigo_app_feeds_loaded(&app, feeds, 2, "");
    CHECK(app.search.count == 2);
    CHECK(!app.search.loading);
    CHECK(strcmp(indigo_search_selected_list(&app.search)->name, "Quiet posters") == 0);

    /* SEL opens the feed on the home screen, and the request is the feed. */
    indigo_app_update(&app, &(indigo_input) {.refresh = true});
    CHECK(app.screen == INDIGO_SCREEN_HOME);
    CHECK(strcmp(app.feed_name, "Quiet posters") == 0);
    CHECK(app.timeline.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_FEED);
    CHECK(strcmp(app.request_feed_uri, feeds[0].uri) == 0);

    /* Refresh on a feed view refreshes the feed, not the timeline. */
    indigo_timeline_finish_fetch(&app.timeline, "");
    indigo_app_update(&app, &(indigo_input) {.refresh = true});
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_FEED);

    /* B returns to the picker, and the home screen goes back to the
     * Following timeline. */
    indigo_timeline_finish_fetch(&app.timeline, "");
    indigo_app_update(&app, &(indigo_input) {.back = true});
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_FEEDS);
    CHECK(app.feed_uri[0] == '\0');
    CHECK(app.timeline.loading);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_TIMELINE_REFRESH);

    /* Opening a different feed drops the first's posts. */
    indigo_timeline_finish_fetch(&app.timeline, "");
    app.search.selected = 1;
    indigo_app_update(&app, &(indigo_input) {.refresh = true});
    CHECK(app.screen == INDIGO_SCREEN_HOME);
    CHECK(strcmp(app.feed_name, "Moon photos") == 0);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_FEED);

    /* The bottom-right button does what B does: from a feed view it is the
     * picker, not the menu. */
    indigo_timeline_finish_fetch(&app.timeline, "");
    {
        indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_MENU);

        indigo_app_update(&app,
                          &(indigo_input) {.touch_pressed = true,
                                           .touch_x = (int) (r.x + 4),
                                           .touch_y = (int) (r.y + 4)});
    }
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
    CHECK(app.search.kind == INDIGO_SEARCH_FEEDS);
    CHECK(app.feed_uri[0] == '\0');
}

static void
test_settings_screen(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_field f;

    indigo_app_init(&app);
    indigo_app_open_settings(&app);
    CHECK(app.screen == INDIGO_SCREEN_SETTINGS);
    CHECK(app.settings_selected == 0);

    /* The grid is two columns by four rows: Down moves a whole row, while
     * Right and Left move between the columns of the current row. */
    in.down = true;
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 2);
    in = (indigo_input) {0};
    in.up = true;
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 0);
    in = (indigo_input) {0};
    in.right = true;
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 1);
    in = (indigo_input) {0};
    in.left = true;
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 0);
    in = (indigo_input) {0};
    in.right = true;
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 1);

    /* Toggle text scale with A button (NORMAL -> LARGE). */
    in = (indigo_input) {0};
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(app.settings.text_scale == INDIGO_TEXT_SCALE_LARGE);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_SAVE_SETTINGS);

    /* Toggle theme with touch on Row 0. */
    in = (indigo_input) {0};
    indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_SETTINGS_ROW0);
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 0);
    CHECK(app.settings.theme == INDIGO_THEME_LIGHT);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_SAVE_SETTINGS);

    /* A second tap goes back to Dark instead of cycling through a third
     * "Auto" state the screen cannot honour. */
    in = (indigo_input) {0};
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(app.settings.theme == INDIGO_THEME_DARK);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_SAVE_SETTINGS);

    /* The last settings row is reachable and toggles the setting it names,
     * rather than the diagnostics switch the row used to be. */
    in = (indigo_input) {0};
    in.touch_pressed = true;
    r = indigo_layout_button_rect(INDIGO_ACTION_SETTINGS_ROW5);
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 5);
    CHECK(app.settings.alt_text);
    CHECK(indigo_app_take_request(&app, &f) == INDIGO_REQUEST_SAVE_SETTINGS);
    /* The rows after it kept their own settings: the new row is inserted, so a
     * diagnostics switch is still on row 6 and not somewhere new. */
    CHECK(app.settings.diagnostics);
    r = indigo_layout_button_rect(INDIGO_ACTION_SETTINGS_ROW6);
    in = (indigo_input) {0};
    in.touch_pressed = true;
    in.touch_x = (int) (r.x + 4);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 6);
    CHECK(!app.settings.diagnostics);
    CHECK(app.settings.alt_text);
    indigo_app_take_request(&app, &f);
    /* Down past the last row stays on the last row. */
    app.settings_selected = 7;
    in = (indigo_input) {0};
    in.down = true;
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 7);
    /* Back to the first row for the rest of this test, which goes on to touch
     * just outside row 0. */
    app.settings_selected = 0;
    r = indigo_layout_button_rect(INDIGO_ACTION_SETTINGS_ROW0);

    /* Test large_targets touch target expansion: touch 2px outside normal rect. */
    app.settings.large_targets = true;
    in = (indigo_input) {0};
    in.touch_pressed = true;
    in.touch_x = (int) (r.x - 2);
    in.touch_y = (int) (r.y + 4);
    indigo_app_update(&app, &in);
    CHECK(app.settings_selected == 0);

    /* Exit settings back with B button. */
    in = (indigo_input) {0};
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_SIGNIN);
}

/* Credits is the stack's repository list. Both displays are checked: the top
 * carries every full address, and the bottom names the projects and has the
 * only control the screen offers. */
static void
test_credits_screen(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;

    CHECK(indigo_credit_repo_count() == 5);
    CHECK(strcmp(indigo_credit_repo_at(0)->url,
                 "https://github.com/ewanc26/cobalt") == 0);
    CHECK(strcmp(indigo_credit_repo_at(4)->url,
                 "https://github.com/ewanc26/channel-blue") == 0);
    CHECK(indigo_credit_repo_at(5) == NULL);

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    indigo_app_open_credits(&app);
    CHECK(app.screen == INDIGO_SCREEN_CREDITS);

    indigo_layout_build(&app, &in, &top, &bottom);
    for (unsigned i = 0; i < indigo_credit_repo_count(); i++) {
        CHECK(text_has(&top, indigo_credit_repo_at(i)->name));
        CHECK(text_has(&top, indigo_credit_repo_at(i)->url));
    }
    CHECK(text_has(&bottom, "Every repository address is printed"));
    CHECK(text_has(&bottom, "https://github.com/ewanc26"));

    /* The Back button is the one target, and B returns to the screen that
     * opened Credits. */
    CHECK(indigo_layout_hit_settings(INDIGO_SCREEN_CREDITS, false, 250, 20) ==
          INDIGO_ACTION_BACK);
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_HOME);
}

/* --- images ------------------------------------------------------------- */

/* A fake decode result: the cache never looks inside the pixels, so a block of
 * bytes is enough to exercise ownership. Freed by the cache on eviction and on
 * clear, which is why these are malloc'd rather than static. */
static uint8_t *
fake_pixels(unsigned w, unsigned h)
{
    return malloc((size_t) w * h * 4u);
}

static void
test_canvas_image_dedupes_by_url(void)
{
    indigo_canvas c;

    indigo_canvas_init(&c, 100, 50);
    CHECK(indigo_canvas_image(&c, 0, 0, 8, 8, "https://cdn.example/a.jpg", 0x112233ff));
    CHECK(indigo_canvas_image(&c, 10, 0, 8, 8, "https://cdn.example/a.jpg", 0x112233ff));
    CHECK(indigo_canvas_image(&c, 20, 0, 8, 8, "https://cdn.example/b.jpg", 0));
    CHECK(c.image_count == 2);
    CHECK(c.cmds[0].kind == INDIGO_CMD_IMAGE && c.cmds[1].kind == INDIGO_CMD_IMAGE);
    /* The same avatar on two rows is one entry, and both commands point at it:
     * otherwise one screen's repeated avatar would exhaust the entry budget. */
    CHECK(c.cmds[0].image_index == 0 && c.cmds[1].image_index == 0);
    CHECK(c.cmds[2].image_index == 1);
    CHECK(strcmp(c.images[0].url, "https://cdn.example/a.jpg") == 0);
    CHECK(c.images[0].placeholder == 0x112233ff);
    CHECK(!c.overflow);
}

static void
test_canvas_image_refuses_unusable_urls(void)
{
    indigo_canvas c;
    char long_url[INDIGO_CANVAS_IMAGE_URL_MAX + 8];

    indigo_canvas_init(&c, 100, 50);
    CHECK(!indigo_canvas_image(&c, 0, 0, 8, 8, "", 0));
    CHECK(!indigo_canvas_image(&c, 0, 0, 8, 8, NULL, 0));
    CHECK(c.overflow);
    CHECK(c.count == 0 && c.image_count == 0);

    /* A URL the cache could not hold anyway: refused here rather than drawn
     * from a truncated key that would never match. */
    memset(long_url, 'a', sizeof long_url - 1);
    long_url[sizeof long_url - 1] = '\0';
    indigo_canvas_init(&c, 100, 50);
    CHECK(!indigo_canvas_image(&c, 0, 0, 8, 8, long_url, 0));
    CHECK(c.overflow && c.count == 0);
}

static void
test_canvas_image_entry_cap(void)
{
    indigo_canvas c;
    char url[64];

    indigo_canvas_init(&c, 400, 240);
    for (unsigned i = 0; i < INDIGO_CANVAS_MAX_IMAGES; i++) {
        snprintf(url, sizeof url, "https://cdn.example/%u.jpg", i);
        CHECK(indigo_canvas_image(&c, 0, 0, 4, 4, url, 0));
    }
    snprintf(url, sizeof url, "https://cdn.example/one-too-many.jpg");
    CHECK(!indigo_canvas_image(&c, 0, 0, 4, 4, url, 0));
    CHECK(c.overflow);
    CHECK(c.image_count == INDIGO_CANVAS_MAX_IMAGES);
}

static void
test_media_claim_and_publish(void)
{
    indigo_media_cache c;
    unsigned gen = 0;
    unsigned spare = 99;

    indigo_media_init(&c);
    CHECK(indigo_media_ready(&c, "https://cdn.example/a.jpg") == -1);

    CHECK(indigo_media_claim(&c, "https://cdn.example/a.jpg", 0, &gen) >= 0);
    CHECK(gen != 0);
    CHECK(c.slots[0].state == INDIGO_MEDIA_LOADING);
    CHECK(c.slots[0].generation == gen);
    CHECK(indigo_media_known(&c, "https://cdn.example/a.jpg"));
    /* A second claim for a URL already in flight would be a second fetch of
     * the same image, which is what a per-frame request turns into without
     * this. It also hands back no generation at all, so a caller cannot
     * publish against a claim that never happened. */
    CHECK(indigo_media_claim(&c, "https://cdn.example/a.jpg", 0, &spare) == -1);
    CHECK(spare == 0);

    CHECK(indigo_media_publish(&c, 0, gen, fake_pixels(8, 8), 8, 8));
    CHECK(c.slots[0].state == INDIGO_MEDIA_READY);
    CHECK(c.slots[0].width == 8 && c.slots[0].height == 8);
    CHECK(c.bytes == 8u * 8u * 4u);
    CHECK(indigo_media_ready(&c, "https://cdn.example/a.jpg") == 0);
    CHECK(c.hits == 1 && c.misses == 1);

    indigo_media_clear(&c);
    CHECK(c.bytes == 0);
    for (unsigned i = 0; i < INDIGO_MEDIA_SLOTS; i++) {
        CHECK(c.slots[i].state == INDIGO_MEDIA_EMPTY);
    }
    /* A clear frees what was resident and leaves the counters, which are
     * diagnostics rather than state. */
    CHECK(c.hits == 1 && c.loads == 1);
}

static void
test_media_rejects_stale_result(void)
{
    indigo_media_cache c;
    unsigned gen = 0;
    int slot;
    uint8_t *pixels;

    indigo_media_init(&c);
    slot = indigo_media_claim(&c, "https://cdn.example/a.jpg", 0, &gen);
    CHECK(slot >= 0);

    /* A result for the wrong generation is a fetch that finished after its
     * slot was reused. It must be refused, and the caller keeps its pixels. */
    pixels = fake_pixels(8, 8);
    CHECK(!indigo_media_publish(&c, slot, gen + 1, pixels, 8, 8));
    CHECK(c.slots[slot].state == INDIGO_MEDIA_LOADING);
    free(pixels);

    /* A slot index that was never claimed, and one out of range. */
    pixels = fake_pixels(8, 8);
    CHECK(!indigo_media_publish(&c, -1, gen, pixels, 8, 8));
    CHECK(!indigo_media_publish(&c, INDIGO_MEDIA_SLOTS, gen, pixels, 8, 8));
    free(pixels);

    /* A decoder that ignored its own cap must not be able to spend the
     * budget: the size check is the last line, not the first. It is the
     * thumbnail cap, not the avatar one -- a large image is legitimate, an
     * enormous one is not. */
    pixels = fake_pixels(8, 8);
    CHECK(!indigo_media_publish(&c, slot, gen, pixels, INDIGO_MEDIA_THUMB_DIM + 1, 8));
    free(pixels);

    CHECK(indigo_media_publish(&c, slot, gen, fake_pixels(8, 8), 8, 8));
    indigo_media_clear(&c);
}

static void
test_media_failed_url_is_not_refetched(void)
{
    indigo_media_cache c;
    unsigned gen = 0;
    int slot;

    indigo_media_init(&c);
    slot = indigo_media_claim(&c, "https://cdn.example/gone.jpg", 0, &gen);
    CHECK(slot >= 0);
    indigo_media_fail(&c, slot, gen);
    CHECK(c.slots[slot].state == INDIGO_MEDIA_FAILED);
    CHECK(c.failures == 1);
    CHECK(indigo_media_ready(&c, "https://cdn.example/gone.jpg") == -1);
    /* Still known, so the loader does not ask again every frame for a URL
     * that just failed. Only a clear makes it eligible. */
    CHECK(indigo_media_known(&c, "https://cdn.example/gone.jpg"));
    CHECK(indigo_media_claim(&c, "https://cdn.example/gone.jpg", 0, &gen) == -1);
    indigo_media_clear(&c);
    CHECK(indigo_media_claim(&c, "https://cdn.example/gone.jpg", 0, &gen) >= 0);
    indigo_media_clear(&c);

    /* A failure for a slot that is no longer in flight is ignored rather than
     * marking whatever took its place. */
    CHECK(indigo_media_claim(&c, "https://cdn.example/a.jpg", 0, &gen) >= 0);
    indigo_media_fail(&c, 0, gen + 99);
    CHECK(c.slots[0].state == INDIGO_MEDIA_LOADING);
    indigo_media_clear(&c);
}

static void
test_media_eviction_prefers_least_recently_used(void)
{
    indigo_media_cache c;
    unsigned gen = 0;
    int first;

    indigo_media_init(&c);
    /* Fill every slot, then touch them oldest-first so the one to go is
     * knowable. */
    for (unsigned i = 0; i < INDIGO_MEDIA_SLOTS; i++) {
        char url[64];

        snprintf(url, sizeof url, "https://cdn.example/%u.jpg", i);
        CHECK(indigo_media_claim(&c, url, 0, &gen) >= 0);
        CHECK(indigo_media_publish(&c, (int) i, gen, fake_pixels(8, 8), 8, 8));
    }
    for (unsigned i = 0; i < INDIGO_MEDIA_SLOTS; i++) {
        char url[64];

        snprintf(url, sizeof url, "https://cdn.example/%u.jpg", i);
        CHECK(indigo_media_ready(&c, url) == (int) i);
    }
    first = indigo_media_claim(&c, "https://cdn.example/new.jpg", 0, &gen);
    CHECK(first == 0);
    CHECK(c.evictions == 1);
    CHECK(c.slots[0].state == INDIGO_MEDIA_LOADING);
    CHECK(strcmp(c.slots[0].url, "https://cdn.example/new.jpg") == 0);
    /* The byte total never doubles: the evicted image's bytes came off before
     * the new one went on. */
    CHECK(c.bytes == (unsigned) INDIGO_MEDIA_SLOTS * 8u * 8u * 4u - 8u * 8u * 4u);
    indigo_media_clear(&c);
    CHECK(c.bytes == 0);
}

static void
test_media_never_evicts_in_flight(void)
{
    indigo_media_cache c;
    unsigned gen = 0;

    indigo_media_init(&c);
    for (unsigned i = 0; i < INDIGO_MEDIA_SLOTS; i++) {
        char url[64];

        snprintf(url, sizeof url, "https://cdn.example/%u.jpg", i);
        CHECK(indigo_media_claim(&c, url, 0, &gen) >= 0);
    }
    /* Every slot is fetching. Taking one would throw away a request already
     * paid for, so the claim is refused and the caller carries on without an
     * image. */
    CHECK(indigo_media_claim(&c, "https://cdn.example/one-too-many.jpg", 0, &gen) == -1);
    indigo_media_clear(&c);
}

static void
test_media_byte_budget(void)
{
    indigo_media_cache c;
    unsigned gens[INDIGO_MEDIA_SLOTS];
    const unsigned dim = INDIGO_MEDIA_THUMB_DIM;
    const unsigned per_image = dim * dim * 4u;
    unsigned at_cap = 0;

    /* The test uses the decode cap a thumbnail asks for, because a budget that
     * fits every slot at the avatar size would never be reached and would
     * prove nothing. */
    CHECK(per_image * (INDIGO_MEDIA_BYTES_MAX / per_image + 1) > INDIGO_MEDIA_BYTES_MAX);
    CHECK(INDIGO_MEDIA_THUMB_DIM * INDIGO_MEDIA_THUMB_DIM * 4u *
              INDIGO_MEDIA_SLOTS > INDIGO_MEDIA_BYTES_MAX);

    indigo_media_init(&c);
    /* Claim every slot first, so eviction has to make room at publish time
     * rather than at claim time: the decoded size is not known until then.
     * Every claim hands out its own generation, so they are kept. */
    for (unsigned i = 0; i < INDIGO_MEDIA_SLOTS; i++) {
        char url[64];

        snprintf(url, sizeof url, "https://cdn.example/%u.jpg", i);
        CHECK(indigo_media_claim(&c, url, 0, &gens[i]) >= 0);
    }
    for (unsigned i = 0; i < INDIGO_MEDIA_SLOTS; i++) {
        uint8_t *pixels = fake_pixels(dim, dim);

        if (indigo_media_publish(&c, (int) i, gens[i], pixels, dim, dim)) {
            at_cap++;
        } else {
            /* Over budget with nothing left to evict: the pixels are still the
             * caller's to free. */
            free(pixels);
        }
    }
    CHECK(c.bytes <= INDIGO_MEDIA_BYTES_MAX);
    CHECK(c.bytes % per_image == 0);
    /* Every publish succeeded, because each one evicted an older image to make
     * room: the decode sizes are the same, so the resident count is what the
     * budget actually caps, and it is fewer than the slots. That is what makes
     * the budget a real bound rather than a number that never bites. */
    CHECK(c.evictions > 0);
    CHECK(c.bytes / per_image < INDIGO_MEDIA_SLOTS);
    CHECK(at_cap == INDIGO_MEDIA_SLOTS);
    /* The most recent images are the ones kept, and the oldest went first. */
    CHECK(indigo_media_ready(&c, "https://cdn.example/0.jpg") < 0);
    CHECK(indigo_media_ready(&c, "https://cdn.example/23.jpg") >= 0);
    indigo_media_clear(&c);
    CHECK(c.bytes == 0);
}

static void
test_media_claim_guards(void)
{
    indigo_media_cache c;
    unsigned gen = 1234;
    char long_url[INDIGO_MEDIA_URL_MAX + 8];

    indigo_media_init(&c);
    CHECK(indigo_media_claim(&c, "", 0, &gen) == -1);
    CHECK(indigo_media_claim(&c, NULL, 0, &gen) == -1);
    CHECK(indigo_media_claim(&c, "https://cdn.example/a.jpg", 0, NULL) == -1);
    CHECK(indigo_media_ready(&c, "") == -1);
    CHECK(!indigo_media_known(&c, ""));
    CHECK(!indigo_media_known(&c, NULL));

    /* One byte over what the cache stores is refused rather than truncated: a
     * truncated key would never match the URL the layout asks for again. */
    memset(long_url, 'b', sizeof long_url - 1);
    long_url[sizeof long_url - 1] = '\0';
    CHECK(indigo_media_claim(&c, long_url, 0, &gen) == -1);
    CHECK(indigo_media_ready(&c, long_url) == -1);
}

static void
test_media_placeholder_colour(void)
{
    uint32_t a = indigo_media_placeholder_color("https://cdn.example/alice.jpg");
    uint32_t b = indigo_media_placeholder_color("https://cdn.example/alice.jpg");
    uint32_t other = indigo_media_placeholder_color("https://cdn.example/bob.jpg");

    CHECK(a == b);
    CHECK((a & 0xff) == 255);
    /* Two accounts must be able to look different: a column of identical
     * placeholders reads as one voice. */
    CHECK(a != other);
    /* And the ramp has to be wide enough for that to hold in general. A hue
     * step with a binary choice inside each sector produces six colours, and
     * two accounts collide on one often enough to defeat the point. */
    {
        uint32_t seen[64];
        char url[64];
        unsigned distinct = 0;

        for (unsigned i = 0; i < 64; i++) {
            unsigned duplicate = 0;

            snprintf(url, sizeof url, "https://cdn.example/%u.jpg", i);
            seen[i] = indigo_media_placeholder_color(url);
            for (unsigned k = 0; k < distinct; k++) {
                duplicate += seen[k] == seen[i];
            }
            if (!duplicate) {
                seen[distinct++] = seen[i];
            }
        }
        /* Some collisions are expected -- 64 hashes into 360 hues collide by
         * the birthday bound, and two accounts sharing a placeholder is
         * harmless. What has to hold is that the ramp is a ramp: picking a
         * binary position inside each 60-degree sector gives six colours for
         * the whole of the wheel, and that is far too few to tell a column of
         * accounts apart. */
        CHECK(distinct >= 40);
    }
    /* Deterministic across processes, so a placeholder does not change colour
     * between two frames of the same screen. */
    CHECK(indigo_media_placeholder_color("") == indigo_media_placeholder_color(""));
}

static void
test_layout_draws_avatars(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    const char *url = "https://cdn.example/img/avatar/plain/did:plc:one/avatar@jpeg";
    unsigned top_images = 0;
    unsigned bottom_images = 0;

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_HOME;
    snprintf(app.timeline.posts[0].avatar, sizeof app.timeline.posts[0].avatar, "%s", url);
    indigo_copy_utf8(app.timeline.posts[0].display_name,
                     sizeof app.timeline.posts[0].display_name, "Ada");
    app.timeline.count = 1;

    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!top.overflow && !bottom.overflow);
    for (unsigned i = 0; i < top.count; i++) {
        top_images += top.cmds[i].kind == INDIGO_CMD_IMAGE ? 1u : 0u;
    }
    for (unsigned i = 0; i < bottom.count; i++) {
        bottom_images += bottom.cmds[i].kind == INDIGO_CMD_IMAGE ? 1u : 0u;
    }
    /* The selected post's avatar on the top screen, and the same avatar on the
     * row for it on the bottom screen. Both name the same URL, so they share
     * one entry per canvas. */
    CHECK(top_images == 1);
    CHECK(bottom_images == 1);
    CHECK(top.image_count == 1);
    CHECK(strcmp(top.images[0].url, url) == 0);
    /* The placeholder is part of the command, so both backends draw the same
     * thing before the pixels arrive. */
    CHECK(top.cmds[0].kind != INDIGO_CMD_IMAGE || top.images[0].placeholder != 0);

    /* With no avatar on the post, no image command is emitted at all: an
     * account that has set no picture is not a missing picture. */
    app.timeline.posts[0].avatar[0] = '\0';
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(top.image_count == 0);
    CHECK(bottom.image_count == 0);

    /* The profile and the people rows carry avatars too. */
    indigo_copy_utf8(app.profile.avatar, sizeof app.profile.avatar, url);
    app.profile.loaded = true;
    indigo_copy_utf8(app.profile.display_name, sizeof app.profile.display_name, "Ada");
    app.screen = INDIGO_SCREEN_PROFILE;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(top.image_count == 1);

    app.screen = INDIGO_SCREEN_SEARCH;
    app.search.kind = INDIGO_SEARCH_PEOPLE;
    app.search.count = 1;
    app.search.searched = true;
    indigo_copy_utf8(app.search.results.actors[0].handle,
                     sizeof app.search.results.actors[0].handle, "ada.test");
    indigo_copy_utf8(app.search.results.actors[0].avatar,
                     sizeof app.search.results.actors[0].avatar, url);
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(bottom.image_count == 1);
}

/* ---------------------------------------------------------------------------
 * The full-size image viewer
 * ------------------------------------------------------------------------- */

/* A post with a picture on it, the way the appview describes one: a kind, a
 * declared aspect, a CDN thumbnail URL and the author's description. */
static void
with_image(indigo_post *p, unsigned w, unsigned h, unsigned count, const char *alt)
{
    p->embed_kind = INDIGO_EMBED_IMAGE;
    p->embed_w = (unsigned char) w;
    p->embed_h = (unsigned char) h;
    p->embed_count = (unsigned char) count;
    snprintf(p->embed_thumb, sizeof p->embed_thumb,
             "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:one/river@jpeg");
    indigo_copy_utf8(p->embed_alt, sizeof p->embed_alt, alt);
}

static void
test_image_viewer_opens_from_the_selected_post(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "a river");

    with_image(&p, 3, 4, 4, "The river at dawn.");
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    app.thread_focus = 0;
    CHECK(indigo_timeline_append(&app.thread, &p));
    app.thread.selected = 0;

    CHECK(indigo_app_open_image(&app));
    CHECK(app.screen == INDIGO_SCREEN_IMAGE);
    CHECK(strcmp(app.image.url, p.embed_thumb) == 0);
    CHECK(strcmp(app.image.alt, "The river at dawn.") == 0);
    CHECK(app.image.aspect_w == 3 && app.image.aspect_h == 4);
    CHECK(app.image.count == 4);

    /* B leaves, and leaves for the screen it was opened from rather than for
     * Home: the viewer is pushed like any other screen. */
    in.back = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_THREAD);
}

static void
test_image_viewer_needs_an_image(void)
{
    static indigo_app app;
    indigo_post plain = make_post("at://a/app.bsky.feed.post/1", "no picture");
    indigo_post card = make_post("at://a/app.bsky.feed.post/2", "a link");

    card.embed_kind = INDIGO_EMBED_LINK;
    indigo_copy_utf8(card.embed_uri, sizeof card.embed_uri, "https://example.com");

    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    CHECK(indigo_timeline_append(&app.thread, &plain));
    app.thread.count = 1;

    /* Nothing to open, and the screen must not change: a link card and a post
     * with no embed are both things the viewer cannot show. */
    CHECK(!indigo_app_open_image(&app));
    CHECK(app.screen == INDIGO_SCREEN_THREAD);

    /* An image post with no URL is the third way to have nothing to show, and
     * the reason this is about the pair rather than the kind alone. */
    app.thread.posts[0] = card;
    with_image(&app.thread.posts[0], 4, 3, 1, "");
    app.thread.posts[0].embed_thumb[0] = '\0';
    CHECK(!indigo_app_open_image(&app));
    CHECK(app.screen == INDIGO_SCREEN_THREAD);

    /* And with no post selected at all. */
    app.thread.count = 0;
    app.thread.selected = 0;
    CHECK(!indigo_app_open_image(&app));
}

static void
test_image_viewer_holds_a_copy(void)
{
    static indigo_app app;
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "a river");

    with_image(&p, 16, 9, 1, "");
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    CHECK(indigo_timeline_append(&app.thread, &p));

    CHECK(indigo_app_open_image(&app));
    /* The list it came from keeps paging and will reuse that slot, so the
     * viewer cannot be looking at it. */
    indigo_timeline_clear(&app.thread);
    CHECK(strcmp(app.image.url, p.embed_thumb) == 0);
    CHECK(app.screen == INDIGO_SCREEN_IMAGE);
}

static void
test_image_viewer_from_search_results(void)
{
    static indigo_app app;
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "a river");

    with_image(&p, 1, 1, 1, "");
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_SEARCH;
    app.search.kind = INDIGO_SEARCH_POSTS;
    app.search.results.posts[0] = p;
    app.search.count = 1;

    CHECK(indigo_app_open_image(&app));
    CHECK(app.screen == INDIGO_SCREEN_IMAGE);

    /* An actor row has no picture, and opening one from it has to be a no-op
     * rather than reaching into the union and reading a name as a URL. */
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_SEARCH;
    app.search.kind = INDIGO_SEARCH_FOLLOWERS;
    indigo_copy_utf8(app.search.results.actors[0].handle, sizeof app.search.results.actors[0].handle,
                     "rhi.example.social");
    app.search.count = 1;
    CHECK(!indigo_app_open_image(&app));
    CHECK(app.screen == INDIGO_SCREEN_SEARCH);
}

static void
test_image_button_is_offered_only_when_there_is_an_image(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_rect image = indigo_layout_button_rect(INDIGO_ACTION_IMAGE);
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "a river");
    int x = (int) (image.x + image.w / 2);
    int y = (int) (image.y + image.h / 2);

    with_image(&p, 3, 4, 1, "");
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    CHECK(indigo_timeline_append(&app.thread, &p));

    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&bottom, "Image"));
    CHECK(indigo_layout_hit(INDIGO_SCREEN_THREAD, x, y) == INDIGO_ACTION_IMAGE);

    /* With no picture to open the button is gone from the screen, which is the
     * part a thumb can see. The rectangle stays in the screen's action list --
     * hit testing is per screen and does not know what is selected -- so what
     * has to refuse is the handler, and that is checked where the handler is. */
    app.thread.posts[0].embed_thumb[0] = '\0';
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!text_has(&bottom, "Image"));
    CHECK(indigo_app_image_source(&app) == NULL || !indigo_post_has_image(
                                                      indigo_app_image_source(&app)));

    /* Moving the selection to a post with a picture brings the button back,
     * because it follows the selection rather than the screen. */
    app.thread.posts[1] = p;
    app.thread.count = 2;
    app.thread.selected = 1;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&bottom, "Image"));

    /* And the timeline and a post result offer it too, since both draw the
     * selected post's picture. */
    app.screen = INDIGO_SCREEN_HOME;
    app.timeline.posts[0] = p;
    app.timeline.count = 1;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&bottom, "Image"));

    app.screen = INDIGO_SCREEN_SEARCH;
    app.search.kind = INDIGO_SEARCH_POSTS;
    app.search.results.posts[0] = p;
    app.search.count = 1;
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&bottom, "Image"));
}

static void
test_image_button_keeps_the_header_bar_readable(void)
{
    indigo_rect image = indigo_layout_button_rect(INDIGO_ACTION_IMAGE);
    indigo_rect back = indigo_layout_button_rect(INDIGO_ACTION_BACK);

    CHECK(!overlap(image, back));
    CHECK(image.x + image.w <= INDIGO_BOTTOM_WIDTH);
    CHECK(image.y + image.h <= INDIGO_BOTTOM_HEIGHT);
    /* Clear of the longest title the header bar draws at its own scale. The
     * bar is the one place on this screen with no room to be generous, and a
     * button drawn over the screen's own name is two controls in one place. */
    CHECK(image.x >= 14.0f + 8.0f * INDIGO_CHAR_WIDTH * 0.75f);
    /* Tall enough to hit, like every other button here. */
    CHECK(image.h >= 34.0f);
}

static void
test_image_viewer_draws_the_picture_at_the_screen(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    const indigo_cmd *cmd;
    static const struct {
        unsigned w;
        unsigned h;
        float expect_w;
        float expect_h;
    } shapes[] = {
        {3, 4, 180.0f, 240.0f},  /* portrait: the height is the limit */
        {16, 9, 400.0f, 225.0f}, /* landscape: the width is */
        {1, 1, 240.0f, 240.0f},  /* square: the height decides */
        {0, 0, 240.0f, 240.0f},  /* undeclared: treated as square */
    };

    for (unsigned i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
        indigo_post p = make_post("at://a/app.bsky.feed.post/1", "a river");

        with_image(&p, shapes[i].w, shapes[i].h, 1, "");
        indigo_app_init(&app);
        app.screen = INDIGO_SCREEN_THREAD;
        CHECK(indigo_timeline_append(&app.thread, &p));
        CHECK(indigo_app_open_image(&app));

        indigo_layout_build(&app, &in, &top, &bottom);
        CHECK(!top.overflow);
        cmd = find_image(&top, p.embed_thumb);
        CHECK(cmd != NULL);
        if (!cmd) {
            continue;
        }
        /* The declared shape, fitted inside the screen and centred in it. A
         * box outside the screen is a box the reader cannot see, and a box
         * stretched to something else is not the photograph. */
        CHECK(fabsf(cmd->w - shapes[i].expect_w) < 0.5f);
        CHECK(fabsf(cmd->h - shapes[i].expect_h) < 0.5f);
        CHECK(fabsf(cmd->x - (INDIGO_TOP_WIDTH - cmd->w) / 2.0f) < 0.5f);
        CHECK(fabsf(cmd->y - (INDIGO_TOP_HEIGHT - cmd->h) / 2.0f) < 0.5f);
        CHECK(cmd->x >= 0.0f && cmd->y >= 0.0f);
        CHECK(cmd->x + cmd->w <= (float) INDIGO_TOP_WIDTH);
        CHECK(cmd->y + cmd->h <= (float) INDIGO_TOP_HEIGHT);
        /* Nothing else on the picture's screen: a viewer with a header on it
         * is a list row. The one command besides the picture is the
         * background behind it. */
        {
            unsigned images = 0;

            for (unsigned k = 0; k < top.count; k++) {
                images += top.cmds[k].kind == INDIGO_CMD_IMAGE ? 1u : 0u;
            }
            CHECK(images == 1);
            CHECK(top.count == 2);
            CHECK(top.cmds[0].kind == INDIGO_CMD_RECT);
            CHECK(!text_has(&top, "Image"));
        }
    }
}

static void
test_image_viewer_says_what_the_picture_is(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "a river");

    with_image(&p, 3, 4, 4, "The river at dawn, frost on the railings.");
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    CHECK(indigo_timeline_append(&app.thread, &p));
    CHECK(indigo_app_open_image(&app));

    /* The description is on the control screen, where there is room for the
     * whole sentence, and only when the setting asks for it. */
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!text_has(&bottom, "frost"));
    CHECK(text_has(&bottom, "Close"));
    /* Four images and one of them shown is said out loud rather than left to
     * look like a post that happens to have one picture. */
    CHECK(text_has(&bottom, "1 of 4 images."));
    /* With the setting on, the description appears and nothing is pushed off
     * the bottom of the screen. */
    app.settings.alt_text = true;
    indigo_layout_build(&app, &in, &top, &bottom);
    /* Wrapped to the bottom screen's width, so it is words that are asserted
     * rather than the sentence: a line break in the middle of one would
     * otherwise read as the description having gone missing. */
    CHECK(text_has(&bottom, "frost"));
    CHECK(text_has(&bottom, "dawn"));
    CHECK(!bottom.overflow);
    for (unsigned i = 0; i < bottom.count; i++) {
        if (bottom.cmds[i].kind == INDIGO_CMD_TEXT) {
            CHECK(bottom.cmds[i].y < (float) INDIGO_BOTTOM_HEIGHT);
        }
    }

    /* No description is stated as such: an empty area reads as one that failed
     * to arrive, and most posts have no description at all. */
    with_image(&p, 3, 4, 1, "");
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    CHECK(indigo_timeline_append(&app.thread, &p));
    CHECK(indigo_app_open_image(&app));
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&bottom, "no description"));
    CHECK(!text_has(&bottom, "1 of 1 images."));

    /* And a viewer with nothing in it says so rather than showing an empty
     * screen, which is what a stale state would look like. */
    app.image.url[0] = '\0';
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(text_has(&top, "No image to show."));
}

static void
test_image_viewer_is_entered_and_left_the_way_the_app_does(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_rect image = indigo_layout_button_rect(INDIGO_ACTION_IMAGE);
    indigo_rect close = indigo_layout_button_rect(INDIGO_ACTION_BACK);
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "a river");

    with_image(&p, 3, 4, 1, "");
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    app.thread_focus = 0;
    CHECK(indigo_timeline_append(&app.thread, &p));

    /* Touch the button. */
    in.touch_pressed = true;
    in.touch_x = (int) (image.x + image.w / 2);
    in.touch_y = (int) (image.y + image.h / 2);
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_IMAGE);

    /* On the viewer, only Close is a control: a tap on the description does
     * nothing, so a thumb resting on the screen cannot close it by accident. */
    in.touch_x = (int) (close.x + close.w / 2);
    in.touch_y = (int) (close.y + close.h / 2);
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_THREAD);

    /* ZR is the same shortcut in both directions, which is what makes it a
     * path to the viewer rather than a separate feature. */
    in = (indigo_input) {0};
    in.zr = true;
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_IMAGE);
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_THREAD);

    /* On a post with no picture, ZR does nothing at all rather than opening an
     * empty screen. */
    app.thread.posts[0].embed_thumb[0] = '\0';
    indigo_app_update(&app, &in);
    CHECK(app.screen == INDIGO_SCREEN_THREAD);
}

static void
test_image_button_takes_the_status_line(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;
    indigo_post p = make_post("at://a/app.bsky.feed.post/1", "a river");

    with_image(&p, 3, 4, 1, "");
    indigo_app_init(&app);
    app.screen = INDIGO_SCREEN_THREAD;
    CHECK(indigo_timeline_append(&app.thread, &p));

    /* With no status there is nothing to move, and the bar keeps the screen's
     * own title. */
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(count_text(&bottom, "Thread") == 1);

    /* A failure fetching the thread is worth reading, so it moves to the top
     * screen rather than being dropped for a button. */
    indigo_timeline_fail_fetch(&app.thread, "Could not reach the network.");
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(count_text(&bottom, "Could not reach") == 0);
    CHECK(text_has(&top, "Could not reach the network."));
    CHECK(!top.overflow && !bottom.overflow);
    /* The hint it stands in for is only lost while there is a status to show. */
    indigo_timeline_init(&app.thread);
    CHECK(indigo_timeline_append(&app.thread, &p));
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(!text_has(&top, "Could not reach"));
    CHECK(text_has(&top, "SEL  Profile"));
}

static void
test_media_forget_lets_the_viewer_decode_at_its_own_size(void)
{
    indigo_media_cache c;
    unsigned gen = 0;
    unsigned again = 0;
    int slot;
    int second;
    uint8_t *stale;

    indigo_media_init(&c);
    /* The detail band asked for a portrait photograph at the height it draws
     * it, which is 60px on the band and 240 on the viewer's screen. */
    CHECK(indigo_media_claim(&c, "https://cdn.example/river@jpeg", 60, &gen) >= 0);
    CHECK(indigo_media_publish(&c, 0, gen, fake_pixels(45, 60), 45, 60));
    CHECK(c.bytes == 45u * 60u * 4u);

    slot = indigo_media_slot_of(&c, "https://cdn.example/river@jpeg");
    CHECK(slot >= 0);
    CHECK(c.slots[slot].max_dim == 60);

    /* Dropping it is what lets the second claim be a different size. Without
     * that, first-request-wins hands the viewer the 60px copy, and a 60px
     * photograph blown up to a 400px screen is not a picture. */
    indigo_media_forget(&c, "https://cdn.example/river@jpeg");
    CHECK(c.bytes == 0);
    CHECK(indigo_media_slot_of(&c, "https://cdn.example/river@jpeg") == -1);
    CHECK(!indigo_media_known(&c, "https://cdn.example/river@jpeg"));

    second = indigo_media_claim(&c, "https://cdn.example/river@jpeg", INDIGO_TOP_WIDTH, &again);
    CHECK(second >= 0);
    CHECK(again != gen);
    if (second >= 0) {
        CHECK(c.slots[second].max_dim == INDIGO_TOP_WIDTH);
    }

    /* Forgetting a URL the cache never had is a no-op, and so is forgetting
     * one twice. */
    indigo_media_forget(&c, "https://cdn.example/never@jpeg");
    CHECK(c.bytes == 0);
    indigo_media_forget(&c, "https://cdn.example/river@jpeg");
    CHECK(indigo_media_slot_of(&c, "https://cdn.example/river@jpeg") == -1);

    /* A fetch already in flight when the slot is dropped is not cancelled; its
     * result arrives with a stale generation and is dropped by publish, which
     * is what keeps a forgotten image from coming back at the old size. */
    indigo_media_init(&c);
    CHECK(indigo_media_claim(&c, "https://cdn.example/busy@jpeg", 60, &gen) >= 0);
    indigo_media_forget(&c, "https://cdn.example/busy@jpeg");
    stale = fake_pixels(45, 60);
    CHECK(!indigo_media_publish(&c, 0, gen, stale, 45, 60));
    free(stale); /* publish refused it, so it is still the caller's */
    CHECK(c.bytes == 0);
    CHECK(c.slots[0].state == INDIGO_MEDIA_EMPTY);
}

/* ---- Self-update: release identity, URL prefix, journal, swap ----------- */

static void
test_update_release_of(void)
{
    char v[INDIGO_UPDATE_VERSION_MAX];
    bool dev = true;

    CHECK(indigo_update_release_of("v0.5.0", v, sizeof v, &dev) && !strcmp(v, "0.5.0") && !dev);
    CHECK(indigo_update_release_of("0.10.2", v, sizeof v, &dev) && !strcmp(v, "0.10.2") && !dev);
    CHECK(indigo_update_release_of("v0.5.0-3-gabc1234", v, sizeof v, &dev) && !strcmp(v, "0.5.0") &&
          dev);
    CHECK(indigo_update_release_of("v0.5.0-dirty", v, sizeof v, &dev) && dev);
    CHECK(indigo_update_release_of("v0.5.0-12-g0123abcd-dirty", v, sizeof v, &dev) && dev);
    /* What describe --always gives with no tag, and other things that are not
     * a release. */
    CHECK(!indigo_update_release_of("abc1234", v, sizeof v, &dev) && v[0] == '\0');
    CHECK(!indigo_update_release_of("unknown", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v0.5", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v0.5.0.1", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v01.5.0", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v0.5.0-rc.1", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v0.5.0-3-gXYZ", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v0.5.0-3", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v0.5.0 ", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v99999.0.0", v, sizeof v, &dev));
    CHECK(!indigo_update_release_of("v0.5.0", v, 5, &dev));
    CHECK(!indigo_update_release_of(NULL, v, sizeof v, &dev));
}

static void
test_update_asset_prefix(void)
{
    char url[INDIGO_UPDATE_URL_MAX];

    CHECK(indigo_update_asset_prefix("0.6.0", url, sizeof url));
    CHECK(!strcmp(url, "https://github.com/ewanc26/indigo/releases/download/v0.6.0/"));
    /* Only a plain release number: nothing that could add path segments. */
    CHECK(!indigo_update_asset_prefix("v0.6.0", url, sizeof url));
    CHECK(!indigo_update_asset_prefix("0.6.0-1-gabcd", url, sizeof url));
    CHECK(!indigo_update_asset_prefix("0.6.0/../../evil", url, sizeof url));
    CHECK(!indigo_update_asset_prefix("", url, sizeof url));
    CHECK(!indigo_update_asset_prefix("0.6.0", url, 20));
    CHECK(!strcmp(INDIGO_UPDATE_MANIFEST_URL,
                  "https://github.com/ewanc26/indigo/releases/latest/download/update.json"));
}

static void
test_update_paths(void)
{
    indigo_update_paths p;

    CHECK(indigo_update_paths_from("sdmc:/3ds/indigo.3dsx", "sdmc:/3ds/indigo/update.state", &p));
    CHECK(!strcmp(p.target, "sdmc:/3ds/indigo.3dsx"));
    CHECK(!strcmp(p.staged, "sdmc:/3ds/indigo.3dsx.new"));
    CHECK(!strcmp(p.backup, "sdmc:/3ds/indigo-previous.3dsx"));
    CHECK(!strcmp(p.state, "sdmc:/3ds/indigo/update.state"));
    CHECK(indigo_update_paths_from("sdmc:/3ds/indigo/indigo.3dsx", "s", &p));
    CHECK(!strcmp(p.backup, "sdmc:/3ds/indigo/indigo-previous.3dsx"));
    /* Not from the SD card, not a .3dsx, or no argv at all: no self-update. */
    CHECK(!indigo_update_paths_from("3dslink:/indigo.3dsx", "s", &p));
    CHECK(!indigo_update_paths_from("sdmc:/3ds/indigo.cia", "s", &p));
    CHECK(!indigo_update_paths_from("", "s", &p));
    CHECK(!indigo_update_paths_from(NULL, "s", &p));
    CHECK(!indigo_update_paths_from("sdmc:/.3dsx", "s", &p));
    CHECK(!indigo_update_paths_from("sdmc:/3ds/../x/indigo.3dsx", "s", &p));
}

static void
test_update_state_codec(void)
{
    indigo_update_state s;
    indigo_update_state back;
    char buf[256];
    size_t len = 0;

    memset(&s, 0, sizeof s);
    s.phase = INDIGO_UPDATE_PHASE_SWAPPING;
    strcpy(s.version, "0.6.0");
    for (int i = 0; i < 32; i++) {
        s.sha256[i] = (unsigned char) (i * 7);
    }
    CHECK(indigo_update_state_encode(&s, buf, sizeof buf, &len) == INDIGO_CODEC_OK);
    CHECK(indigo_update_state_decode(buf, len, &back) == INDIGO_CODEC_OK);
    CHECK(back.phase == s.phase && !strcmp(back.version, "0.6.0") &&
          !memcmp(back.sha256, s.sha256, 32));
    /* Every truncation is detected rather than loaded. */
    for (size_t cut = 0; cut < len; cut++) {
        CHECK(indigo_update_state_decode(buf, cut, &back) != INDIGO_CODEC_OK);
    }
    CHECK(indigo_update_state_decode("", 0, &back) == INDIGO_CODEC_EMPTY);
    {
        static const char bad_phase[] = "indigo-update-state 1\nphase=done\nversion=0.6.0\nsha256="
                                        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\nend\n";
        static const char upper[] = "indigo-update-state 1\nphase=staged\nversion=0.6.0\nsha256="
                                    "000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F\nend\n";
        static const char dup[] = "indigo-update-state 1\nphase=staged\nphase=staged\nversion=0.6.0\nsha256="
                                  "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\nend\n";
        static const char devver[] = "indigo-update-state 1\nphase=staged\nversion=0.6.0-1-gabcd\nsha256="
                                     "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\nend\n";
        CHECK(indigo_update_state_decode(bad_phase, sizeof bad_phase - 1, &back) == INDIGO_CODEC_CORRUPT);
        CHECK(indigo_update_state_decode(upper, sizeof upper - 1, &back) == INDIGO_CODEC_CORRUPT);
        CHECK(indigo_update_state_decode(dup, sizeof dup - 1, &back) == INDIGO_CODEC_CORRUPT);
        CHECK(indigo_update_state_decode(devver, sizeof devver - 1, &back) == INDIGO_CODEC_CORRUPT);
    }
    s.phase = INDIGO_UPDATE_PHASE_NONE;
    CHECK(indigo_update_state_encode(&s, buf, sizeof buf, &len) == INDIGO_CODEC_CORRUPT);
    s.phase = INDIGO_UPDATE_PHASE_STAGED;
    CHECK(indigo_update_state_encode(&s, buf, 20, &len) == INDIGO_CODEC_TOO_BIG);
}

/* A fake SD card. Files hold a short label ("old", "new", "bad"); a file's
 * "hash" is its label zero-padded to 32 bytes, which is all the swap needs to
 * tell builds apart. `budget` is how many more writes succeed before the
 * console "loses power": after that every write fails and changes nothing. */
#define FAKE_FILES 8
typedef struct {
    char name[INDIGO_UPDATE_PATH_MAX];
    char data[256];
    size_t len;
    bool used;
} fake_file;

typedef struct {
    fake_file files[FAKE_FILES];
    int budget; /* -1 = unlimited */
    int writes;
} fake_sd;

static fake_file *
fake_find(fake_sd *sd, const char *name)
{
    for (int i = 0; i < FAKE_FILES; i++) {
        if (sd->files[i].used && !strcmp(sd->files[i].name, name)) {
            return &sd->files[i];
        }
    }
    return NULL;
}

static bool
fake_spend(fake_sd *sd)
{
    if (sd->budget == 0) {
        return false;
    }
    if (sd->budget > 0) {
        sd->budget--;
    }
    sd->writes++;
    return true;
}

static void
fake_put(fake_sd *sd, const char *name, const char *data, size_t len)
{
    fake_file *f = fake_find(sd, name);
    for (int i = 0; !f && i < FAKE_FILES; i++) {
        if (!sd->files[i].used) {
            f = &sd->files[i];
        }
    }
    if (!f) {
        return;
    }
    f->used = true;
    snprintf(f->name, sizeof f->name, "%s", name);
    memcpy(f->data, data, len);
    f->len = len;
}

static const char *
fake_label(fake_sd *sd, const char *name)
{
    fake_file *f = fake_find(sd, name);
    static char out[256];
    if (!f) {
        return NULL;
    }
    memcpy(out, f->data, f->len);
    out[f->len] = '\0';
    return out;
}

static bool
fake_exists(void *ctx, const char *path)
{
    return fake_find(ctx, path) != NULL;
}

static bool
fake_rename(void *ctx, const char *from, const char *to)
{
    fake_sd *sd = ctx;
    fake_file *f = fake_find(sd, from);
    if (!f || fake_find(sd, to) || !fake_spend(sd)) {
        return false; /* FAT rename does not overwrite */
    }
    snprintf(f->name, sizeof f->name, "%s", to);
    return true;
}

static bool
fake_remove(void *ctx, const char *path)
{
    fake_sd *sd = ctx;
    fake_file *f = fake_find(sd, path);
    if (!f || !fake_spend(sd)) {
        return false;
    }
    f->used = false;
    return true;
}

/* The 3DS copy writes a temporary and renames it, so it is all or nothing. */
static bool
fake_copy(void *ctx, const char *from, const char *to)
{
    fake_sd *sd = ctx;
    fake_file *f = fake_find(sd, from);
    if (!f || fake_find(sd, to) || !fake_spend(sd)) {
        return false;
    }
    fake_put(sd, to, f->data, f->len);
    return true;
}

static void
fake_digest(const char *label, size_t len, unsigned char out[32])
{
    memset(out, 0, 32);
    memcpy(out, label, len < 32 ? len : 32);
}

static bool
fake_sha256(void *ctx, const char *path, unsigned char out[32])
{
    fake_file *f = fake_find(ctx, path);
    if (!f) {
        return false;
    }
    fake_digest(f->data, f->len, out);
    return true;
}

static bool
fake_write_state(void *ctx, const char *path, const indigo_update_state *s)
{
    fake_sd *sd = ctx;
    char buf[256];
    size_t len = 0;
    if (indigo_update_state_encode(s, buf, sizeof buf, &len) != INDIGO_CODEC_OK || !fake_spend(sd)) {
        return false;
    }
    fake_put(sd, path, buf, len);
    return true;
}

static bool
fake_read_state(void *ctx, const char *path, indigo_update_state *s)
{
    fake_file *f = fake_find(ctx, path);
    return f && indigo_update_state_decode(f->data, f->len, s) == INDIGO_CODEC_OK;
}

static indigo_update_fs
fake_fs(fake_sd *sd)
{
    indigo_update_fs fs = {sd,          fake_exists, fake_rename,      fake_remove,
                           fake_copy,   fake_sha256, fake_write_state, fake_read_state};
    return fs;
}

static void
fake_setup(fake_sd *sd, indigo_update_paths *p, const char *staged_label)
{
    memset(sd, 0, sizeof *sd);
    sd->budget = -1;
    CHECK(indigo_update_paths_from("sdmc:/3ds/indigo.3dsx", "sdmc:/3ds/indigo/update.state", p));
    fake_put(sd, p->target, "old", 3);
    fake_put(sd, p->staged, staged_label, strlen(staged_label));
}

/* Which build the person can launch, the way the Homebrew Menu would find it:
 * the target if it is there, otherwise the backup. NULL means nothing. */
static const char *
fake_boot(fake_sd *sd, const indigo_update_paths *p, const char **path, const char **version)
{
    const char *label = fake_label(sd, p->target);
    *path = p->target;
    if (!label) {
        label = fake_label(sd, p->backup);
        *path = p->backup;
    }
    if (!label) {
        return NULL;
    }
    *version = !strcmp(label, "new") ? "0.6.0" : "0.5.0";
    return label;
}

static void
test_update_stage_verifies_from_disk(void)
{
    fake_sd sd;
    indigo_update_paths p;
    indigo_update_fs fs;
    unsigned char want[32];

    fake_setup(&sd, &p, "bad");
    fs = fake_fs(&sd);
    fake_digest("new", 3, want);
    /* The bytes on the card are not the release: refused and removed. */
    CHECK(indigo_update_stage(&fs, &p, "0.6.0", want) == INDIGO_UPDATE_NOT_STAGED);
    CHECK(!fake_exists(&sd, p.staged));
    CHECK(!fake_exists(&sd, p.state));
    CHECK(indigo_update_install(&fs, &p) == INDIGO_UPDATE_NOT_STAGED);
    CHECK(!strcmp(fake_label(&sd, p.target), "old"));
    /* A dev version is never staged. */
    fake_put(&sd, p.staged, "new", 3);
    CHECK(indigo_update_stage(&fs, &p, "0.6.0-1-gabcd", want) == INDIGO_UPDATE_NOT_STAGED);
}

static void
test_update_install_happy_path(void)
{
    fake_sd sd;
    indigo_update_paths p;
    indigo_update_fs fs;
    unsigned char want[32];

    fake_setup(&sd, &p, "new");
    fs = fake_fs(&sd);
    fake_digest("new", 3, want);
    CHECK(indigo_update_stage(&fs, &p, "0.6.0", want) == INDIGO_UPDATE_OK);
    CHECK(indigo_update_install(&fs, &p) == INDIGO_UPDATE_OK);
    CHECK(!strcmp(fake_label(&sd, p.target), "new"));
    CHECK(!strcmp(fake_label(&sd, p.backup), "old"));
    CHECK(!fake_exists(&sd, p.staged));
    /* The old build is launched from its backup: it waits, keeps everything. */
    CHECK(indigo_update_recover(&fs, &p, "0.5.0", p.backup) == INDIGO_RECOVER_WAITING);
    CHECK(fake_exists(&sd, p.backup));
    /* The new build boots from the target: the backup goes. */
    CHECK(indigo_update_recover(&fs, &p, "0.6.0", p.target) == INDIGO_RECOVER_CONFIRMED);
    CHECK(!fake_exists(&sd, p.backup) && !fake_exists(&sd, p.state));
    CHECK(indigo_update_recover(&fs, &p, "0.6.0", p.target) == INDIGO_RECOVER_NOTHING);
}

/* Pull the power after every possible number of writes, in the install and
 * then in each recovery after it, and require that (a) there is always a
 * build to launch, (b) only "old" or the verified "new" is ever at the target,
 * and (c) a few clean boots later the card is tidy. */
static void
test_update_survives_power_loss_anywhere(void)
{
    for (int k = 0; k < 8; k++) {
        for (int r = 0; r < 4; r++) {
            fake_sd sd;
            indigo_update_paths p;
            indigo_update_fs fs;
            unsigned char want[32];
            const char *path;
            const char *version = NULL;
            const char *label;
            bool installed;

            fake_setup(&sd, &p, "new");
            fs = fake_fs(&sd);
            fake_digest("new", 3, want);
            CHECK(indigo_update_stage(&fs, &p, "0.6.0", want) == INDIGO_UPDATE_OK);
            sd.budget = k;
            installed = indigo_update_install(&fs, &p) == INDIGO_UPDATE_OK;
            CHECK(installed == (k >= 4));

            for (int boot = 0; boot < 6; boot++) {
                label = fake_boot(&sd, &p, &path, &version);
                CHECK(label != NULL);
                if (!label) {
                    break;
                }
                CHECK(!strcmp(label, "old") || !strcmp(label, "new"));
                /* The first recovery is itself interrupted after r writes. */
                sd.budget = boot == 0 ? r : -1;
                indigo_update_recover(&fs, &p, version, path);
            }
            label = fake_boot(&sd, &p, &path, &version);
            CHECK(label && !strcmp(path, p.target));
            CHECK(!fake_exists(&sd, p.staged));
            CHECK(!fake_exists(&sd, p.state));
            CHECK(!fake_exists(&sd, p.backup));
            if (installed) {
                CHECK(label && !strcmp(label, "new"));
            }
        }
    }
}

static void
test_update_recover_rejects_a_damaged_staged_file(void)
{
    fake_sd sd;
    indigo_update_paths p;
    indigo_update_fs fs;
    indigo_update_state s;

    /* Journal says swapping, the target has moved, and the staged file is not
     * the release the journal names: the old build goes back. */
    fake_setup(&sd, &p, "bad");
    fs = fake_fs(&sd);
    memset(&s, 0, sizeof s);
    s.phase = INDIGO_UPDATE_PHASE_SWAPPING;
    strcpy(s.version, "0.6.0");
    fake_digest("new", 3, s.sha256);
    CHECK(fake_write_state(&sd, p.state, &s));
    CHECK(fake_rename(&sd, p.target, p.backup));
    /* Launched from the backup: it is copied, never moved out from under the
     * running build. */
    CHECK(indigo_update_recover(&fs, &p, "0.5.0", p.backup) == INDIGO_RECOVER_RESTORED_BACKUP);
    CHECK(!strcmp(fake_label(&sd, p.target), "old"));
    CHECK(fake_exists(&sd, p.backup));
    CHECK(!fake_exists(&sd, p.staged) && !fake_exists(&sd, p.state));
}

static void
test_update_recover_without_a_journal(void)
{
    fake_sd sd;
    indigo_update_paths p;
    indigo_update_fs fs;

    /* A stray staged file and a damaged journal: the file goes, the target and
     * any backup are left alone. */
    fake_setup(&sd, &p, "new");
    fs = fake_fs(&sd);
    fake_put(&sd, p.state, "garbage", 7);
    fake_put(&sd, p.backup, "old", 3);
    CHECK(indigo_update_recover(&fs, &p, "0.5.0", p.target) == INDIGO_RECOVER_DISCARDED_STAGED);
    CHECK(!fake_exists(&sd, p.staged) && !fake_exists(&sd, p.state));
    CHECK(fake_exists(&sd, p.target) && fake_exists(&sd, p.backup));
    CHECK(indigo_update_recover(&fs, &p, NULL, p.target) == INDIGO_RECOVER_NOTHING);
}

/* ---- The update screen -------------------------------------------------- */

static void
test_update_asset_ok(void)
{
    const char *good_url = "https://github.com/ewanc26/indigo/releases/download/v0.7.0/indigo-0.7.0.3dsx";

    CHECK(indigo_update_asset_ok("0.7.0", "indigo-0.7.0.3dsx", good_url));
    /* A different file name, a different release's URL, a different host, and
     * a query string tacked on: each is refused. */
    /* The stable name is accepted only at this release's own URL. */
    CHECK(indigo_update_asset_ok("0.7.0", "indigo.3dsx",
                                 "https://github.com/ewanc26/indigo/releases/download/v0.7.0/indigo.3dsx"));
    CHECK(!indigo_update_asset_ok("0.7.0", "indigo.3dsx", good_url));
    CHECK(!indigo_update_asset_ok("0.7.0", "indigo.3dsx",
                                  "https://github.com/ewanc26/indigo/releases/download/v0.6.0/indigo.3dsx"));
    CHECK(!indigo_update_asset_ok("0.7.0", "other.3dsx",
                                  "https://github.com/ewanc26/indigo/releases/download/v0.7.0/other.3dsx"));
    CHECK(!indigo_update_asset_ok("0.7.0", "indigo-0.7.0.3dsx",
                                  "https://github.com/ewanc26/indigo/releases/download/v0.6.0/indigo-0.7.0.3dsx"));
    CHECK(!indigo_update_asset_ok("0.7.0", "indigo-0.7.0.3dsx",
                                  "https://example.com/ewanc26/indigo/releases/download/v0.7.0/indigo-0.7.0.3dsx"));
    CHECK(!indigo_update_asset_ok("0.7.0", "indigo-0.7.0.3dsx",
                                  "https://github.com/ewanc26/indigo/releases/download/v0.7.0/indigo-0.7.0.3dsx?x=1"));
    CHECK(!indigo_update_asset_ok("0.7.0", "indigo-0.7.0.3dsx",
                                  "http://github.com/ewanc26/indigo/releases/download/v0.7.0/indigo-0.7.0.3dsx"));
    CHECK(!indigo_update_asset_ok("0.7.0-rc.1", "indigo-0.7.0-rc.1.3dsx", good_url));
    CHECK(!indigo_update_asset_ok(NULL, "indigo-0.7.0.3dsx", good_url));
    CHECK(!indigo_update_asset_ok("0.7.0", NULL, good_url));
}

/* A throwaway key made for this test: its private half was deleted after it signed the
 * manifest below, so no key material is in the repository. Indigo's real key is never
 * used to sign anything here. */
#define TEST_PUBKEY_HEX "5e6d1c7414f43fa333140dd15fb370a945157e50be2c49840006aa2aa0e93785"
#define TEST_MANIFEST \
    "{\"schema\":1,\"app\":\"indigo\",\"version\":\"9.9.9\",\"notes\":\"n\",\"asset\":{\"name\":\"indigo-9.9.9.3dsx\",\"url\":\"https://github.com/ewanc26/indigo/releases/download/v9.9.9/indigo-9.9.9.3dsx\",\"size\":3,\"sha256\":\"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\"},\"signature\":null}"
#define TEST_SIG \
    "25874955062ebfe1cf8a79e2724ba3e0f15f7ac84e010ad33fd702804885d64c" \
    "fb85677a41e0921d5418892668529e5869d1abcbecbc6d3aef9b54a9040f280b"

static void
test_update_signature_gate(void)
{
    unsigned char test_pk[INDIGO_UPDATE_PUBLIC_KEY_LEN];
    unsigned char real_pk[INDIGO_UPDATE_PUBLIC_KEY_LEN];
    const char *test_hex = TEST_PUBKEY_HEX;
    char tampered[sizeof TEST_MANIFEST];
    char sig[sizeof TEST_SIG + 1];
    const char *m = TEST_MANIFEST;
    const size_t mlen = strlen(m);
    size_t i;

    for (i = 0; i < sizeof test_pk; i++) {
        unsigned v;
        CHECK(sscanf(&test_hex[2 * i], "%2x", &v) == 1);
        test_pk[i] = (unsigned char) v;
    }
    CHECK(indigo_update_public_key(real_pk));
    CHECK(memcmp(real_pk, test_pk, sizeof real_pk) != 0);

    CHECK(indigo_update_verify_manifest(m, mlen, TEST_SIG, strlen(TEST_SIG), test_pk));
    /* A signature file as a shell redirect leaves it, with its newline. */
    snprintf(sig, sizeof sig, "%s\n", TEST_SIG);
    CHECK(indigo_update_verify_manifest(m, mlen, sig, strlen(sig), test_pk));

    /* Refused: no signature, a short one, one changed digit, one changed byte of the
     * manifest, and the right signature under Indigo's real key (which did not sign it). */
    CHECK(!indigo_update_verify_manifest(m, mlen, NULL, 0, test_pk));
    CHECK(!indigo_update_verify_manifest(m, mlen, "", 0, test_pk));
    CHECK(!indigo_update_verify_manifest(m, mlen, TEST_SIG, strlen(TEST_SIG) - 2, test_pk));
    snprintf(sig, sizeof sig, "%s", TEST_SIG);
    sig[7] = sig[7] == '0' ? '1' : '0';
    CHECK(!indigo_update_verify_manifest(m, mlen, sig, strlen(sig), test_pk));
    snprintf(tampered, sizeof tampered, "%s", m);
    tampered[mlen - 10] = 'x';
    CHECK(!indigo_update_verify_manifest(tampered, mlen, TEST_SIG, strlen(TEST_SIG), test_pk));
    CHECK(!indigo_update_verify_manifest(m, mlen, TEST_SIG, strlen(TEST_SIG), real_pk));
    CHECK(!indigo_update_verify_manifest(NULL, 0, TEST_SIG, strlen(TEST_SIG), test_pk));

    /* The pinned signature URL sits beside the manifest's. */
    CHECK(strcmp(INDIGO_UPDATE_SIGNATURE_URL,
                 "https://github.com/ewanc26/indigo/releases/latest/download/update.json.sig") == 0);
}

static void
test_cdn_url(void)
{
    /* The 130-byte avatar URL the AppView returns: longer than the 128 bytes the
     * URL buffers used to be, which cut off the blob key and made the CDN answer 400. */
    const char *avatar =
        "https://cdn.bsky.app/img/avatar/plain/did:plc:z72i7hdynmk6r22z27h6tvur/"
        "bafkreihwihm6kpd6zuwhhlro75p5qks5qtrcu55jp3gddbfjsieiv7wuka";
    const char *thumb =
        "https://cdn.bsky.app/img/feed_thumbnail/plain/did:plc:z72i7hdynmk6r22z27h6tvur/"
        "bafkreihwihm6kpd6zuwhhlro75p5qks5qtrcu55jp3gddbfjsieiv7wuka@jpeg";
    char out[INDIGO_MEDIA_URL_MAX];
    char tiny[16];

    CHECK(strlen(avatar) > 128);
    indigo_media_cdn_url(out, sizeof out, avatar, INDIGO_CDN_AVATAR);
    CHECK(strcmp(out,
                 "https://cdn.bsky.app/img/avatar_thumbnail/plain/did:plc:z72i7hdynmk6r22z27h6tvur/"
                 "bafkreihwihm6kpd6zuwhhlro75p5qks5qtrcu55jp3gddbfjsieiv7wuka@jpeg") == 0);
    CHECK(strlen(out) < sizeof out);
    indigo_media_cdn_url(out, sizeof out, avatar, INDIGO_CDN_THUMBNAIL);
    CHECK(strstr(out, "/img/feed_thumbnail/plain/") != NULL && strstr(out, "@jpeg") != NULL);
    indigo_media_cdn_url(out, sizeof out, thumb, INDIGO_CDN_THUMBNAIL);
    CHECK(strcmp(out, thumb) == 0);

    /* Not a Bluesky CDN URL: unchanged. Empty and NULL: empty. A result that does not fit:
     * empty, never a truncated URL. */
    indigo_media_cdn_url(out, sizeof out, "https://example.com/a.png", INDIGO_CDN_AVATAR);
    CHECK(strcmp(out, "https://example.com/a.png") == 0);
    indigo_media_cdn_url(out, sizeof out, "", INDIGO_CDN_AVATAR);
    CHECK(out[0] == '\0');
    indigo_media_cdn_url(out, sizeof out, NULL, INDIGO_CDN_AVATAR);
    CHECK(out[0] == '\0');
    indigo_media_cdn_url(tiny, sizeof tiny, avatar, INDIGO_CDN_AVATAR);
    CHECK(tiny[0] == '\0');
    indigo_media_cdn_url(tiny, sizeof tiny, "https://example.com/this-is-too-long-to-fit", INDIGO_CDN_AVATAR);
    CHECK(tiny[0] == '\0');
}

static void
test_updater_eligibility(void)
{
    indigo_updater u;

    indigo_updater_init(&u, "v0.6.0", true);
    CHECK(u.state == INDIGO_UPDATER_IDLE && !strcmp(u.current, "0.6.0"));
    /* Not launched from a .3dsx on the card, past its tag, dirty, or with no
     * release to name: never offered an update, with a reason. */
    indigo_updater_init(&u, "v0.6.0", false);
    CHECK(u.state == INDIGO_UPDATER_UNAVAILABLE && u.message[0]);
    indigo_updater_init(&u, "v0.6.0-3-gabc1234", true);
    CHECK(u.state == INDIGO_UPDATER_UNAVAILABLE && u.message[0]);
    indigo_updater_init(&u, "v0.6.0-dirty", true);
    CHECK(u.state == INDIGO_UPDATER_UNAVAILABLE);
    indigo_updater_init(&u, "abc1234", true);
    CHECK(u.state == INDIGO_UPDATER_UNAVAILABLE && u.current[0] == '\0');
    indigo_updater_init(&u, NULL, true);
    CHECK(u.state == INDIGO_UPDATER_UNAVAILABLE);
    CHECK(indigo_updater_action_for(&u) == INDIGO_UPDATER_ACT_NONE);
}

static void
test_updater_transitions(void)
{
    indigo_updater u;
    char label[48];

    indigo_updater_init(&u, "v0.6.0", true);
    CHECK(indigo_updater_action_for(&u) == INDIGO_UPDATER_ACT_CHECK);
    CHECK(!strcmp(indigo_updater_button_label(&u, label, sizeof label), "Check for updates"));

    /* An install cannot be started before an update has been shown. */
    indigo_updater_begin_install(&u);
    CHECK(u.state == INDIGO_UPDATER_IDLE);
    indigo_updater_staged(&u);
    indigo_updater_installed(&u);
    CHECK(u.state == INDIGO_UPDATER_IDLE);

    indigo_updater_begin_check(&u);
    CHECK(u.state == INDIGO_UPDATER_CHECKING);
    CHECK(indigo_updater_action_for(&u) == INDIGO_UPDATER_ACT_NONE);
    CHECK(indigo_updater_button_label(&u, label, sizeof label)[0] == '\0');
    indigo_updater_check_done(&u, "0.6.0", 100, false);
    CHECK(u.state == INDIGO_UPDATER_UP_TO_DATE);

    indigo_updater_begin_check(&u);
    indigo_updater_check_done(&u, "0.7.0", 1442404, true);
    CHECK(u.state == INDIGO_UPDATER_AVAILABLE && !strcmp(u.latest, "0.7.0") && u.size == 1442404);
    CHECK(indigo_updater_action_for(&u) == INDIGO_UPDATER_ACT_INSTALL);
    CHECK(!strcmp(indigo_updater_button_label(&u, label, sizeof label), "Install 0.7.0"));

    indigo_updater_begin_install(&u);
    CHECK(u.state == INDIGO_UPDATER_DOWNLOADING);
    CHECK(indigo_updater_action_for(&u) == INDIGO_UPDATER_ACT_NONE);
    /* A late "checked" from an earlier request cannot move it. */
    indigo_updater_check_done(&u, "0.9.9", 1, true);
    CHECK(u.state == INDIGO_UPDATER_DOWNLOADING && !strcmp(u.latest, "0.7.0"));
    indigo_updater_staged(&u);
    CHECK(u.state == INDIGO_UPDATER_READY);
    indigo_updater_installed(&u);
    CHECK(u.state == INDIGO_UPDATER_INSTALLED);
    /* Once swapped, nothing can reopen the question. */
    indigo_updater_fail(&u, "late failure");
    indigo_updater_begin_check(&u);
    CHECK(u.state == INDIGO_UPDATER_INSTALLED);

    /* A failure keeps the message, offers a retry, and a retry clears it. */
    indigo_updater_init(&u, "v0.6.0", true);
    indigo_updater_begin_check(&u);
    indigo_updater_fail(&u, "Could not reach GitHub.");
    CHECK(u.state == INDIGO_UPDATER_FAILED && !strcmp(u.message, "Could not reach GitHub."));
    CHECK(!strcmp(indigo_updater_button_label(&u, label, sizeof label), "Try again"));
    indigo_updater_begin_check(&u);
    CHECK(u.state == INDIGO_UPDATER_CHECKING && u.message[0] == '\0');

    /* An unavailable build stays unavailable whatever it is told. */
    indigo_updater_init(&u, "v0.6.0", false);
    indigo_updater_begin_check(&u);
    indigo_updater_fail(&u, "x");
    CHECK(u.state == INDIGO_UPDATER_UNAVAILABLE);
}

static void
test_update_screen_asks_before_it_installs(void)
{
    static indigo_app app;
    indigo_input in = {0};
    indigo_canvas top;
    indigo_canvas bottom;

    indigo_app_init(&app);
    indigo_app_set_updater(&app, "v0.6.0", true);
    indigo_app_open_update(&app);
    CHECK(app.screen == INDIGO_SCREEN_UPDATE);

    /* Opening the screen asks for nothing; A on it asks to check. */
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_NONE);
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, NULL) == INDIGO_REQUEST_UPDATE_CHECK);
    CHECK(app.updater.state == INDIGO_UPDATER_CHECKING);
    /* While it is checking, A does nothing. */
    indigo_app_update(&app, &in);
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_NONE);

    indigo_updater_check_done(&app.updater, "0.7.0", 1000, true);
    /* The version is shown first: nothing has been requested yet. */
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_NONE);
    indigo_layout_build(&app, &in, &top, &bottom);
    CHECK(bottom.count > 0);
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_take_request(&app, NULL) == INDIGO_REQUEST_UPDATE_INSTALL);
    CHECK(app.updater.state == INDIGO_UPDATER_DOWNLOADING);

    /* The button is touchable on its own rectangle, and B goes back. */
    indigo_app_init(&app);
    indigo_app_set_updater(&app, "v0.6.0", true);
    indigo_app_open_update(&app);
    {
        indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_UPDATE);
        indigo_input touch = {0};

        touch.touch_pressed = true;
        touch.touch_x = (int) (r.x + r.w / 2);
        touch.touch_y = (int) (r.y + r.h / 2);
        indigo_app_update(&app, &touch);
        CHECK(indigo_app_take_request(&app, NULL) == INDIGO_REQUEST_UPDATE_CHECK);
    }
    {
        indigo_input back = {0};

        back.back = true;
        indigo_app_update(&app, &back);
        CHECK(app.screen != INDIGO_SCREEN_UPDATE);
    }

    /* A development build offers no button at all. */
    indigo_app_init(&app);
    indigo_app_set_updater(&app, "v0.6.0-2-gabc1234", true);
    indigo_app_open_update(&app);
    in.confirm = true;
    indigo_app_update(&app, &in);
    CHECK(indigo_app_peek_request(&app) == INDIGO_REQUEST_NONE);
}

static void
test_signed_out_clears_messages(void)
{
    static indigo_app app;

    memset(&app, 0, sizeof app);
    app.messages.count = 2;
    snprintf(app.messages.items[0].name, sizeof app.messages.items[0].name, "%s", "Alice");
    app.chat_thread.count = 3;
    snprintf(app.chat_thread.reply, sizeof app.chat_thread.reply, "%s", "unsent draft");
    app.chat_thread.sending = true;

    indigo_app_signed_out(&app, "Signed out.");

    CHECK(app.messages.count == 0);
    CHECK(app.messages.items[0].name[0] == '\0');
    CHECK(app.chat_thread.count == 0);
    CHECK(app.chat_thread.reply[0] == '\0');
    CHECK(!app.chat_thread.sending);
    CHECK(app.screen == INDIGO_SCREEN_SIGNIN);
}

static void
test_requests_paging(void)
{
    static indigo_app app;
    static indigo_chat_inbox page;
    indigo_input in;

    /* Moving past the last loaded request asks for the next page. */
    memset(&app, 0, sizeof app);
    memset(&in, 0, sizeof in);
    app.screen = INDIGO_SCREEN_CHAT_REQUESTS;
    app.requests.count = 2;
    app.requests.selected = 1;
    app.requests.has_more = true;
    snprintf(app.requests.cursor, sizeof app.requests.cursor, "%s", "page-2");
    in.down = true;
    indigo_app_update_chat_requests(&app, &in);
    CHECK(app.request == INDIGO_REQUEST_CHAT_REQUESTS_MORE);
    CHECK(app.requests.loading);

    /* No further page once the server reports none. */
    memset(&app, 0, sizeof app);
    app.screen = INDIGO_SCREEN_CHAT_REQUESTS;
    app.requests.count = 2;
    app.requests.selected = 1;
    app.requests.has_more = false;
    indigo_app_update_chat_requests(&app, &in);
    CHECK(app.request == INDIGO_REQUEST_NONE);

    /* A page that arrives replaces the list and clears loading. */
    memset(&app, 0, sizeof app);
    app.requests.loading = true;
    memset(&page, 0, sizeof page);
    page.count = 3;
    page.has_more = true;
    indigo_app_requests_loaded(&app, &page);
    CHECK(app.requests.count == 3);
    CHECK(app.requests.has_more);
    CHECK(!app.requests.loading);
    CHECK(app.requests_count == 3);

    /* A failed page keeps the rows and says why. */
    app.requests.loading = true;
    indigo_app_requests_failed(&app, "Could not reach the server.");
    CHECK(!app.requests.loading);
    CHECK(app.requests.status_is_error);
    CHECK(app.requests.count == 3);
}

int
main(void)
{
    test_canvas_basics();
    test_canvas_text_fast_paths();
    test_canvas_reinit_resets_state();
    test_chat_inbox_counterpart();
    test_chat_thread_sender_names();
    test_chat_requests_label();
    test_chat_target();
    test_chat_inbox_edits();
    test_chat_join_requests();
    test_chat_long_id();
    test_signed_out_clears_messages();
    test_requests_paging();
    test_canvas_overflow_is_bounded();
    test_app_navigation();
    test_touch_navigation();
    test_drag_scrolls_feeds();
    test_buttons_spaced_and_on_screen();
    test_layout_invariants();
    test_thread_navigation();
    test_thread_mute_state();
    test_delete_post_confirmation();
    test_delete_post_result_removes_stale_rows();
    test_compose_thread_draft();
    test_compose_reply_gate();
    test_new_post_reply_gate();
    test_compose_gate_text_fits();
    test_attach_image();
    test_attach_camera_folder();
    test_store_file();
    test_compose_flow();
    test_compose_thread_touch_flow();
    test_partial_thread_publish_clears_draft();
    test_messages_list();
    test_chat_group();
    test_chat_group_flow();
    test_chat_thread_and_open();
    test_chat_start_and_decisions();
    test_chat_screens_use_both();
    test_every_screen_uses_both_displays();
    test_chat_reply();
    test_messages_loaded_and_failed();
    test_notifications();
    test_normalise_service();
    test_normalise_handle();
    test_signin_fields();
    test_signin_flow();
    test_signin_targets_spaced();
    test_session_codec();
    test_session_store();
    test_pairing_qr();
    test_oauth_client_metadata();
    test_settings_defaults_and_clamp();
    test_settings_codec();
    test_settings_store();
    test_post_queue();
    test_queue_store();
    test_saved_drafts();
    test_queue_send_path();
    test_cache_codec();
    test_timeline_cache();
    test_cache_store();
    test_draft_store();
    test_settings_reach_the_app();
    test_failures();
    test_log_file();
    test_autofill();
    test_timeline_bounds();
    test_timeline_selection();
    test_timeline_paging();
    test_timeline_actions();
    test_bookmarks();
    test_copy_utf8();
    test_wrap();
    test_fit_text();
    test_long_utf8_labels_fit();
    test_canvas_spans();
    test_home_requests();
    test_facet_menu();
    test_report_flow();
    test_facet_menu_edges();
    test_liked_by_from_the_menu();
    test_menu_rows_on_screen();
    test_menu_label_stays_in_its_row();
    test_field_value_stays_in_its_row();
    test_search_model();
    test_search_selection_scroll();
    test_search_flow();
    test_search_query_resets_results();
    test_search_empty_and_failure();
    test_search_results_bounded();
    test_search_paging();
    test_no_duplicate_back_hints();
    test_profile_editor();
    test_follow_toggle();
    test_follow_failure_reverts();
    test_follow_guards();
    test_mute_block_toggle();
    test_mute_block_failure_reverts();
    test_block_without_uri();
    test_graph_guards();
    test_starter_pack_model();
    test_people_lists();
    test_post_search();
    test_author_posts();
    test_pinned_post();
    test_lists();
    test_list_management();
    test_feeds();
    test_prefs();
    test_label_covers();
    test_label_menu();
    test_text_stays_on_screen();
    test_settings_screen();
    test_credits_screen();
    test_canvas_image_dedupes_by_url();
    test_canvas_image_refuses_unusable_urls();
    test_canvas_image_entry_cap();
    test_media_claim_and_publish();
    test_media_rejects_stale_result();
    test_media_failed_url_is_not_refetched();
    test_media_eviction_prefers_least_recently_used();
    test_media_never_evicts_in_flight();
    test_media_byte_budget();
    test_media_claim_guards();
    test_media_placeholder_colour();
    test_layout_draws_avatars();
    test_shapes_stay_on_screen();
    test_settings_screen_shows_the_build();
    test_palette_follows_settings();
    test_light_theme_reaches_the_layout();
    test_layout_draws_post_images();
    test_layout_draws_video_poster();
    test_video_duration();
    test_layout_draws_link_cards();
    test_layout_draws_alt_text();
    test_layout_text_scale();
    test_image_viewer_opens_from_the_selected_post();
    test_image_viewer_needs_an_image();
    test_image_viewer_holds_a_copy();
    test_image_viewer_from_search_results();
    test_image_button_is_offered_only_when_there_is_an_image();
    test_image_button_keeps_the_header_bar_readable();
    test_image_viewer_draws_the_picture_at_the_screen();
    test_image_viewer_says_what_the_picture_is();
    test_image_viewer_is_entered_and_left_the_way_the_app_does();
    test_image_button_takes_the_status_line();
    test_media_forget_lets_the_viewer_decode_at_its_own_size();

    test_update_release_of();
    test_update_asset_prefix();
    test_update_paths();
    test_update_state_codec();
    test_update_stage_verifies_from_disk();
    test_update_install_happy_path();
    test_update_survives_power_loss_anywhere();
    test_update_asset_ok();
    test_update_signature_gate();
    test_cdn_url();
    test_updater_eligibility();
    test_updater_transitions();
    test_update_screen_asks_before_it_installs();
    test_update_recover_rejects_a_damaged_staged_file();
    test_update_recover_without_a_journal();

    printf("%d checks, %d failures\n", s_checks, s_failures);
    return s_failures ? 1 : 0;
}

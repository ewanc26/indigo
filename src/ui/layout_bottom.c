/* The bottom (touch) screen of each app screen. */

#include "ui/layout_internal.h"

static void
build_bottom_signin(const indigo_app *app, indigo_canvas *c)
{
    const indigo_signin *s = &app->signin;
    indigo_rect b = indigo_layout_button_rect(INDIGO_ACTION_SIGN_IN);

    if (s->pair_url[0]) {
        indigo_line lines[6];
        int truncated = 0;
        unsigned n;

        indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT,
                           s->qr_size > 0 ? "Scan with your phone" : "Open on your phone");
        n = indigo_wrap(s->pair_url, 34, lines, 6, &truncated);
        /* Never ask someone to type an address that is cut off. */
        indigo_canvas_text(c, 14, 46, 0.55f, COL_TEXT_SOFT, "%s",
                           s->qr_size > 0 ? (truncated ? "Point its camera at the top screen."
                                                       : "Point its camera at the top screen, or:")
                                          : (truncated ? "Address too long. Check the sign-in node."
                                                       : "Type this address into its browser:"));
        for (unsigned i = 0; i < n; i++) {
            indigo_canvas_text(c, 14, 64 + 14.0f * (float) i, 0.45f, COL_TEXT,
                               "%.*s%s", (int) lines[i].len, s->pair_url + lines[i].start,
                               truncated && i + 1 == n ? "..." : "");
        }
        indigo_canvas_text(c, 14, 152, 0.65f, COL_TEXT, "Pair code: %s", s->pair_code);
        indigo_canvas_text(c, 14, 184, 0.55f, COL_TEXT_SOFT, "Waiting for your approval...");
        indigo_canvas_text(c, 14, 212, 0.55f, COL_TEXT_DIM, "START  Exit");
        return;
    }

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Sign in");
    indigo_layout_field_row(c, INDIGO_ACTION_FIELD_SERVICE, s, INDIGO_FIELD_SERVICE);
    indigo_layout_field_row(c, INDIGO_ACTION_FIELD_HANDLE, s, INDIGO_FIELD_HANDLE);
    indigo_layout_field_row(c, INDIGO_ACTION_FIELD_PASSWORD, s, INDIGO_FIELD_PASSWORD);

    indigo_canvas_rect(c, b.x, b.y, b.w, b.h,
                       indigo_signin_ready(s) && s->phase == INDIGO_PHASE_IDLE
                           ? COL_PILL_ACTIVE
                           : COL_PILL);
    indigo_canvas_text(c, b.x + 100, b.y + 8, 0.7f, COL_TEXT, "%s",
                       s->phase == INDIGO_PHASE_BUSY ? "Signing in..." : "Sign in");
}

static void
build_bottom_posts(const indigo_app *app, indigo_canvas *c)
{
    bool thread = app->screen == INDIGO_SCREEN_THREAD;
    bool bookmarks = app->screen == INDIGO_SCREEN_BOOKMARKS;
    const indigo_timeline *t = thread      ? &app->thread
                               : bookmarks ? &app->bookmarks
                                           : &app->timeline;
    const indigo_post *sel = indigo_timeline_selected(t);

    if (thread && app->confirm_delete) {
        indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Delete post?");
        indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Cancel");
        indigo_canvas_text(c, 14, 74, 0.7f, COL_TEXT, "This cannot be undone.");
        indigo_layout_action_pill(c, INDIGO_ACTION_DELETE_CONFIRM, false, false,
                                  COL_PILL_ACTIVE, "A Delete");
        indigo_layout_action_pill(c, INDIGO_ACTION_DELETE_CANCEL, false, false,
                                  COL_PILL_ACTIVE, "B Cancel");
        return;
    }

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT,
                       thread ? "Thread" : bookmarks ? "Bookmarks" : "Timeline");
    if (!indigo_layout_image_button(c, app)) {
        indigo_canvas_text(c, 118, 14, 0.5f, t->status_is_error ? COL_ERROR : COL_TEXT_DIM,
                           "%.16s", t->loading ? "Loading..." : t->status);
    }
    /* The button hints live in the top screen's title bar; a bottom pill is
     * labelled with its action so no back hint appears twice. A feed view's B
     * goes back to the picker, so its button is named for the picker. */
    indigo_layout_back_button(c, thread || bookmarks ? INDIGO_ACTION_BACK : INDIGO_ACTION_MENU,
                thread || bookmarks ? "Back" : app->feed_uri[0] ? "Feeds" : "Menu");

    for (unsigned row = 0; row < INDIGO_TIMELINE_ROWS; row++) {
        unsigned idx = t->scroll + row;
        const indigo_post *p;
        char title[96];

        if (idx >= t->count) {
            break;
        }
        p = &t->posts[idx];
        snprintf(title, sizeof title, "%s%.32s", thread && idx < app->thread_focus ? "^  "
                                                 : thread && idx > app->thread_focus ? "> "
                                                 : p->reposted_by[0] ? "RT  " : "",
                 indigo_layout_author_name(p));
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row), idx == t->selected, title,
                 indigo_post_shown(p)->text, p->avatar);
    }

    indigo_layout_action_pill(c, INDIGO_ACTION_LIKE, sel && sel->like_uri[0], sel && sel->like_pending,
                COL_PILL_ACTIVE, sel && sel->like_uri[0] ? "Y Liked" : "Y Like");
    indigo_layout_action_pill(c, INDIGO_ACTION_REPOST, sel && sel->repost_uri[0], sel && sel->repost_pending,
                COL_PILL_ACTIVE, sel && sel->repost_uri[0] ? "X Reposted" : "X Repost");
    if (thread) {
        /* A lifts a label's cover before it acts on the post, so say so. */
        indigo_layout_action_pill(c, INDIGO_ACTION_REPLY, false, false, COL_PILL_ACTIVE,
                                  indigo_post_can_reveal(sel) ? "A Show" : "A Reply");
        if (indigo_app_selected_post_is_own(app)) {
            indigo_layout_action_pill(c, INDIGO_ACTION_DELETE, false, false, COL_PILL_ACTIVE, "Delete");
        } else {
            /* Thread mute lives in the fourth pill; the author's profile is
             * still Select, which is what the title bar says. */
            indigo_layout_action_pill(c, INDIGO_ACTION_MUTE_THREAD, false, false,
                                      COL_PILL_ACTIVE,
                                      indigo_app_thread_muted(app) ? "Unmute" : "Mute");
        }
    } else {
        indigo_layout_action_pill(c, INDIGO_ACTION_OPEN, false, false, COL_PILL_ACTIVE,
                                  indigo_post_can_reveal(sel) ? "A Show" : "A Open");
        indigo_layout_action_pill(c, INDIGO_ACTION_REFRESH, t->loading, false, COL_PILL_ACTIVE, "Reload");
    }
}

static void
build_bottom_profile(const indigo_app *app, indigo_canvas *c)
{
    const indigo_profile *p = &app->profile;
    const bool self = indigo_app_profile_is_self(app);
    bool ready = p->loaded && !p->loading;
    indigo_rect fb = indigo_layout_button_rect(INDIGO_ACTION_FOLLOW);

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Profile");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");

    /* Greyed until the profile has loaded: follow, mute and block all address
     * the subject by did, which only the profile response carries. Your own
     * profile replaces those three with the one action that applies. */
    indigo_canvas_rect(c, fb.x, fb.y, fb.w, fb.h,
                       self || (ready && !p->follow_busy) ? COL_PILL_ACTIVE : COL_PILL);
    if (self) {
        indigo_canvas_text(c, fb.x + 82, fb.y + 12, 0.7f, COL_TEXT, "Edit profile");
    } else {
        indigo_canvas_text(c, fb.x + 100, fb.y + 12, 0.7f,
                           ready && !p->follow_busy ? COL_TEXT : COL_TEXT_DIM, "%s",
                           !p->loaded           ? "Loading..."
                           : p->follow_busy     ? (p->following ? "Following..." : "Unfollowing...")
                           : p->following       ? "Following"
                                                 : "Follow");
        indigo_layout_toggle_button(c, INDIGO_ACTION_MUTE, ready, p->mute_busy, "Unmute", "Mute");
        indigo_layout_toggle_button(c, INDIGO_ACTION_BLOCK, ready, p->block_busy, "Unblock", "Block");
    }

    /* The counts the profile already holds, as the way into the lists. */
    if (ready) {
        indigo_rect fl = indigo_layout_button_rect(INDIGO_ACTION_FOLLOWERS);
        indigo_rect fg = indigo_layout_button_rect(INDIGO_ACTION_FOLLOWING);

        /* One line each: the pills are 34 px tall and two lines of text do not fit. */
        indigo_canvas_rect(c, fl.x, fl.y, fl.w, fl.h, COL_PILL);
        indigo_canvas_text(c, fl.x + 10, fl.y + 4, 0.55f, COL_TEXT_SOFT, "Followers");
        indigo_canvas_text(c, fl.x + 10, fl.y + 18, 0.7f, COL_TEXT, "%u", p->followers);

        indigo_canvas_rect(c, fg.x, fg.y, fg.w, fg.h, COL_PILL);
        indigo_canvas_text(c, fg.x + 10, fg.y + 4, 0.55f, COL_TEXT_SOFT, "Following");
        indigo_canvas_text(c, fg.x + 10, fg.y + 18, 0.7f, COL_TEXT, "%u", p->follows);

        indigo_rect pb = indigo_layout_button_rect(INDIGO_ACTION_POSTS);

        indigo_canvas_rect(c, pb.x, pb.y, pb.w, pb.h, COL_PILL_ACTIVE);
        indigo_canvas_text(c, pb.x + 10, pb.y + 11, 0.7f, COL_TEXT, "Posts");
        /* Only meaningful when the profile actually has one, which is what
         * disables it rather than drawing an empty label. */
        indigo_layout_action_pill(c, INDIGO_ACTION_PINNED, p->pinned_uri[0] != '\0', false, COL_PILL_ACTIVE,
                    "Pinned");
    }

    if (p->status[0] && p->loaded) {
        indigo_canvas_text(c, 14, PROFILE_STATUS_Y, 0.6f,
                           p->status_is_error ? COL_ERROR : COL_TEXT_SOFT, "%.44s", p->status);
    }
}

static void
build_bottom_profile_edit(const indigo_app *app, indigo_canvas *c)
{
    const indigo_profile_edit *e = &app->profile_edit;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Edit profile");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    indigo_layout_action_pill(c, INDIGO_ACTION_EDIT, true, e->saving, COL_PILL_ACTIVE,
                              "A  Edit");
    indigo_layout_action_pill(c, INDIGO_ACTION_SAVE_LATER, true, e->saving, COL_PILL_ACTIVE,
                              "Y  Save");
    if (e->status[0]) {
        indigo_canvas_text(c, 14, PROFILE_STATUS_Y, 0.6f,
                           e->status_is_error ? COL_ERROR : COL_TEXT_SOFT, "%.44s", e->status);
    } else if (e->saving) {
        indigo_canvas_text(c, 14, PROFILE_STATUS_Y, 0.6f, COL_TEXT_SOFT, "Saving...");
    }
}

static void
build_bottom_notifications(const indigo_app *app, indigo_canvas *c)
{
    const indigo_notifications *n = &app->notifications;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Notifications");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    for (unsigned row = 0; row < INDIGO_TIMELINE_ROWS; row++) {
        unsigned idx = n->scroll + row;
        const indigo_notification *it;
        char title[96];

        if (idx >= n->count) {
            break;
        }
        it = &n->items[idx];
        snprintf(title, sizeof title, "%s%.30s", it->unread ? "* " : "",
                 it->name[0] ? it->name : it->handle);
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row), idx == n->selected, title,
                 it->text[0] ? it->text : indigo_layout_note_verb(it->kind), it->avatar);
    }
    indigo_layout_action_pill(c, INDIGO_ACTION_OPEN, false, false, COL_PILL_ACTIVE, "A Open");
    indigo_layout_action_pill(c, INDIGO_ACTION_REFRESH, n->loading, false, COL_PILL_ACTIVE, "Reload");
}

static void
build_bottom_messages(const indigo_app *app, indigo_canvas *c)
{
    const indigo_chat_inbox *m = &app->messages;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Messages");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    for (unsigned row = 0; row < INDIGO_TIMELINE_ROWS; row++) {
        unsigned idx = m->scroll + row;
        const indigo_chat_convo *it;
        char title[96];

        if (idx >= m->count) {
            break;
        }
        it = &m->items[idx];
        snprintf(title, sizeof title, "%s%.30s", it->unread > 0 ? "* " : "",
                 it->name[0] ? it->name : it->handle);
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row), idx == m->selected,
                               title, it->preview[0] ? it->preview : "No messages yet", "");
    }
    indigo_layout_action_pill(c, INDIGO_ACTION_NEW_GROUP, false, false, COL_PILL_ACTIVE,
                              "ZR Group");
    indigo_layout_action_pill(c, INDIGO_ACTION_NEW_MESSAGE, false, false, COL_PILL_ACTIVE,
                              "X New");
    indigo_layout_action_pill(c, INDIGO_ACTION_REQUESTS, false, false,
                              app->requests_count > 0 ? COL_PILL_ACTIVE : COL_PILL, "Y Pending");
    indigo_layout_action_pill(c, INDIGO_ACTION_REFRESH, m->loading, false, COL_PILL_ACTIVE, "Reload");
}

static void
build_bottom_requests(const indigo_app *app, indigo_canvas *c)
{
    const indigo_chat_inbox *r = &app->requests;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Requests");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    for (unsigned row = 0; row < INDIGO_TIMELINE_ROWS; row++) {
        unsigned idx = r->scroll + row;
        const indigo_chat_convo *it;

        if (idx >= r->count) {
            break;
        }
        it = &r->items[idx];
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row), idx == r->selected,
                               it->name[0] ? it->name : it->handle,
                               it->preview[0] ? it->preview : "No message yet", "");
    }
    indigo_layout_action_pill(c, INDIGO_ACTION_ACCEPT, false, false, COL_PILL_ACTIVE,
                              "A Accept");
    indigo_layout_action_pill(c, INDIGO_ACTION_DECLINE, false, false, COL_PILL_ACTIVE,
                              "X Decline");
    indigo_layout_action_pill(c, INDIGO_ACTION_REFRESH, r->loading, false, COL_PILL_ACTIVE, "Reload");
}

static void
build_bottom_chat_thread(const indigo_app *app, indigo_canvas *c)
{
    const indigo_chat_thread *t = &app->chat_thread;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Messages");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    for (unsigned row = 0; row < INDIGO_CHAT_THREAD_ROWS; row++) {
        unsigned idx = t->scroll + row;
        const indigo_chat_message *it;
        char title[96];

        if (idx >= t->count) {
            break;
        }
        it = &t->items[idx];
        snprintf(title, sizeof title, "%s",
                 it->mine ? "You"
                 : it->sender_name[0] ? it->sender_name
                                      : (t->title[0] ? t->title : "Them"));
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row), idx == t->selected,
                               title, it->text, "");
    }
    if (app->chat_is_group) {
        indigo_layout_action_pill(c, INDIGO_ACTION_GROUP_INFO, false, false, COL_PILL_ACTIVE,
                                  "ZR Info");
        indigo_layout_action_pill(c, INDIGO_ACTION_JOIN_REQUESTS, false, false, COL_PILL_ACTIVE,
                                  "X Requests");
    }
    indigo_layout_action_pill(c, INDIGO_ACTION_REFRESH, t->loading, false, COL_PILL_ACTIVE, "Reload");
}

static void
build_bottom_chat_group(const indigo_app *app, indigo_canvas *c)
{
    const indigo_chat_group *g = &app->group;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Group");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    for (unsigned row = 0; row < INDIGO_TIMELINE_ROWS; row++) {
        unsigned idx = g->scroll + row;
        const indigo_chat_member *it;

        if (idx >= g->count) {
            break;
        }
        it = &g->members[idx];
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row),
                               idx == g->selected,
                               it->name[0] ? it->name : it->handle,
                               it->handle[0] ? it->handle : it->did, "");
    }
    indigo_layout_action_pill(c, INDIGO_ACTION_GROUP_RENAME, false, false, COL_PILL_ACTIVE,
                              "A Rename");
    indigo_layout_action_pill(c, INDIGO_ACTION_GROUP_ADD, false, false, COL_PILL_ACTIVE,
                              "Y Add");
    indigo_layout_action_pill(c, INDIGO_ACTION_GROUP_REMOVE, false, false, COL_PILL_ACTIVE,
                              "X Remove");
    indigo_layout_action_pill(c, INDIGO_ACTION_GROUP_LINK, false, false, COL_PILL_ACTIVE,
                              g->join_link_code[0] ? "ZR Link" : "ZR Create");
}

static void
build_bottom_join_requests(const indigo_app *app, indigo_canvas *c)
{
    const indigo_chat_join_requests *l = &app->join_requests;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Join requests");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    for (unsigned row = 0; row < INDIGO_TIMELINE_ROWS; row++) {
        unsigned idx = l->scroll + row;
        const indigo_chat_join_request *it;

        if (idx >= l->count) {
            break;
        }
        it = &l->items[idx];
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row),
                               idx == l->selected,
                               it->name[0] ? it->name : it->handle,
                               it->handle[0] ? it->handle : "Wants to join", "");
    }
    indigo_layout_action_pill(c, INDIGO_ACTION_APPROVE, false, false, COL_PILL_ACTIVE,
                              "A Approve");
    indigo_layout_action_pill(c, INDIGO_ACTION_REJECT, false, false, COL_PILL_ACTIVE,
                              "X Reject");
    indigo_layout_action_pill(c, INDIGO_ACTION_REFRESH, l->loading, false, COL_PILL_ACTIVE,
                              "Reload");
}

static void
build_bottom_queue(const indigo_app *app, indigo_canvas *c)
{
    const indigo_post_queue *q = &app->queue;
    unsigned page = (app->queue_selected / INDIGO_TIMELINE_ROWS) * INDIGO_TIMELINE_ROWS;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Queued posts");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    if (q->count == 0) {
        indigo_canvas_text(c, 14, 70, 0.6f, COL_TEXT_SOFT, "Nothing is queued.");
        indigo_canvas_text(c, 14, 86, 0.6f, COL_TEXT_SOFT, "Choose Save later on a new post.");
    }
    for (unsigned row = 0; row < INDIGO_TIMELINE_ROWS; row++) {
        unsigned idx = page + row;
        indigo_line line;
        char title[96];
        int cut = 0;

        if (idx >= q->count) {
            break;
        }
        /* The row draws its title on one line, so the post is cut to the row's
         * width here, on a character boundary, with the same "..." the body uses. */
        if (indigo_wrap(q->items[idx].text, 34, &line, 1, &cut) == 0) {
            line = (indigo_line) {0, 0};
        }
        snprintf(title, sizeof title, "%u. %.*s%s", idx + 1, (int) line.len,
                 q->items[idx].text + line.start, cut ? "..." : "");
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row),
                               idx == app->queue_selected, title, "", NULL);
    }
    indigo_layout_action_pill(c, INDIGO_ACTION_OPEN, q->count > 0, false, COL_PILL_ACTIVE, "A Send");
    indigo_layout_action_pill(c, INDIGO_ACTION_REFRESH, q->count > 0, false, COL_PILL_ACTIVE,
                              app->queue_discard_armed ? "Confirm" : "Discard");
}

static void
build_bottom_drafts(const indigo_app *app, indigo_canvas *c)
{
    const indigo_saved_drafts *list = &app->drafts;
    unsigned page = (app->draft_selected / INDIGO_TIMELINE_ROWS) * INDIGO_TIMELINE_ROWS;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Drafts");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    if (list->count == 0) {
        indigo_canvas_text(c, 14, 70, 0.6f, COL_TEXT_SOFT, "Nothing is saved.");
        indigo_canvas_text(c, 14, 86, 0.6f, COL_TEXT_SOFT,
                           "Use Save draft on the compose screen.");
    }
    for (unsigned row = 0; row < INDIGO_TIMELINE_ROWS; row++) {
        unsigned idx = page + row;
        const indigo_saved_draft *d = indigo_saved_drafts_get(list, idx);
        indigo_line line;
        char title[96];
        char body[96];
        int cut = 0;

        if (!d) {
            break;
        }
        if (indigo_wrap(d->text, 34, &line, 1, &cut) == 0) {
            line = (indigo_line) {0, 0};
        }
        snprintf(title, sizeof title, "%u. %.*s%s", idx + 1, (int) line.len,
                 d->text + line.start, cut ? "..." : "");
        if (!d->has_target) {
            snprintf(body, sizeof body, "New post");
        } else if (d->mode == INDIGO_COMPOSE_REPLY) {
            snprintf(body, sizeof body, "Reply to @%.40s", d->target_handle);
        } else {
            snprintf(body, sizeof body, "Quote of @%.40s", d->target_handle);
        }
        indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row),
                               idx == app->draft_selected, title, body, NULL);
    }
    indigo_layout_action_pill(c, INDIGO_ACTION_OPEN, list->count > 0, false, COL_PILL_ACTIVE,
                              "A Resume");
    indigo_layout_action_pill(c, INDIGO_ACTION_REFRESH, list->count > 0, false, COL_PILL_ACTIVE,
                              app->draft_delete_armed ? "Confirm" : "Y Delete");
}

static void
build_bottom_menu(const indigo_app *app, indigo_canvas *c)
{
    char position[32];

    if (app->menu.showing_link) {
        indigo_line lines[5];
        int truncated = 0;
        unsigned n;
        indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Link address");
        indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
        n = indigo_wrap(app->menu.link_url, 48, lines, 4, &truncated);
        for (unsigned i = 0; i < n; i++) {
            indigo_canvas_text(c, 14, 52 + 23.0f * (float) i, 0.55f, COL_TEXT,
                               "%.*s%s", (int) lines[i].len,
                               app->menu.link_url + lines[i].start,
                               truncated && i + 1 == n ? "..." : "");
        }
        if (app->menu.qr_size == 0) {
            indigo_canvas_text(c, 14, 170, 0.55f, COL_TEXT_DIM, "QR unavailable for this URL.");
        }
        return;
    }
    {
        /* A facet label is the post's own text, so the title is fitted to the
         * room the Close button leaves rather than trusted to be short. */
        indigo_rect back = indigo_layout_button_rect(INDIGO_ACTION_BACK);

        indigo_layout_text_fitted(c, 14, 8, 0.75f, COL_TEXT, back.x - 22.0f,
                                  app->menu.title);
    }
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Close");

    snprintf(position, sizeof position, "%u of %u", app->menu.selected + 1, app->menu.count);
    /* Below the title (which ends near y 27) and above the first row at y 50. */
    indigo_canvas_text(c, 14, 32, 0.55f, COL_TEXT_DIM, "%s", position);

    for (unsigned i = 0; i < INDIGO_MENU_ROWS; i++) {
        const indigo_menu_item *it = indigo_menu_row(&app->menu, i, INDIGO_MENU_ROWS);
        indigo_rect r = indigo_layout_button_rect((indigo_action) (INDIGO_ACTION_MENU0 + i));
        bool active = it && app->menu.selected == app->menu.scroll + i;

        if (!it) {
            continue;
        }
        indigo_canvas_rect(c, r.x, r.y, r.w, r.h, active ? COL_PILL_ACTIVE : COL_PILL);
        {
            /* A facet label is the post's own text and can be any length. Keep
             * it inside the row; opening the item shows the full target. */
            char fitted[INDIGO_POST_NAME_MAX * 2 + 16];
            unsigned units = (unsigned) ((r.w - 28) / (INDIGO_CHAR_WIDTH * 0.7f));

            indigo_fit_text(fitted, sizeof fitted, it->label, units);
            indigo_canvas_text(c, r.x + 14, r.y + 8, 0.7f, COL_TEXT, "%s", fitted);
        }
    }
}

static void
build_bottom_compose(const indigo_app *app, indigo_canvas *c)
{
    const indigo_compose *d = &app->compose;
    indigo_rect e = indigo_layout_button_rect(INDIGO_ACTION_EDIT);
    indigo_rect a = d->has_target ? (indigo_rect) {14, 116, 292, 32}
                                  : indigo_layout_button_rect(INDIGO_ACTION_ATTACH);
    indigo_rect th = indigo_layout_button_rect(INDIGO_ACTION_THREAD_EXTEND);
    indigo_rect t = indigo_layout_button_rect(INDIGO_ACTION_TOGGLE);
    indigo_rect s = indigo_layout_button_rect(INDIGO_ACTION_SEND);
    bool can_toggle = indigo_compose_can_toggle(d);
    bool can_extend = indigo_compose_can_extend(d) && d->text[0] != '\0';

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "%s", indigo_layout_compose_title(d));
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");

    indigo_canvas_rect(c, e.x, e.y, e.w, e.h, COL_PILL);
    if (d->text[0]) {
        indigo_line lines[2];
        int cut;
        unsigned units = (unsigned) ((e.w - 20) / (INDIGO_CHAR_WIDTH * 0.6f));
        unsigned n = indigo_wrap(d->text, units, lines, 2, &cut);

        for (unsigned i = 0; i < n; i++) {
            indigo_canvas_text(c, e.x + 10, e.y + 8 + 22 * (float) i, 0.6f, COL_TEXT, "%.*s%s",
                               (int) lines[i].len, d->text + lines[i].start,
                               cut && i + 1 == n ? "..." : "");
        }
    } else {
        indigo_canvas_text(c, e.x + 10, e.y + 30, 0.7f, COL_TEXT_DIM, "Tap to write");
    }

    /* Replies and quotes keep a full-width image control. Top-level posts split
     * this row with the text-only thread action. */
    indigo_canvas_rect(c, a.x, a.y, a.w, a.h,
                       d->thread_count > 0 ? COL_PILL :
                       indigo_compose_has_image(d) ? COL_PILL_ACTIVE : COL_PILL);
    if (d->thread_count > 0) {
        indigo_canvas_text(c, a.x + 8, a.y + 7, 0.55f, COL_TEXT_DIM, "Threads are text-only");
    } else if (indigo_compose_has_image(d)) {
        indigo_canvas_text(c, a.x + 8, a.y + 7, 0.55f, COL_TEXT, "Remove image");
    } else {
        indigo_canvas_text(c, a.x + 8, a.y + 7, 0.55f, COL_TEXT, "Add image");
    }
    if (!d->has_target) {
        const char *thread_label = d->thread_count + 1 >= INDIGO_THREAD_POSTS_MAX
                                       ? "8 post limit"
                                   : indigo_compose_has_image(d) ? "Text-only threads"
                                                                 : "Add to thread";
        indigo_canvas_rect(c, th.x, th.y, th.w, th.h, can_extend ? COL_PILL_ACTIVE : COL_PILL);
        indigo_canvas_text(c, th.x + 8, th.y + 7, 0.55f,
                           can_extend ? COL_TEXT : COL_TEXT_DIM, "%s", thread_label);
    }

    /* With no target there is no reply/quote to switch, so the pill carries the
     * reply gate instead and Y cycles that. No "Replies:" prefix here: the top
     * screen already names it, and the longest wording has to fit this width. */
    if (indigo_compose_can_gate(d)) {
        indigo_canvas_rect(c, t.x, t.y, t.w, t.h, COL_PILL_ACTIVE);
        indigo_canvas_text(c, t.x + 10, t.y + 9, 0.55f, COL_TEXT, "Y  %s",
                           indigo_compose_gate_short(d));
    } else {
        indigo_canvas_rect(c, t.x, t.y, t.w, t.h, can_toggle ? COL_PILL_ACTIVE : COL_PILL);
        indigo_canvas_text(c, t.x + 10, t.y + 9, 0.6f, can_toggle ? COL_TEXT : COL_TEXT_DIM, "%s",
                           !d->has_target                        ? "Y  Plain post"
                           : d->mode == INDIGO_COMPOSE_QUOTE ? "Y  Quoting"
                                                              : "Y  Replying");
    }

    /* Drafts are local and separate from Save later's queue. Only one text post
     * is stored for now; an image or thread is refused rather than truncated. */
    {
        indigo_rect sd = indigo_layout_button_rect(INDIGO_ACTION_SAVE_DRAFT);
        bool can_draft = d->text[0] != '\0' && d->thread_count == 0 &&
                         d->image[0] == '\0' && !d->sending;

        indigo_canvas_rect(c, sd.x, sd.y, sd.w, sd.h, can_draft ? COL_PILL_ACTIVE : COL_PILL);
        indigo_canvas_text(c, sd.x + 26, sd.y + 9, 0.6f,
                           can_draft ? COL_TEXT : COL_TEXT_DIM, "Save draft");
    }

    indigo_canvas_rect(c, s.x, s.y, s.w, s.h, indigo_compose_ready(d) ? COL_PILL_ACTIVE : COL_PILL);
    indigo_canvas_text(c, s.x + 30, s.y + 9, 0.7f,
                       indigo_compose_ready(d) ? COL_TEXT : COL_TEXT_DIM, "%s",
                       d->sending ? "Posting..." : "R  Post");

    /* Save for later keeps the text for the Queued posts screen. Only a plain
     * top-level post can be saved, since the queue holds nothing else. */
    {
        indigo_rect sl = indigo_layout_button_rect(INDIGO_ACTION_SAVE_LATER);
        bool can_save = d->text[0] != '\0' && !d->has_target && d->thread_count == 0 &&
                        d->image[0] == '\0' && !d->sending;

        indigo_canvas_rect(c, sl.x, sl.y, sl.w, sl.h, can_save ? COL_PILL_ACTIVE : COL_PILL);
        indigo_canvas_text(c, sl.x + 30, sl.y + 9, 0.7f, can_save ? COL_TEXT : COL_TEXT_DIM,
                           "%s", "Save later");
    }
}

static void
build_bottom_search(const indigo_app *app, indigo_canvas *c)
{
    const indigo_search *s = &app->search;
    bool posts = indigo_search_is_posts(s);
    bool opens;
    indigo_rect q = indigo_layout_button_rect(INDIGO_ACTION_FIELD_QUERY);

    if (s->list_editing) {
        indigo_layout_action_pill(c, INDIGO_ACTION_LIST_SAVE, !s->list_saving,
                                  s->list_saving, COL_PILL_ACTIVE, "Save");
        indigo_layout_action_pill(c, INDIGO_ACTION_LIST_EDIT, true, false,
                                  COL_PILL_ACTIVE, "Cancel");
        indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
        return;
    }

    indigo_canvas_rect(c, q.x, q.y, q.w, q.h, s->query[0] ? COL_PILL_ACTIVE : COL_PILL);
    if (indigo_search_is_typed(s)) {
        const char *hint = posts ? "Tap to type words" : "Tap to type a name";

        indigo_canvas_text(c, q.x + 8, q.y + 8, 0.55f,
                           s->query[0] ? COL_TEXT : COL_TEXT_DIM, "%s",
                           s->query[0] ? s->query : hint);
    } else {
        /* The followers and following lists have no query; the box names whose
         * list this is instead of inviting typing nothing would act on. */
        indigo_canvas_rect(c, q.x, q.y, q.w, q.h, COL_PILL);
        if (s->kind == INDIGO_SEARCH_STARTER_PACK) {
            indigo_canvas_text(c, q.x + 8, q.y + 8, 0.55f, COL_TEXT_SOFT,
                               "Starter pack - %u members",
                               s->pack.member_count ? s->pack.member_count : s->count);
        } else if (s->kind == INDIGO_SEARCH_LIKED_BY || s->kind == INDIGO_SEARCH_REPOSTED_BY) {
            indigo_canvas_text(c, q.x + 8, q.y + 8, 0.55f, COL_TEXT_SOFT, "%s",
                               s->kind == INDIGO_SEARCH_LIKED_BY
                                   ? "People who liked this post"
                                   : "People who reposted this post");
        } else if (s->kind == INDIGO_SEARCH_FEED_DISCOVERY) {
            indigo_canvas_text(c, q.x + 8, q.y + 8, 0.55f, COL_TEXT_SOFT,
                               "Discover feeds - suggested generators");
        } else if (s->kind == INDIGO_SEARCH_FEED_DETAIL) {
            indigo_canvas_text(c, q.x + 8, q.y + 8, 0.55f, COL_TEXT_SOFT, "%.40s",
                               s->has_open_generator && s->open_generator.display_name[0]
                                   ? s->open_generator.display_name : "Feed details");
        } else if (s->kind == INDIGO_SEARCH_AUTHOR) {
          /* The box doubles as the tab switch: it names the person and what
           * a tap on it will show instead. */
          /* The box is narrower than a full handle and tab name, so the handle is
           * cut and the tap hint is shortened to fit left of the Back button. */
          indigo_canvas_text(
              c, q.x + 8, q.y + 8, 0.55f, COL_TEXT_SOFT, "@%.16s > %s",
              s->subject,
              wf_profile_tab_name(indigo_app_author_tab_after(app)));
        } else {
          indigo_canvas_text(c, q.x + 8, q.y + 8, 0.55f, COL_TEXT_SOFT,
                             "@%.40s", s->subject);
        }
    }
    /* The search screen has no status line in its header to give up, so the
     * button simply lands in the empty middle of the bar. */
    indigo_layout_image_button(c, app);
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");

    for (unsigned row = 0; row < INDIGO_SEARCH_ROWS; row++) {
        unsigned idx = s->scroll + row;
        char title[96];

        if (s->kind == INDIGO_SEARCH_FEED_DISCOVERY) {
            const indigo_feed_generator *g =
                indigo_search_row_generator(s, row, INDIGO_SEARCH_ROWS);

            if (!g) {
                break;
            }
            snprintf(title, sizeof title, "%.30s",
                     g->display_name[0] ? g->display_name : g->uri);
            indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row),
                                   idx == s->selected, title,
                                   g->description[0] ? g->description : g->did, NULL);
            continue;
        }
        if (s->kind == INDIGO_SEARCH_FEED_DETAIL) {
            if (row > 0 || !s->has_open_generator) {
                break;
            }
            const indigo_feed_generator *g = &s->open_generator;
            snprintf(title, sizeof title, "%.30s",
                     g->display_name[0] ? g->display_name : g->uri);
            indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row),
                                   true, title,
                                   g->description[0] ? g->description : g->did,
                                   g->avatar);
            continue;
        }
        if (s->kind == INDIGO_SEARCH_LISTS || s->kind == INDIGO_SEARCH_FEEDS) {
            const indigo_list *l = indigo_search_row_list(s, row, INDIGO_SEARCH_ROWS);

            if (!l) {
                break;
            }
            /* A list row shows its description where a person row shows a
             * handle: it is the one line that says what the list is for. */
            snprintf(title, sizeof title, "%.30s", l->name);
            indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row), idx == s->selected, title,
                     l->description[0] ? l->description : "No description", NULL);
            continue;
        }
        if (s->kind == INDIGO_SEARCH_STARTER_PACK) {
            if (idx < s->count) {
                const indigo_actor *it = indigo_search_row(s, row, INDIGO_SEARCH_ROWS);

                if (!it) {
                    break;
                }
                snprintf(title, sizeof title, "%.30s",
                         it->display_name[0] ? it->display_name : it->handle);
                indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row),
                                       idx == s->selected, title, it->handle, it->avatar);
            } else {
                const char *feed = indigo_search_row_feed(s, row, INDIGO_SEARCH_ROWS);

                if (!feed) {
                    break;
                }
                snprintf(title, sizeof title, "Feed %u", idx - s->count + 1);
                indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row),
                                       idx == s->selected, title, feed, NULL);
            }
            continue;
        }
        if (indigo_search_is_posts(s)) {
            const indigo_post *p = indigo_search_row_post(s, row, INDIGO_SEARCH_ROWS);

            if (!p) {
                break;
            }
            /* A post row leads with its author, because the text is too long
             * for one row to be identifiable by. */
            snprintf(title, sizeof title, "%.30s",
                     p->display_name[0] ? p->display_name : p->handle);
            indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row), idx == s->selected, title,
                     p->text, p->avatar);
            continue;
        }
        {
            const indigo_actor *it = indigo_search_row(s, row, INDIGO_SEARCH_ROWS);

            if (!it) {
                break;
            }
            snprintf(title, sizeof title, "%.30s",
                     it->display_name[0] ? it->display_name : it->handle);
            indigo_layout_list_row(c, (indigo_action) (INDIGO_ACTION_ROW0 + row), idx == s->selected, title,
                     it->handle, it->avatar);
        }
    }
    /* Only one pill: typing is the header box, and a second "A Type" pill at
     * the bottom would either overlap that box or need an action that means
     * something else to the touch handler. Same label as the thread screen's
     * author pill: SEL opens a profile there too, and "SEL Open" does not fit
     * a 74px pill in the baked font. Every row kind but the people ones opens
     * its row rather than a profile: a thread, a curated list, a saved feed. */
    opens = posts || indigo_search_is_lists(s) ||
            s->kind == INDIGO_SEARCH_STARTER_PACK ||
            s->kind == INDIGO_SEARCH_FEED_DISCOVERY ||
            s->kind == INDIGO_SEARCH_FEED_DETAIL;
    {
        bool has_selection;

        if (posts) {
            has_selection = indigo_search_selected_post(s) != NULL;
        } else if (s->kind == INDIGO_SEARCH_FEED_DISCOVERY) {
            has_selection = indigo_search_selected_generator(s) != NULL;
        } else if (s->kind == INDIGO_SEARCH_FEED_DETAIL) {
            has_selection = s->has_open_generator;
        } else if (indigo_search_is_lists(s)) {
            has_selection = indigo_search_selected_list(s) != NULL;
        } else if (s->kind == INDIGO_SEARCH_STARTER_PACK) {
            has_selection = indigo_search_selected(s) != NULL ||
                            indigo_search_selected_feed(s) != NULL;
        } else {
            has_selection = indigo_search_selected(s) != NULL;
        }
        indigo_layout_action_pill(c, INDIGO_ACTION_AUTHOR, has_selection,
                    s->loading, COL_PILL_ACTIVE,
                    posts ? "Thread" : opens ? "Open" : "Profile");
    }
    if (s->kind == INDIGO_SEARCH_FEEDS) {
        indigo_layout_action_pill(c, INDIGO_ACTION_FEED_DISCOVER, true, s->loading,
                                  COL_PILL_ACTIVE, "Discover");
    } else if (s->kind == INDIGO_SEARCH_FEED_DETAIL) {
        const int saved = indigo_app_feed_saved_state(app, app->request_feed_uri);
        indigo_layout_action_pill(c, INDIGO_ACTION_FEED_SAVE, saved < 0, s->loading,
                                  COL_PILL_ACTIVE, "Save");
        indigo_layout_action_pill(c, INDIGO_ACTION_FEED_PIN, saved >= 0, s->loading,
                                  COL_PILL_ACTIVE, saved == 1 ? "Unpin" : "Pin");
        indigo_layout_action_pill(c, INDIGO_ACTION_FEED_REMOVE, saved >= 0, s->loading,
                                  COL_PILL_ACTIVE, "Remove");
    }
    if (s->kind == INDIGO_SEARCH_LISTS) {
        indigo_layout_action_pill(c, INDIGO_ACTION_LIST_NEW, true, s->loading,
                                  COL_PILL_ACTIVE, "New");
        indigo_layout_action_pill(c, INDIGO_ACTION_LIST_EDIT,
                                  indigo_search_selected_list(s) != NULL, s->loading,
                                  COL_PILL_ACTIVE, "Edit");
    } else if (s->kind == INDIGO_SEARCH_LIST_MEMBERS) {
        indigo_layout_action_pill(c, INDIGO_ACTION_LIST_ADD, true, s->loading,
                                  COL_PILL_ACTIVE, "Add");
        indigo_layout_action_pill(c, INDIGO_ACTION_LIST_REMOVE,
                                  indigo_search_selected(s) != NULL && !s->loading,
                                  s->loading, COL_PILL_ACTIVE, "Remove");
    }
}

/* The top screen carries the addresses; the bottom screen says what the page
 * is and gives the one control it has. */
static void
build_bottom_credits(const indigo_app *app, indigo_canvas *c)
{
    (void) app;
    indigo_canvas_text(c, 14, 10, 0.9f, COL_TEXT, "Credits");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");

    indigo_canvas_text(c, 16, 54, 0.65f, COL_TEXT,
                       "Every repository address is printed");
    indigo_canvas_text(c, 16, 72, 0.65f, COL_TEXT,
                       "in full on the top screen.");
    indigo_canvas_text(c, 16, 100, 0.55f, COL_TEXT_SOFT,
                       "Cobalt and Indigo are console clients.");
    indigo_canvas_text(c, 16, 116, 0.55f, COL_TEXT_SOFT,
                       "Wolfram is the C SDK they share.");
    indigo_canvas_text(c, 16, 132, 0.55f, COL_TEXT_SOFT,
                       "Platinum is the Mac OS 9 client and");
    indigo_canvas_text(c, 16, 148, 0.55f, COL_TEXT_SOFT,
                       "Channel Blue the earlier Wii client.");
    indigo_canvas_text(c, 16, 178, 0.55f, COL_TEXT_DIM,
                       "https://github.com/ewanc26");
    indigo_canvas_text(c, 16, 202, 0.55f, COL_TEXT_DIM,
                       "Read an address and type it elsewhere.");
}

static void
build_bottom_settings(const indigo_app *app, indigo_canvas *c)
{
    indigo_canvas_text(c, 14, 10, 0.9f, COL_TEXT, "Settings");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");

    for (unsigned i = 0; i < 8; i++) {
        indigo_action act = (indigo_action) (INDIGO_ACTION_SETTINGS_ROW0 + i);
        indigo_rect r = indigo_layout_button_rect(act);
        bool active = (app->settings_selected == i);
        char value[64];

        indigo_layout_setting_value(app, i, value, sizeof value);
        indigo_canvas_rect(c, r.x, r.y, r.w, r.h, active ? COL_PILL_ACTIVE : COL_PILL);
        indigo_canvas_text(c, r.x + 8, r.y + 5, 0.55f,
                           active ? COL_TEXT : COL_TEXT_SOFT, "%s",
                           indigo_layout_setting_label(i));
        indigo_canvas_text(c, r.x + 8, r.y + 22, 0.7f, COL_TEXT, "%s", value);
    }
}

/* The update screen, bottom screen: Back and the one button, whose label
 * follows the state. No button is drawn while there is nothing to press, so a
 * touch during a download is not a press of something that looks available. */
static void
build_bottom_update(const indigo_app *app, indigo_canvas *c)
{
    char label[64];

    indigo_canvas_text(c, 14, 10, 0.9f, COL_TEXT, "Update");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Back");
    indigo_updater_button_label(&app->updater, label, sizeof label);
    if (label[0]) {
        indigo_rect r = indigo_layout_button_rect(INDIGO_ACTION_UPDATE);

        indigo_canvas_rect(c, r.x, r.y, r.w, r.h, COL_PILL_ACTIVE);
        indigo_canvas_text(c, r.x + 12, r.y + 11, 0.7f, COL_TEXT, "A  %s", label);
    }
    indigo_layout_paragraph(c, 14, 60, (float) INDIGO_BOTTOM_WIDTH, 0.55f, COL_TEXT_SOFT, 4,
              "Indigo replaces its own .3dsx, and only when you ask. If anything goes wrong "
              "the old build is kept.");
}

/* The viewer, bottom screen: the controls, and the description of the picture
 * rather than a caption over it. The top screen is where the picture is, and
 * text on top of a photograph reads as part of the photograph; here there is
 * room for the whole sentence. */
static void
build_bottom_image(const indigo_app *app, indigo_canvas *c)
{
    const indigo_image *img = &app->image;
    float y = 62.0f;

    indigo_canvas_text(c, 14, 8, 0.75f, COL_TEXT, "Image");
    indigo_layout_back_button(c, INDIGO_ACTION_BACK, "Close");

    if (img->alt[0] && app->settings.alt_text) {
        y = indigo_layout_paragraph(c, 14, y, (float) INDIGO_BOTTOM_WIDTH, 0.55f, COL_TEXT_SOFT, 9,
                      img->alt);
        y += 6.0f;
    } else if (!img->alt[0]) {
        /* Said rather than left blank: a picture with no description is the
         * normal case, and silence would read as a description that failed to
         * arrive. */
        indigo_canvas_text(c, 14, y, 0.55f, COL_TEXT_DIM, "The author added no description.");
        y += 20.0f;
    }
    /* Bluesky allows four images and a post carries one URL, so the viewer can
     * only ever show the first. Saying so is the difference between one picture
     * of four and a post that happens to have one picture. */
    if (img->count > 1) {
        indigo_canvas_text(c, 14, y, 0.55f, COL_TEXT_DIM, "1 of %u images.", img->count);
        y += 20.0f;
    }
    if (y + 26.0f > (float) INDIGO_BOTTOM_HEIGHT) {
        indigo_canvas_text(c, 14, (float) INDIGO_BOTTOM_HEIGHT - 14.0f, 0.55f, COL_TEXT_DIM,
                           "...");
    }
}

void
indigo_layout_build_bottom(const indigo_app *app, const indigo_input *input, indigo_canvas *c)
{
    (void) input;
    indigo_layout_set_palette(&app->settings);

    indigo_canvas_init(c, INDIGO_BOTTOM_WIDTH, INDIGO_BOTTOM_HEIGHT);
    indigo_canvas_rect(c, 0, 0, INDIGO_BOTTOM_WIDTH, INDIGO_BOTTOM_HEIGHT, COL_BG_BOTTOM);
    indigo_canvas_rect(c, 0, 0, INDIGO_BOTTOM_WIDTH, 42, COL_BAR);
    switch (app->screen) {
    case INDIGO_SCREEN_SIGNIN:
        build_bottom_signin(app, c);
        break;
    case INDIGO_SCREEN_HOME:
    case INDIGO_SCREEN_THREAD:
    case INDIGO_SCREEN_BOOKMARKS:
        build_bottom_posts(app, c);
        break;
    case INDIGO_SCREEN_PROFILE:
        build_bottom_profile(app, c);
        break;
    case INDIGO_SCREEN_PROFILE_EDIT:
        build_bottom_profile_edit(app, c);
        break;
    case INDIGO_SCREEN_NOTIFICATIONS:
        build_bottom_notifications(app, c);
        break;
    case INDIGO_SCREEN_MESSAGES:
        build_bottom_messages(app, c);
        break;
    case INDIGO_SCREEN_CHAT_REQUESTS:
        build_bottom_requests(app, c);
        break;
    case INDIGO_SCREEN_CHAT_THREAD:
        build_bottom_chat_thread(app, c);
        break;
    case INDIGO_SCREEN_CHAT_JOIN_REQUESTS:
        build_bottom_join_requests(app, c);
        break;
    case INDIGO_SCREEN_CHAT_GROUP:
        build_bottom_chat_group(app, c);
        break;
    case INDIGO_SCREEN_QUEUE:
        build_bottom_queue(app, c);
        break;
    case INDIGO_SCREEN_DRAFTS:
        build_bottom_drafts(app, c);
        break;
    case INDIGO_SCREEN_MENU:
        build_bottom_menu(app, c);
        break;
    case INDIGO_SCREEN_COMPOSE:
        build_bottom_compose(app, c);
        break;
    case INDIGO_SCREEN_SEARCH:
        build_bottom_search(app, c);
        break;
    case INDIGO_SCREEN_SETTINGS:
        build_bottom_settings(app, c);
        break;
    case INDIGO_SCREEN_CREDITS:
        build_bottom_credits(app, c);
        break;
    case INDIGO_SCREEN_IMAGE:
        build_bottom_image(app, c);
        break;
    case INDIGO_SCREEN_UPDATE:
        build_bottom_update(app, c);
        break;
    case INDIGO_SCREEN_COUNT:
        break;
    }
}

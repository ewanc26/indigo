/* The session worker: the thread, the lock, the event hand-off and the queue.
 * What the jobs do is in the session_*.c files; see session_internal.h. */

#include "atproto/session_internal.h"
#include "store/file.h"

#if defined(INDIGO_SESSION_REAL)

#define WORKER_STACK 0x20000

indigo_session_state g_session;

void
indigo_session_publish(indigo_session_event_kind kind, wf_failure_kind failure, const char *account)
{
    LightLock_Lock(&g_session.lock);
    memset(&g_session.event, 0, sizeof g_session.event);
    g_session.event.kind = kind;
    g_session.event.failure = failure;
    if (account) {
        snprintf(g_session.event.account, sizeof g_session.event.account, "%s", account);
    }
    g_session.event_ready = true;
    g_session.busy = false;
    LightLock_Unlock(&g_session.lock);
}

void
indigo_session_publish_event(const indigo_session_event *ev)
{
    LightLock_Lock(&g_session.lock);
    g_session.event = *ev;
    g_session.event_ready = true;
    g_session.busy = false;
    LightLock_Unlock(&g_session.lock);
}

/* A call failed: say what kind of failure it was, log it, and tell the app. */
void
indigo_session_publish_failure(indigo_session_event *ev, const char *what, wf_status st)
{
    ev->failure = wf_failure_classify(st, 0, NULL);
    indigo_log_warn("%s failed: wolfram status %d (%s)", what, (int) st,
                    wf_failure_tag(ev->failure));
    indigo_session_publish_event(ev);
}


static void
worker(void *arg)
{
    (void) arg;

    for (;;) {
        indigo_job j;

        LightSemaphore_Acquire(&g_session.wake, 1);
        if (g_session.quit) {
            break;
        }
        LightLock_Lock(&g_session.lock);
        j = g_session.job;
        memset(&g_session.job, 0, sizeof g_session.job);
        LightLock_Unlock(&g_session.lock);

        switch (j.kind) {
        case JOB_LOGIN:
            indigo_session_do_login(&j);
            break;
        case JOB_OAUTH:
            indigo_session_do_oauth(&j);
            break;
        case JOB_RESUME:
            indigo_session_do_resume();
            break;
        case JOB_LOGOUT:
            indigo_session_do_logout();
            break;
        case JOB_TIMELINE:
            indigo_session_do_timeline(&j);
            break;
        case JOB_BOOKMARKS:
            indigo_session_do_bookmarks(&j);
            break;
        case JOB_BOOKMARK:
            indigo_session_do_bookmark(&j);
            break;
        case JOB_POST_ACTION:
            indigo_session_do_post_action(&j);
            break;
        case JOB_DELETE_POST:
            indigo_session_do_delete_post(&j);
            break;
        case JOB_THREAD:
            indigo_session_do_thread(&j);
            break;
        case JOB_THREAD_MUTE:
            indigo_session_do_thread_mute(&j);
            break;
        case JOB_PROFILE:
            indigo_session_do_profile(&j);
            break;
        case JOB_PROFILE_UPDATE:
            indigo_session_do_profile_update(&j);
            break;
        case JOB_NOTIFICATIONS:
            indigo_session_do_notifications(&j);
            break;
        case JOB_CHAT_INBOX:
            indigo_session_do_chat_inbox();
            break;
        case JOB_CHAT_MESSAGES:
            indigo_session_do_chat_messages(&j);
            break;
        case JOB_CHAT_SEND:
            indigo_session_do_chat_send(&j);
            break;
        case JOB_CHAT_REQUESTS:
            indigo_session_do_chat_requests(j.cursor);
            break;
        case JOB_CHAT_ACCEPT:
            indigo_session_do_chat_accept(&j);
            break;
        case JOB_CHAT_DECLINE:
            indigo_session_do_chat_decline(&j);
            break;
        case JOB_CHAT_START:
            indigo_session_do_chat_start(&j);
            break;
        case JOB_CHAT_JOIN_REQUESTS:
            indigo_session_do_chat_join_requests(&j);
            break;
        case JOB_CHAT_JOIN_APPROVE:
            indigo_session_do_chat_join_approve(&j);
            break;
        case JOB_CHAT_JOIN_REJECT:
            indigo_session_do_chat_join_reject(&j);
            break;
        case JOB_CHAT_GROUP_INFO:
            indigo_session_do_chat_group_info(&j);
            break;
        case JOB_CHAT_GROUP_CREATE:
            indigo_session_do_chat_group_create(&j);
            break;
        case JOB_CHAT_GROUP_RENAME:
            indigo_session_do_chat_group_rename(&j);
            break;
        case JOB_CHAT_GROUP_ADD:
            indigo_session_do_chat_group_add(&j);
            break;
        case JOB_CHAT_GROUP_REMOVE:
            indigo_session_do_chat_group_remove(&j);
            break;
        case JOB_CHAT_JOIN_LINK:
            indigo_session_do_chat_join_link(&j);
            break;
        case JOB_SEARCH:
            indigo_session_do_search(&j);
            break;
        case JOB_FOLLOW:
            indigo_session_do_follow(&j);
            break;
        case JOB_GRAPH:
            indigo_session_do_graph(&j);
            break;
        case JOB_REPORT:
            indigo_session_do_report(&j);
            break;
        case JOB_PEOPLE:
            indigo_session_do_people(&j);
            break;
        case JOB_POST_SEARCH:
            indigo_session_do_post_search(&j);
            break;
        case JOB_AUTHOR_FEED:
            indigo_session_do_author_feed(&j);
            break;
        case JOB_LISTS:
            indigo_session_do_lists(&j);
            break;
        case JOB_LIST_MEMBERS:
            indigo_session_do_list_members(&j);
            break;
        case JOB_LIST_CREATE:
        case JOB_LIST_UPDATE:
        case JOB_LIST_ADD_MEMBER:
        case JOB_LIST_REMOVE_MEMBER:
            indigo_session_do_list_write(&j);
            break;
        case JOB_STARTER_PACK:
            indigo_session_do_starter_pack(&j);
            break;
        case JOB_FEEDS:
            indigo_session_do_feeds(&j);
            break;
        case JOB_FEED:
            indigo_session_do_feed(&j);
            break;
        case JOB_FEED_DISCOVERY:
            indigo_session_do_feed_discovery(&j);
            break;
        case JOB_FEED_GENERATOR:
            indigo_session_do_feed_generator(&j);
            break;
        case JOB_SAVED_FEEDS_V2:
            indigo_session_do_saved_feeds_v2(&j);
            break;
        case JOB_SAVE_FEED:
            indigo_session_do_save_feed(&j);
            break;
        case JOB_REMOVE_FEED:
            indigo_session_do_remove_feed(&j);
            break;
        case JOB_PIN_FEED:
            indigo_session_do_pin_feed(&j);
            break;
        case JOB_LABEL_PREF:
            indigo_session_do_label_pref(&j);
            break;
        case JOB_MUTES:
        case JOB_BLOCKS:
            indigo_session_do_moderation_list(&j);
            break;
        case JOB_PUBLISH:
            indigo_session_do_publish(&j);
            break;
        case JOB_NONE:
            break;
        }
        memset(&j, 0, sizeof j);
    }
    indigo_session_drop_agent();
}

bool
indigo_session_start(const char *session_path)
{
    int32_t prio = 0;

    if (g_session.started) {
        return true;
    }
    snprintf(g_session.path, sizeof g_session.path, "%s", session_path);
    LightLock_Init(&g_session.lock);
    LightSemaphore_Init(&g_session.wake, 0, 8);
    g_session.quit = false;
    g_session.busy = false;
    g_session.event_ready = false;

    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    g_session.thread = threadCreate(worker, NULL, WORKER_STACK, prio + 1, -2, false);
    if (!g_session.thread) {
        g_session.thread = threadCreate(worker, NULL, WORKER_STACK, prio + 1, -1, false);
    }
    if (!g_session.thread) {
        indigo_log_error("could not start the network thread");
        return false;
    }
    g_session.started = true;
    return true;
}

void
indigo_session_stop(void)
{
    if (!g_session.started) {
        return;
    }
    g_session.quit = true;
    LightSemaphore_Release(&g_session.wake, 1);
    threadJoin(g_session.thread, U64_MAX);
    threadFree(g_session.thread);
    g_session.thread = NULL;
    g_session.started = false;
    memset(&g_session.job, 0, sizeof g_session.job);
    indigo_session_wipe(&g_session.saved);
}

bool
indigo_session_enqueue(const indigo_job *j)
{
    bool ok = false;

    if (!g_session.started) {
        return false;
    }
    LightLock_Lock(&g_session.lock);
    /* An unpolled event (and the page behind it) must not be overwritten. */
    if (!g_session.busy && !g_session.event_ready) {
        g_session.busy = true;
        g_session.job = *j;
        ok = true;
    }
    LightLock_Unlock(&g_session.lock);
    if (ok) {
        LightSemaphore_Release(&g_session.wake, 1);
    }
    return ok;
}


bool
indigo_session_busy(void)
{
    bool busy;

    if (!g_session.started) {
        return true;
    }
    LightLock_Lock(&g_session.lock);
    busy = g_session.busy || g_session.event_ready;
    LightLock_Unlock(&g_session.lock);
    return busy;
}

const indigo_post *
indigo_session_page(unsigned *count)
{
    *count = g_session.page_count;
    return g_session.page;
}

const indigo_post *
indigo_session_bookmarks(unsigned *count)
{
    *count = g_session.bookmark_count;
    return g_session.bookmarks;
}

bool
indigo_session_poll(indigo_session_event *out)
{
    bool ready = false;

    if (!g_session.started) {
        return false;
    }
    LightLock_Lock(&g_session.lock);
    if (g_session.event_ready) {
        *out = g_session.event;
        g_session.event_ready = false;
        ready = true;
    }
    LightLock_Unlock(&g_session.lock);
    return ready;
}

bool
indigo_session_has_saved(void)
{
    /* Startup asks this before anything loads the file, so recovery from a
     * power cut has to happen here as well. */
    indigo_file_recover(g_session.path);

    FILE *f = fopen(g_session.path, "rb");

    if (!f) {
        return false;
    }
    fclose(f);
    return true;
}

#endif /* 3DS with Wolfram */

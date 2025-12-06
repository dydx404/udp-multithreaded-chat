#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#include "server.h"

// ===== PE2: inactivity configuration =====
#define INACTIVITY_THRESHOLD 20   // seconds idle before ping (for testing)
#define MONITOR_INTERVAL     2    // monitor loop period
#define PING_TIMEOUT         5    // extra seconds after ping before removal

// ===== PE1 History prototypes =====
void history_add(const char *msg);
void history_send_to(client_t *c);

// ===== PE1: global history buffer definition =====
history_buffer_t g_history = {
    .count = 0,
    .start = 0,
    .lock  = PTHREAD_MUTEX_INITIALIZER
};

/* --------------------------------------------------------------------------
 * Listener + dispatcher
 * -------------------------------------------------------------------------- */

void *server_listener_thread(void *arg)
{
    int sd = *(int *)arg;

    while (1) {
        request_t *req = malloc(sizeof(request_t));
        if (!req) {
            continue;
        }

        int rc = udp_socket_read(sd, &req->addr, req->buffer, BUFFER_SIZE);
        if (rc <= 0) {
            free(req);
            continue;
        }

        req->sd = sd;
        req->buffer[rc] = '\0';

        pthread_t tid;
        pthread_create(&tid, NULL, server_request_thread, req);
        pthread_detach(tid);
    }

    return NULL;
}

void *server_request_thread(void *arg)
{
    request_t *req = (request_t *)arg;
    handle_request(req);
    free(req);
    return NULL;
}

/* --------------------------------------------------------------------------
 * Request dispatch + activity accounting
 * -------------------------------------------------------------------------- */

void handle_request(request_t *req)
{
    // Parse command and content
    char *cmd     = strtok(req->buffer, "$");
    char *content = strtok(NULL, "");

    if (!cmd) return;

    client_t *c = find_client_by_addr(&req->addr);

    // 1️⃣ Handle ret-ping$ explicitly: no "user activity", just bookkeeping
    if (strcmp(cmd, CMD_RETPING) == 0) {
        if (c) {
            // We could track liveness via this, but for "user inactivity"
            // semantics we only care about real commands.
            // c->ping_outstanding = 0;    // optional
        }
        return;
    }

    // 2️⃣ Real user commands update last_active
    if (c &&
       (strcmp(cmd, CMD_SAY)    == 0 ||
        strcmp(cmd, CMD_SAYTO)  == 0 ||
        strcmp(cmd, CMD_MUTE)   == 0 ||
        strcmp(cmd, CMD_UNMUTE) == 0 ||
        strcmp(cmd, CMD_RENAME) == 0 ||
        strcmp(cmd, CMD_KICK)   == 0))
    {
        c->last_active = time(NULL);
        c->ping_outstanding = 0;   // reset ping state on explicit action
    }

    // 3️⃣ Dispatch by command
    if (strcmp(cmd, CMD_CONN) == 0) {
        handle_conn(req, content);
    }
    else if (strcmp(cmd, CMD_SAY) == 0) {
        handle_say(req, content);
    }
    else if (strcmp(cmd, CMD_SAYTO) == 0) {
        if (!content) return;
        char *target = strtok(content, " ");
        char *msg    = strtok(NULL, "");
        handle_sayto(req, target, msg);
    }
    else if (strcmp(cmd, CMD_MUTE) == 0) {
        handle_mute(req, content);
    }
    else if (strcmp(cmd, CMD_UNMUTE) == 0) {
        handle_unmute(req, content);
    }
    else if (strcmp(cmd, CMD_RENAME) == 0) {
        handle_rename(req, content);
    }
    else if (strcmp(cmd, CMD_DISCONN) == 0) {
        handle_disconn(req);
    }
    else if (strcmp(cmd, CMD_KICK) == 0) {
        handle_kick(req, content);
    }
}

/* --------------------------------------------------------------------------
 * Client lookup helpers
 * -------------------------------------------------------------------------- */

client_t *find_client_by_addr(struct sockaddr_in *addr)
{
    pthread_rwlock_rdlock(&client_lock);
    client_t *cur = client_list;
    while (cur) {
        if (cur->addr.sin_addr.s_addr == addr->sin_addr.s_addr &&
            cur->addr.sin_port        == addr->sin_port) {
            pthread_rwlock_unlock(&client_lock);
            return cur;
        }
        cur = cur->next;
    }
    pthread_rwlock_unlock(&client_lock);
    return NULL;
}

client_t *find_client_by_name(const char *name)
{
    pthread_rwlock_rdlock(&client_lock);
    client_t *cur = client_list;
    while (cur) {
        if (strcmp(cur->name, name) == 0) {
            pthread_rwlock_unlock(&client_lock);
            return cur;
        }
        cur = cur->next;
    }
    pthread_rwlock_unlock(&client_lock);
    return NULL;
}

/* --------------------------------------------------------------------------
 * Request handlers
 * -------------------------------------------------------------------------- */

void handle_conn(request_t *req, const char *name)
{
    if (!name) return;

    client_t *c = malloc(sizeof(client_t));
    if (!c) return;

    strncpy(c->name, name, MAX_NAME_LEN - 1);
    c->name[MAX_NAME_LEN - 1] = '\0';

    c->addr            = req->addr;
    c->muted           = NULL;
    c->last_active     = time(NULL);
    c->ping_outstanding = 0;
    c->ping_sent_time   = 0;
    c->next             = NULL;

    pthread_rwlock_wrlock(&client_lock);
    c->next   = client_list;
    client_list = c;
    pthread_rwlock_unlock(&client_lock);

    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf),
             "Hi %s, you have successfully connected to the chat\n", c->name);

    udp_socket_write(req->sd, &req->addr, buf, strlen(buf) + 1);

    // PE1: send last N broadcast messages
    history_send_to(c);
}

int is_muted(client_t *receiver, const char *sender)
{
    muted_node_t *m = receiver->muted;
    while (m) {
        if (strcmp(m->name, sender) == 0)
            return 1;
        m = m->next;
    }
    return 0;
}

void handle_say(request_t *req, const char *msg)
{
    if (!msg) return;

    client_t *sender = find_client_by_addr(&req->addr);
    if (!sender) return;

    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf), "%s: %s\n", sender->name, msg);

    // PE1: record in history
    history_add(buf);

    pthread_rwlock_rdlock(&client_lock);

    client_t *cur = client_list;
    while (cur) {
        if (!is_muted(cur, sender->name)) {
            udp_socket_write(req->sd, &cur->addr,
                             buf, strlen(buf) + 1);
        }
        cur = cur->next;
    }

    pthread_rwlock_unlock(&client_lock);
}

void handle_disconn(request_t *req)
{
    pthread_rwlock_wrlock(&client_lock);

    client_t **pp = &client_list;
    while (*pp) {
        if ((*pp)->addr.sin_port        == req->addr.sin_port &&
            (*pp)->addr.sin_addr.s_addr == req->addr.sin_addr.s_addr) {

            client_t *tmp = *pp;
            *pp = tmp->next;

            char msg[] = "Disconnected. Bye!\n";
            udp_socket_write(req->sd, &tmp->addr, msg, strlen(msg) + 1);

            free(tmp);
            break;
        }
        pp = &(*pp)->next;
    }

    pthread_rwlock_unlock(&client_lock);
}

void handle_sayto(request_t *req, const char *target, const char *msg)
{
    if (!target || !msg) return;

    client_t *sender   = find_client_by_addr(&req->addr);
    if (!sender) return;

    client_t *receiver = find_client_by_name(target);
    if (!receiver) return;

    if (is_muted(receiver, sender->name)) return;

    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf), "%s (private): %s\n", sender->name, msg);

    udp_socket_write(req->sd, &receiver->addr, buf, strlen(buf) + 1);
}

void handle_mute(request_t *req, const char *name)
{
    if (!name) return;

    client_t *c = find_client_by_addr(&req->addr);
    if (!c) return;

    while (*name == ' ') name++;   // trim leading spaces

    muted_node_t *m = malloc(sizeof(muted_node_t));
    if (!m) return;

    strncpy(m->name, name, MAX_NAME_LEN - 1);
    m->name[MAX_NAME_LEN - 1] = '\0';

    m->next = c->muted;
    c->muted = m;
}

void handle_unmute(request_t *req, const char *name)
{
    if (!name) return;

    client_t *c = find_client_by_addr(&req->addr);
    if (!c) return;

    while (*name == ' ') name++;   // trim spaces

    muted_node_t **pp = &c->muted;
    while (*pp) {
        if (strcmp((*pp)->name, name) == 0) {
            muted_node_t *tmp = *pp;
            *pp = tmp->next;
            free(tmp);

            char buf[BUFFER_SIZE];
            snprintf(buf, sizeof(buf), "Unmuted %s\n", name);
            udp_socket_write(req->sd, &req->addr,
                             buf, strlen(buf) + 1);
            return;
        }
        pp = &(*pp)->next;
    }

    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf), "%s was not muted\n", name);
    udp_socket_write(req->sd, &req->addr,
                     buf, strlen(buf) + 1);
}

void handle_rename(request_t *req, const char *new_name)
{
    if (!new_name) return;

    client_t *c = find_client_by_addr(&req->addr);
    if (!c) return;

    pthread_rwlock_wrlock(&client_lock);
    strncpy(c->name, new_name, MAX_NAME_LEN - 1);
    c->name[MAX_NAME_LEN - 1] = '\0';
    pthread_rwlock_unlock(&client_lock);

    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf),
             "You are now known as %s\n", c->name);

    udp_socket_write(req->sd, &req->addr, buf, strlen(buf) + 1);
}

void handle_kick(request_t *req, const char *name)
{
    if (!name) return;

    // Admin check: reserved port 6666
    if (ntohs(req->addr.sin_port) != 6666) {
        printf("[KICK] Rejected: not admin (port %d)\n",
               ntohs(req->addr.sin_port));
        return;
    }

    while (*name == ' ') name++;   // trim

    printf("[KICK] Admin requests removal of '%s'\n", name);

    pthread_rwlock_wrlock(&client_lock);

    client_t **pp = &client_list;
    while (*pp) {
        if (strcmp((*pp)->name, name) == 0) {
            client_t *victim = *pp;
            *pp = victim->next;

            char msg1[] = "You have been removed from the chat\n";
            udp_socket_write(req->sd, &victim->addr,
                             msg1, strlen(msg1) + 1);

            char buf[BUFFER_SIZE];
            snprintf(buf, sizeof(buf),
                     "%s has been removed from the chat\n", victim->name);

            client_t *cur = client_list;
            while (cur) {
                udp_socket_write(req->sd, &cur->addr,
                                 buf, strlen(buf) + 1);
                cur = cur->next;
            }

            printf("[KICK] %s successfully removed\n", victim->name);
            free(victim);
            pthread_rwlock_unlock(&client_lock);
            return;
        }
        pp = &(*pp)->next;
    }

    pthread_rwlock_unlock(&client_lock);
    printf("[KICK] Target '%s' not found\n", name);
}

/* --------------------------------------------------------------------------
 * PE2: inactivity monitor (based on *user* actions, not ret-ping)
 * -------------------------------------------------------------------------- */

void *inactive_monitor_thread(void *arg)
{
    (void)arg;

    printf("[MONITOR] thread started\n");

    while (1) {
        sleep(MONITOR_INTERVAL);
        time_t now = time(NULL);

        pthread_rwlock_wrlock(&client_lock);

        client_t *prev = NULL;
        client_t *cur  = client_list;

        while (cur) {
            double idle = difftime(now, cur->last_active);

            printf("[MONITOR] %s idle=%.0f ping=%d\n",
                   cur->name, idle, cur->ping_outstanding);

            // Phase 1: send ping once after threshold
            if (!cur->ping_outstanding &&
                idle > INACTIVITY_THRESHOLD) {

                char ping_buf[BUFFER_SIZE];
                snprintf(ping_buf, sizeof(ping_buf), CMD_PING "$");

                udp_socket_write(g_server_sd,
                                 &cur->addr,
                                 ping_buf, strlen(ping_buf) + 1);

                cur->ping_outstanding = 1;
                cur->ping_sent_time   = now;

                printf("[MONITOR] ping armed for %s\n", cur->name);
            }

            // Phase 2: if still no user activity after threshold+timeout, remove
            if (idle > INACTIVITY_THRESHOLD + PING_TIMEOUT) {

                printf("[MONITOR] removing %s due to inactivity\n", cur->name);

                char notice[BUFFER_SIZE];
                snprintf(notice, sizeof(notice),
                         "%s removed due to inactivity\n", cur->name);

                // Broadcast
                for (client_t *b = client_list; b; b = b->next) {
                    udp_socket_write(g_server_sd,
                                     &b->addr,
                                     notice, strlen(notice) + 1);
                }

                // Unlink safely
                if (prev == NULL) {
                    client_list = cur->next;
                    free(cur);
                    cur = client_list;
                    continue;
                } else {
                    prev->next = cur->next;
                    free(cur);
                    cur = prev->next;
                    continue;
                }
            }

            prev = cur;
            cur  = cur->next;
        }

        pthread_rwlock_unlock(&client_lock);
    }

    return NULL;
}

/* --------------------------------------------------------------------------
 * PE1: history buffer helpers
 * -------------------------------------------------------------------------- */

void history_add(const char *msg)
{
    pthread_mutex_lock(&g_history.lock);

    int idx;
    if (g_history.count < HISTORY_SIZE) {
        idx = (g_history.start + g_history.count) % HISTORY_SIZE;
        g_history.count++;
    } else {
        idx = g_history.start;
        g_history.start = (g_history.start + 1) % HISTORY_SIZE;
    }

    snprintf(g_history.messages[idx], BUFFER_SIZE, "%s", msg);

    pthread_mutex_unlock(&g_history.lock);
}

void history_send_to(client_t *c)
{
    pthread_mutex_lock(&g_history.lock);

    int idx = g_history.start;

    for (int i = 0; i < g_history.count; i++) {
        char buf[BUFFER_SIZE];
        snprintf(buf, sizeof(buf),
                 "[History] %s\n", g_history.messages[idx]);

        udp_socket_write(g_server_sd,
                         &c->addr,
                         buf, strlen(buf) + 1);

        idx = (idx + 1) % HISTORY_SIZE;
    }

    pthread_mutex_unlock(&g_history.lock);
}

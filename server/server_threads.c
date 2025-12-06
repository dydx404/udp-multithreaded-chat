#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "server.h"

// ===== PE1 History Prototypes =====
void history_add(const char *msg);
void history_send_to(client_t *c);



history_buffer_t g_history = {
    .count = 0,
    .start = 0,
    .lock  = PTHREAD_MUTEX_INITIALIZER
};


void *server_listener_thread(void *arg)
{
    int sd = *(int *)arg;

    while (1) {
        request_t *req = malloc(sizeof(request_t));
        if (!req) continue;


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
}

void *server_request_thread(void *arg)
{
    request_t *req = (request_t *)arg;
    handle_request(req);
    free(req);
    return NULL;
}

void handle_request(request_t *req)
{
    char *cmd = strtok(req->buffer, "$");
    char *content = strtok(NULL, "");

    client_t *c = find_client_by_addr(&req->addr);
    if (c) c->last_active = time(NULL);

    if (!cmd) return;

    if (strcmp(cmd, CMD_CONN) == 0) {
        handle_conn(req, content);
    }
    else if (strcmp(cmd, CMD_SAY) == 0) {
        handle_say(req, content);
    }
    else if (strcmp(cmd, CMD_SAYTO) == 0) {
        char *target = strtok(content, " ");
        char *msg = strtok(NULL, "");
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

client_t *find_client_by_addr(struct sockaddr_in *addr)
{
    pthread_rwlock_rdlock(&client_lock);
    client_t *cur = client_list;
    while (cur) {
        if (cur->addr.sin_addr.s_addr == addr->sin_addr.s_addr &&
            cur->addr.sin_port == addr->sin_port) {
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

void handle_conn(request_t *req, const char *name)
{
    client_t *c = malloc(sizeof(client_t));
    strncpy(c->name, name, MAX_NAME_LEN);
    c->addr = req->addr;
    c->muted = NULL;
    c->last_active = time(NULL);

    pthread_rwlock_wrlock(&client_lock);
    c->next = client_list;
    client_list = c;
    pthread_rwlock_unlock(&client_lock);

    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf),
             "Hi %s, you have successfully connected to the chat\n", c->name);

    udp_socket_write(req->sd, &req->addr, buf, strlen(buf) + 1);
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
    client_t *sender = find_client_by_addr(&req->addr);
    if (!sender) return;

    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf), "%s: %s\n", sender->name, msg);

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
        if ((*pp)->addr.sin_port == req->addr.sin_port) {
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

    client_t *sender = find_client_by_addr(&req->addr);
    if (!sender) return;

    client_t *receiver = find_client_by_name(target);
    if (!receiver) return;

    // Check mute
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

    // --- TRIM LEADING SPACES ---
    while (*name == ' ') name++;

    muted_node_t *m = malloc(sizeof(muted_node_t));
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

    // --- TRIM LEADING SPACES (CRITICAL) ---
    while (*name == ' ') name++;

    muted_node_t **pp = &c->muted;

    while (*pp) {
        if (strcmp((*pp)->name, name) == 0) {
            muted_node_t *tmp = *pp;
            *pp = tmp->next;
            free(tmp);

            // Optional confirmation to client:
            char buf[BUFFER_SIZE];
            snprintf(buf, sizeof(buf),
                     "Unmuted %s\n", name);
            udp_socket_write(req->sd, &req->addr,
                             buf, strlen(buf) + 1);

            return;
        }
        pp = &(*pp)->next;
    }

    // Optional: feedback if target wasn't muted
    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf),
             "%s was not muted\n", name);
    udp_socket_write(req->sd, &req->addr,
                     buf, strlen(buf) + 1);
}



void handle_rename(request_t *req, const char *new_name)
{
    if (!new_name) return;

    client_t *c = find_client_by_addr(&req->addr);
    if (!c) return;

    pthread_rwlock_wrlock(&client_lock);
    strncpy(c->name, new_name, MAX_NAME_LEN);
    pthread_rwlock_unlock(&client_lock);

    char buf[BUFFER_SIZE];
    snprintf(buf, sizeof(buf),
             "You are now known as %s\n", c->name);

    udp_socket_write(req->sd, &req->addr, buf, strlen(buf) + 1);
}

void handle_kick(request_t *req, const char *name)
{
    if (!name) return;

    // --- ADMIN CHECK ---
    if (ntohs(req->addr.sin_port) != 6666) {
        printf("[KICK] Rejected: not admin (port %d)\n",
               ntohs(req->addr.sin_port));
        return;
    }

    // --- TRIM LEADING SPACES ---
    while (*name == ' ') name++;

    printf("[KICK] Admin requests removal of '%s'\n", name);

    pthread_rwlock_wrlock(&client_lock);

    client_t **pp = &client_list;

    while (*pp) {
        if (strcmp((*pp)->name, name) == 0) {

            client_t *victim = *pp;
            *pp = victim->next;   // ✅ correct unlink (even at head)

            // Notify victim
            char msg1[] = "You have been removed from the chat\n";
            udp_socket_write(req->sd, &victim->addr,
                             msg1, strlen(msg1) + 1);

            // Broadcast to everyone else
            char buf[BUFFER_SIZE];
            snprintf(buf, sizeof(buf),
                     "%s has been removed from the chat\n",
                     victim->name);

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

    printf("[KICK] Target '%s' not found in client list\n", name);
}


#define INACTIVITY_LIMIT 300   // 5 minutes
#define PING_INTERVAL    5
#define PING_TIMEOUT     10

void *inactive_monitor_thread(void *arg)
{
    int sd = *(int *)arg;

    while (1) {
        sleep(PING_INTERVAL);
        time_t now = time(NULL);

        pthread_rwlock_rdlock(&client_lock);
        client_t *cur = client_list;
        while (cur) {
            if (now - cur->last_active > INACTIVITY_LIMIT) {

                char ping[] = CMD_PING "$";
                udp_socket_write(sd, &cur->addr,
                                 ping, strlen(ping) + 1);
            }
            cur = cur->next;
        }
        pthread_rwlock_unlock(&client_lock);
    }
}

// ===== PE1: History Buffer Helpers =====

void history_add(const char *msg)
{
    pthread_mutex_lock(&g_history.lock);

    int idx;

    if (g_history.count < HISTORY_SIZE) {
        // buffer not full yet
        idx = (g_history.start + g_history.count) % HISTORY_SIZE;
        g_history.count++;
    } else {
        // overwrite oldest entry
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
                         buf,
                         strlen(buf) + 1);

        idx = (idx + 1) % HISTORY_SIZE;
    }

    pthread_mutex_unlock(&g_history.lock);
}


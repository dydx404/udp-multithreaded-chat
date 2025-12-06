#ifndef SERVER_H
#define SERVER_H

#include <netinet/in.h>
#include <pthread.h>
#include <time.h>

#include "../common/protocol.h"
#include "../common/udp.h"

#define HISTORY_SIZE 15

typedef struct {
    char messages[HISTORY_SIZE][BUFFER_SIZE];
    int  count;    // number of valid messages (0..HISTORY_SIZE)
    int  start;    // index of oldest message
    pthread_mutex_t lock;
} history_buffer_t;

extern history_buffer_t g_history;


// ===== Muted list =====
typedef struct muted_node {
    char name[MAX_NAME_LEN];
    struct muted_node *next;
} muted_node_t;

// ===== Client struct =====
typedef struct client {
    struct sockaddr_in addr;
    char name[MAX_NAME_LEN];
    muted_node_t *muted;

    time_t last_active;        // last activity time (PE2)
    int    ping_outstanding;  // whether ping$ is active
    time_t ping_sent_time;    // when ping$ was sent

    struct client *next;
} client_t;


// ===== Request wrapper for thread =====
typedef struct {
    int sd;
    struct sockaddr_in addr;
    char buffer[BUFFER_SIZE];
} request_t;

// ===== Global state =====
extern client_t *client_list;
extern int g_server_sd;
extern pthread_rwlock_t client_lock;



// ===== Thread entry points =====
void *server_listener_thread(void *arg);
void *server_request_thread(void *arg);
void *inactive_monitor_thread(void *arg);

// ===== Core handlers =====
void handle_request(request_t *req);
void handle_conn(request_t *req, const char *name);
void handle_say(request_t *req, const char *msg);
void handle_sayto(request_t *req, const char *target, const char *msg);
void handle_mute(request_t *req, const char *name);
void handle_unmute(request_t *req, const char *name);
void handle_rename(request_t *req, const char *new_name);
void handle_disconn(request_t *req);
void handle_kick(request_t *req, const char *name);

// ===== Helpers =====
client_t *find_client_by_addr(struct sockaddr_in *addr);
client_t *find_client_by_name(const char *name);
int is_muted(client_t *receiver, const char *sender);

#endif

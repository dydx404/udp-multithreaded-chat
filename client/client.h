#ifndef CLIENT_H
#define CLIENT_H

#include <stdio.h>
#include <netinet/in.h>
#include <pthread.h>

#include "../common/protocol.h"
#include "../common/udp.h"

typedef struct {
    int sd;                         // UDP socket descriptor
    struct sockaddr_in server_addr; // server IP:port
    FILE *chat_log;                 // iChat.txt (optional but recommended)
    char username[MAX_NAME_LEN];    // our name (for convenience/logging)
} client_context_t;

// Thread functions
void *sender_thread(void *arg);
void *listener_thread(void *arg);

// Helper to initialise context + send initial conn$
int client_init(client_context_t *ctx,
                const char *server_ip,
                int server_port,
                const char *username,
                const char *log_path);

#endif

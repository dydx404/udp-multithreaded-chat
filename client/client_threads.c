#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>

#include "client.h"
#include "ui_ncurses.h"

/* =========================
   Client Initialisation
   ========================= */

int client_init(client_context_t *ctx,
                const char *server_ip,
                int server_port,
                const char *username,
                const char *log_path)
{
    // 1. Open UDP socket
    if (strcmp(username, "Admin") == 0) {
        ctx->sd = udp_socket_open(6666);
        printf("[CLIENT] Admin mode: bound to port 6666\n");
    } else {
        ctx->sd = udp_socket_open(0);
    }

    if (ctx->sd < 0) {
        perror("udp_socket_open");
        return -1;
    }

    // 2. Setup server address
    if (set_socket_addr(&ctx->server_addr, server_ip, server_port) < 0) {
        fprintf(stderr, "Invalid server IP address\n");
        close(ctx->sd);
        return -1;
    }

    // 3. Open chat log file if requested
    ctx->chat_log = NULL;
    if (log_path != NULL) {
        ctx->chat_log = fopen(log_path, "a");
        if (!ctx->chat_log) {
            perror("fopen chat log");
        }
    }

    // 4. Store username
    strncpy(ctx->username, username, MAX_NAME_LEN - 1);
    ctx->username[MAX_NAME_LEN - 1] = '\0';

    // 5. Send initial conn$
    char buffer[BUFFER_SIZE];
    snprintf(buffer, sizeof(buffer), CMD_CONN "$%s", ctx->username);

    int rc = udp_socket_write(ctx->sd, &ctx->server_addr,
                              buffer, strlen(buffer) + 1);
    if (rc < 0) {
        perror("udp_socket_write (conn)");
        if (ctx->chat_log) fclose(ctx->chat_log);
        close(ctx->sd);
        return -1;
    }

    // 6. Read confirmation
    struct sockaddr_in responder;
    rc = udp_socket_read(ctx->sd, &responder, buffer, sizeof(buffer));
    if (rc > 0) {
        buffer[rc] = '\0';
        ui_print_message(buffer);

        if (ctx->chat_log) {
            fprintf(ctx->chat_log, "%s", buffer);
            fflush(ctx->chat_log);
        }
    }

    return 0;
}

/* =========================
   Sender Thread (INPUT)
   ========================= */

void *sender_thread(void *arg)
{
    client_context_t *ctx = (client_context_t *)arg;
    char line[BUFFER_SIZE];

    while (1) {
        // ✅ Blocking input — NO LOCK
        ui_get_input(line, sizeof(line));

        if (line[0] == '\0') continue;

        int rc = udp_socket_write(ctx->sd, &ctx->server_addr,
                                  line, strlen(line) + 1);
        if (rc < 0) {
            perror("udp_socket_write (sender)");
        }

        if (strncmp(line, CMD_DISCONN "$", strlen(CMD_DISCONN) + 1) == 0) {
            break;
        }
    }

    return NULL;
}

/* =========================
   Listener Thread (CHAT)
   ========================= */

void *listener_thread(void *arg)
{
    client_context_t *ctx = (client_context_t *)arg;
    char buffer[BUFFER_SIZE];
    struct sockaddr_in responder;

    while (1) {
        int rc = udp_socket_read(ctx->sd, &responder, buffer, sizeof(buffer));
        if (rc <= 0) continue;

        buffer[rc] = '\0';

        // ✅ Handle ping$
        if (strncmp(buffer, CMD_PING "$", strlen(CMD_PING) + 1) == 0) {
            char reply[] = CMD_RETPING "$";
            udp_socket_write(ctx->sd, &ctx->server_addr,
                             reply, strlen(reply) + 1);
            continue;
        }

        // ✅ Print to chat window only
        ui_print_message(buffer);

        if (ctx->chat_log) {
            fprintf(ctx->chat_log, "%s", buffer);
            fflush(ctx->chat_log);
        }

        if (strstr(buffer, "Disconnected. Bye!") ||
            strstr(buffer, "You have been removed from the chat")) {
            break;
        }
    }

    return NULL;
}

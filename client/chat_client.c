#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

#include "ui_ncurses.h"
#include "client.h"

int main(int argc, char *argv[])
{
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <username> [server_ip]\n", argv[0]);
        return EXIT_FAILURE;
    }

    const char *username  = argv[1];
    const char *server_ip = (argc >= 3) ? argv[2] : "127.0.0.1";

    // Start ncurses BEFORE threads
    ui_init();

    client_context_t ctx;

    if (client_init(&ctx, server_ip, SERVER_PORT, username, "iChat.txt") < 0) {
        ui_shutdown();
        fprintf(stderr, "Failed to initialise client\n");
        return EXIT_FAILURE;
    }

    pthread_t sender_tid, listener_tid;

    if (pthread_create(&listener_tid, NULL, listener_thread, &ctx) != 0) {
        ui_shutdown();
        perror("pthread_create listener");
        return EXIT_FAILURE;
    }

    if (pthread_create(&sender_tid, NULL, sender_thread, &ctx) != 0) {
        ui_shutdown();
        perror("pthread_create sender");
        return EXIT_FAILURE;
    }

    // Wait for sender to exit
    pthread_join(sender_tid, NULL);

    // Stop listener cleanly
    pthread_cancel(listener_tid);
    pthread_join(listener_tid, NULL);

    if (ctx.chat_log) fclose(ctx.chat_log);
    close(ctx.sd);

    // Shutdown ncurses AFTER threads exit
    ui_shutdown();

    return EXIT_SUCCESS;
}

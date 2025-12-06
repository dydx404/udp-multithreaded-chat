#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>

#include "server.h"

//  Global server socket (used by PE1 history + all handlers)
int g_server_sd;

//  Global client list + lock
client_t *client_list = NULL;
pthread_rwlock_t client_lock;

int main(void)
{
    // 1️⃣ Open server socket (GLOBAL)
    g_server_sd = udp_socket_open(SERVER_PORT);
    if (g_server_sd < 0) {
        perror("udp_socket_open");
        exit(EXIT_FAILURE);
    }

    // 2️ Init client list lock
    pthread_rwlock_init(&client_lock, NULL);

    // 3️ Start server listener thread
    pthread_t listener_tid;
    pthread_create(&listener_tid, NULL,
                   server_listener_thread,
                   &g_server_sd);

    //  PE2 paused for now (do NOT start inactive monitor yet)
    
    pthread_t monitor_tid;
    setbuf(stdout, NULL);
    pthread_create(&monitor_tid, NULL,
                   inactive_monitor_thread,
                   &g_server_sd);
    

    // 4️ Wait for listener (server runs forever)
    pthread_join(listener_tid, NULL);

    // 5️ Shutdown cleanup (normally unreachable)
    close(g_server_sd);
    pthread_rwlock_destroy(&client_lock);

    return 0;
}

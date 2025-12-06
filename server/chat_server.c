#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>

#include "server.h"

client_t *client_list = NULL;
pthread_rwlock_t client_lock;

int main()
{
    int sd = udp_socket_open(SERVER_PORT);
    if (sd < 0) {
        perror("udp_socket_open");
        exit(1);
    }

    pthread_rwlock_init(&client_lock, NULL);

    pthread_t listener_tid, monitor_tid;

    pthread_create(&listener_tid, NULL, server_listener_thread, &sd);
    pthread_create(&monitor_tid, NULL, inactive_monitor_thread, &sd);

    pthread_join(listener_tid, NULL);
    pthread_join(monitor_tid, NULL);

    close(sd);
    return 0;
}

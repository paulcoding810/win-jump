#ifndef IPC_H
#define IPC_H

#include <stdbool.h>
#include <stddef.h>
#include "config.h"

typedef struct {
    int listen_fd;
    char socket_path[256];
} IPCServer;

typedef struct {
    int fd;
} IPCClient;

bool ipc_server_init(IPCServer *server, const char *path);
void ipc_server_stop(IPCServer *server);
bool ipc_server_handle(IPCServer *server, Config *config);

bool ipc_client_connect(IPCClient *client, const char *path);
void ipc_client_close(IPCClient *client);
bool ipc_client_send(IPCClient *client, const char *msg);
bool ipc_client_recv(IPCClient *client, char *buf, size_t buflen);

#endif

#ifndef IPC_H
#define IPC_H

#include "config.h"
#include <stdbool.h>
#include <stddef.h>

typedef struct {
  int listen_fd;
  char socket_path[256];
} IPCServer;

typedef struct {
  int fd;
} IPCClient;

bool ipc_server_init(IPCServer *server, const char *path);
void ipc_server_stop(IPCServer *server);
typedef struct {
  Config *config;
  void (*reload)(void);
  const char *hotkey_failures; // keys that couldn't be registered
} IPCContext;

bool ipc_server_handle(IPCServer *server, const IPCContext *ctx);

bool ipc_client_connect(IPCClient *client, const char *path);
void ipc_client_close(IPCClient *client);
bool ipc_client_send(IPCClient *client, const char *msg);
bool ipc_client_recv(IPCClient *client, char *buf, size_t buflen);

#endif

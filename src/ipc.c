#include "ipc.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <errno.h>
#include <fcntl.h>

bool ipc_server_init(IPCServer *server, const char *path) {
    strncpy(server->socket_path, path, sizeof(server->socket_path) - 1);
    server->listen_fd = -1;
    
    unlink(path);
    
    server->listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server->listen_fd < 0) {
        log_message("Failed to create IPC socket: %s", strerror(errno));
        return false;
    }
    
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);
    
    if (bind(server->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        log_message("Failed to bind IPC socket: %s", strerror(errno));
        close(server->listen_fd);
        server->listen_fd = -1;
        return false;
    }
    
    if (listen(server->listen_fd, 5) < 0) {
        log_message("Failed to listen on IPC socket: %s", strerror(errno));
        close(server->listen_fd);
        server->listen_fd = -1;
        return false;
    }

    fcntl(server->listen_fd, F_SETFL, O_NONBLOCK);

    log_message("IPC server listening on %s", path);
    return true;
}

void ipc_server_stop(IPCServer *server) {
    if (server->listen_fd >= 0) {
        close(server->listen_fd);
        server->listen_fd = -1;
    }
    unlink(server->socket_path);
}

bool ipc_server_handle(IPCServer *server, Config *config) {
    struct sockaddr_un client_addr;
    socklen_t client_len = sizeof(client_addr);
    
    int client_fd = accept(server->listen_fd, (struct sockaddr *)&client_addr, &client_len);
    if (client_fd < 0) {
        return false;
    }
    
    char buf[1024] = {0};
    ssize_t n = read(client_fd, buf, sizeof(buf) - 1);
    if (n <= 0) {
        close(client_fd);
        return false;
    }
    
    buf[n] = '\0';
    
    char response[2048] = {0};
    
    if (strncmp(buf, "status", 6) == 0) {
        snprintf(response, sizeof(response), "{\"bindings\":[");
        for (int i = 0; i < config->count; i++) {
            snprintf(response + strlen(response), 
                     sizeof(response) - strlen(response),
                     "{\"key\":\"%c\",\"bundle\":\"%s\"}%s",
                     config->bindings[i].key,
                     config->bindings[i].bundle_id,
                     i < config->count - 1 ? "," : "");
        }
        strcat(response, "]}\n");
    } else if (strncmp(buf, "reload", 6) == 0) {
        config_load(get_config_path(), config);
        snprintf(response, sizeof(response), "{\"status\":\"reloaded\"}\n");
    } else {
        snprintf(response, sizeof(response), "{\"error\":\"unknown command\"}\n");
    }
    
    write(client_fd, response, strlen(response));
    close(client_fd);
    return true;
}

bool ipc_client_connect(IPCClient *client, const char *path) {
    client->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (client->fd < 0) return false;
    
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);
    
    if (connect(client->fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(client->fd);
        client->fd = -1;
        return false;
    }
    
    return true;
}

void ipc_client_close(IPCClient *client) {
    if (client->fd >= 0) {
        close(client->fd);
        client->fd = -1;
    }
}

bool ipc_client_send(IPCClient *client, const char *msg) {
    if (client->fd < 0) return false;
    return write(client->fd, msg, strlen(msg)) > 0;
}

bool ipc_client_recv(IPCClient *client, char *buf, size_t buflen) {
    if (client->fd < 0) return false;
    ssize_t n = read(client->fd, buf, buflen - 1);
    if (n <= 0) return false;
    buf[n] = '\0';
    return true;
}

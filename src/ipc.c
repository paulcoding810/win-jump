#include "ipc.h"
#include "util.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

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

typedef struct {
  char *p;
  size_t left;
} Buf;

static void append(Buf *b, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

static void append(Buf *b, const char *fmt, ...) {
  if (b->left <= 1)
    return;
  va_list args;
  va_start(args, fmt);
  int n = vsnprintf(b->p, b->left, fmt, args);
  va_end(args);
  if (n <= 0)
    return;
  size_t used = (size_t)n < b->left ? (size_t)n : b->left - 1;
  b->p += used;
  b->left -= used;
}

static void append_json_string(Buf *b, const char *s) {
  append(b, "\"");
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\')
      append(b, "\\%c", c);
    else if (c == '\n')
      append(b, "\\n");
    else if (c < 0x20)
      append(b, "\\u%04x", c);
    else
      append(b, "%c", c);
  }
  append(b, "\"");
}

static void status_text(Buf *out, const IPCContext *ctx) {
  const Config *config = ctx->config;
  char mods[64];
  config_format_modifiers(config->modifiers, mods, sizeof(mods));
  append(out, "● WinJump running (pid %d)\n\n", getpid());
  append(out, "  Trigger   %s + key\n", mods);
  append(out, "  Config    %s\n", get_config_path());
  append(out, "  Log       %s%s\n\n", get_log_path(),
         config->debug ? " (debug)" : "");
  if (config->count == 0)
    append(out, "  No bindings configured.\n");
  else
    append(out, "  Bindings (%d)\n", config->count);
  for (int i = 0; i < config->count; i++)
    append(out, "    %c  →  %s\n", config->bindings[i].key,
           config->bindings[i].bundle_id);
  append(out, "    %c  →  previous app\n", config->back_key);
  if (ctx->hotkey_failures[0])
    append(out,
           "\n  Couldn't register: %s (another app may own the chord, or "
           "the key isn't on this keyboard layout)\n",
           ctx->hotkey_failures);
  if (config->warning_count > 0) {
    append(out, "\n  Config warnings (%d) — run 'winjump check' for details\n",
           config->warning_count);
    for (int i = 0; i < config->warning_count; i++)
      append(out, "    %s\n", config->warnings[i]);
  }
}

static void status_json(Buf *out, const IPCContext *ctx) {
  const Config *config = ctx->config;
  char mods[64];
  config_format_modifiers(config->modifiers, mods, sizeof(mods));
  append(out, "{\"running\":true,\"pid\":%d,\"trigger\":", getpid());
  append_json_string(out, mods);
  append(out, ",\"config\":");
  append_json_string(out, get_config_path());
  append(out, ",\"log\":");
  append_json_string(out, get_log_path());
  append(out, ",\"debug\":%s,\"back\":", config->debug ? "true" : "false");
  char back[2] = {config->back_key, '\0'};
  append_json_string(out, back);
  append(out, ",\"bindings\":[");
  for (int i = 0; i < config->count; i++) {
    char key[2] = {config->bindings[i].key, '\0'};
    append(out, "%s{\"key\":", i ? "," : "");
    append_json_string(out, key);
    append(out, ",\"app\":");
    append_json_string(out, config->bindings[i].bundle_id);
    append(out, ",\"registered\":%s}",
           strchr(ctx->hotkey_failures, config->bindings[i].key) ? "false"
                                                                 : "true");
  }
  append(out, "],\"warnings\":[");
  for (int i = 0; i < config->warning_count; i++) {
    append(out, "%s", i ? "," : "");
    append_json_string(out, config->warnings[i]);
  }
  append(out, "]}\n");
}

bool ipc_server_handle(IPCServer *server, const IPCContext *ctx) {
  Config *config = ctx->config;
  struct sockaddr_un client_addr;
  socklen_t client_len = sizeof(client_addr);

  int client_fd =
      accept(server->listen_fd, (struct sockaddr *)&client_addr, &client_len);
  if (client_fd < 0) {
    return false;
  }

  fcntl(client_fd, F_SETFL, 0);
  struct timeval timeout = {.tv_sec = 1, .tv_usec = 0};
  setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

  uid_t peer_uid;
  gid_t peer_gid;
  if (getpeereid(client_fd, &peer_uid, &peer_gid) != 0) {
    log_message("Failed to get IPC peer credentials: %s", strerror(errno));
    close(client_fd);
    return false;
  }
  if (peer_uid != getuid()) {
    log_message("Unauthorized IPC connection from uid %d (expected %d)",
                peer_uid, getuid());
    close(client_fd);
    return false;
  }

  char buf[1024] = {0};
  ssize_t n = read(client_fd, buf, sizeof(buf) - 1);
  if (n <= 0) {
    close(client_fd);
    return false;
  }

  buf[n] = '\0';

  char response[16384] = {0};
  Buf out = {response, sizeof(response)};

  if (strncmp(buf, "status --json", 13) == 0) {
    status_json(&out, ctx);
  } else if (strncmp(buf, "status", 6) == 0) {
    status_text(&out, ctx);
  } else if (strncmp(buf, "reload", 6) == 0) {
    ctx->reload();
    append(&out, "Config reloaded: %d bindings, %d warnings.\n", config->count,
           config->warning_count);
    for (int i = 0; i < config->warning_count; i++)
      append(&out, "  %s\n", config->warnings[i]);
    if (ctx->hotkey_failures[0])
      append(&out, "  Couldn't register: %s\n", ctx->hotkey_failures);
  } else {
    append(&out, "Unknown command.\n");
  }

  write(client_fd, response, strlen(response));
  close(client_fd);
  return true;
}

bool ipc_client_connect(IPCClient *client, const char *path) {
  client->fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (client->fd < 0)
    return false;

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
  if (client->fd < 0)
    return false;
  return write(client->fd, msg, strlen(msg)) > 0;
}

bool ipc_client_recv(IPCClient *client, char *buf, size_t buflen) {
  if (client->fd < 0)
    return false;
  size_t total = 0;
  ssize_t n;
  while (total < buflen - 1 &&
         (n = read(client->fd, buf + total, buflen - 1 - total)) > 0)
    total += (size_t)n;
  buf[total] = '\0';
  return total > 0;
}

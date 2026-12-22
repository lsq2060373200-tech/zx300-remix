/* Minimal client for the in-process PlayerService bridge. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

int main(int argc, char **argv) {
    char cmd[1024];
    size_t used = 0;
    for (int i = 1; i < argc; i++) {
        size_t n = strlen(argv[i]);
        if (used + n + 2 >= sizeof cmd) return 2;
        if (i > 1) cmd[used++] = ' ';
        memcpy(cmd + used, argv[i], n);
        used += n;
    }
    cmd[used] = '\0';
    if (!used) return 2;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return 3;
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strncpy(a.sun_path, "/tmp/zx300-walkman-player.sock", sizeof(a.sun_path) - 1);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) { perror("connect"); return 4; }
    char line[1100];
    int n = snprintf(line, sizeof line, "%s\n", cmd);
    if (n <= 0 || send(fd, line, (size_t)n, 0) != n) return 5;
    char reply[2048];
    ssize_t got = 0, r;
    while (got < (ssize_t)sizeof reply - 1 &&
           (r = recv(fd, reply + got, sizeof reply - 1 - (size_t)got, 0)) > 0)
        got += r;
    reply[got] = 0;
    fputs(reply, stdout);
    close(fd);
    return got > 0 ? 0 : 6;
}

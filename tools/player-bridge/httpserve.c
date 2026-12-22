/* Minimal loopback HTTP file server for PlayerService URI tests. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *ctype(const char *path) {
    const char *d = strrchr(path, '.');
    if (!d) return "application/octet-stream";
    if (!strcmp(d, ".flac")) return "audio/flac";
    if (!strcmp(d, ".wav")) return "audio/wav";
    if (!strcmp(d, ".m4a")) return "audio/mp4";
    return "audio/mpeg";
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    int port = atoi(argv[1]);
    const char *file = argv[2];
    int one = 1;
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) return 2;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(lfd, (struct sockaddr *)&a, sizeof a) || listen(lfd, 8)) {
        perror("bind/listen"); return 2;
    }
    fprintf(stderr, "httpserve listening %d file=%s\n", port, file);
    fflush(stderr);
    for (;;) {
        int c = accept(lfd, NULL, NULL);
        if (c < 0) { if (errno == EINTR) continue; break; }
        char req[4096]; size_t used = 0;
        while (used + 1 < sizeof req) {
            ssize_t n = recv(c, req + used, sizeof req - 1 - used, 0);
            if (n <= 0) break;
            used += (size_t)n; req[used] = 0;
            if (strstr(req, "\r\n\r\n")) break;
        }
        if (!used) { close(c); continue; }
        char first[512] = {0};
        sscanf(req, "%511[^\r\n]", first);
        fprintf(stderr, "REQ %s\n", first);
        fflush(stderr);
        int is_head = !strncmp(first, "HEAD ", 5);
        long start = 0, end = -1;
        const char *rp = strstr(req, "\r\nRange: bytes=");
        if (!rp) rp = strstr(req, "range: bytes=");
        if (rp) {
            rp = strstr(rp, "bytes=") + 6;
            char *dash = strchr(rp, '-');
            if (dash) {
                start = atol(rp);
                if (dash[1] >= '0' && dash[1] <= '9') end = atol(dash + 1);
            }
        }
        int fd = open(file, O_RDONLY);
        struct stat st;
        if (fd < 0 || fstat(fd, &st)) {
            const char *b = "HTTP/1.0 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send(c, b, strlen(b), MSG_NOSIGNAL);
            if (fd >= 0) close(fd);
            close(c); continue;
        }
        long size = (long)st.st_size;
        if (end < 0 || end >= size) end = size - 1;
        int partial = (start > 0 || end != size - 1);
        char hdr[512];
        int hn;
        if (partial)
            hn = snprintf(hdr, sizeof hdr,
                          "HTTP/1.0 206 Partial Content\r\nContent-Type: %s\r\nContent-Length: %ld\r\n"
                          "Content-Range: bytes %ld-%ld/%ld\r\nAccept-Ranges: bytes\r\nConnection: close\r\n\r\n",
                          ctype(file), end - start + 1, start, end, size);
        else
            hn = snprintf(hdr, sizeof hdr,
                          "HTTP/1.0 200 OK\r\nContent-Type: %s\r\nContent-Length: %ld\r\n"
                          "Accept-Ranges: bytes\r\nConnection: close\r\n\r\n",
                          ctype(file), size);
        send(c, hdr, (size_t)hn, MSG_NOSIGNAL);
        if (!is_head) {
            lseek(fd, start, SEEK_SET);
            char buf[65536];
            long left = end - start + 1;
            while (left > 0) {
                size_t want = left > (long)sizeof buf ? sizeof buf : (size_t)left;
                ssize_t n = read(fd, buf, want);
                if (n <= 0) break;
                if (send(c, buf, (size_t)n, MSG_NOSIGNAL) != n) break;
                left -= n;
            }
        }
        close(fd);
        close(c);
    }
    return 0;
}

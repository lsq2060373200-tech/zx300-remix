/* SPDX-License-Identifier: MIT. Per-connection tuning for the ZX300 PAN. */
#ifndef ZX300_PAN_DOWNLOAD_SOCKET_H
#define ZX300_PAN_DOWNLOAD_SOCKET_H
#include <curl/curl.h>
#ifndef _WIN32
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif

#ifdef TCP_MAXSEG
static int pan_flac_sockopt(void *unused,curl_socket_t fd,curlsocktype purpose) {
    (void)unused;
    if (purpose==CURLSOCKTYPE_IPCXN) {
        /* Advertise the tested receive MSS before the SYN. This is a hint:
         * a kernel rejecting it must not interrupt the download or retry. */
        const int mss=960;
        (void)setsockopt(fd,IPPROTO_TCP,TCP_MAXSEG,&mss,sizeof(mss));
    }
    return CURL_SOCKOPT_OK;
}
#endif

static inline void pan_download_socket(CURL *c,int flac_audio) {
    if (curl_easy_setopt(c,CURLOPT_INTERFACE,"wlan0")!=CURLE_OK) return;
#ifdef TCP_MAXSEG
    if (flac_audio) (void)curl_easy_setopt(c,CURLOPT_SOCKOPTFUNCTION,pan_flac_sockopt);
#else
    (void)flac_audio;
#endif
}
#endif

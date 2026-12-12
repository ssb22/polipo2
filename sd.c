/*
Copyright (c) 2011 YouView TV Ltd. <william.manley@youview.com>

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
*/

/* Based on the socket-activation patch in jech/polipo pull request 54
   (William Manley, YouView TV Ltd.), reworked for polipo2. */

#include "polipo2.h"

#ifdef WIN32

/* systemd-style socket passing is a Unix convention; there is nothing to
   receive on Windows. */
int
get_sd_socket(void)
{
    return -1;
}

#else

/* systemd's socket-activation protocol: LISTEN_PID names the process the
   descriptors were meant for, LISTEN_FDS counts them, and the first one is
   always descriptor 3.  polipo listens on exactly one socket, so only
   descriptor 3 is of interest.  Any mismatch means the descriptors were not
   meant for us, and the protocol says to ignore them and carry on as if
   nothing had been passed. */

int
get_sd_socket(void)
{
    const char *env;
    struct stat buf;
    socklen_t len;
    int fd = 3, type, flags;

    env = getenv("LISTEN_FDS");
    if(env == NULL)
        return -1;
    if(strcmp(env, "1") != 0) {
        do_log(L_WARN, "Socket activation: LISTEN_FDS is \"%s\", not \"1\"; "
               "ignoring the passed descriptors.\n", env);
        return -1;
    }

    env = getenv("LISTEN_PID");
    if(env == NULL || (long)strtol(env, NULL, 10) != (long)getpid()) {
        /* Not ours.  This also happens when daemonise is on, because
           do_daemonise runs before the listener is created and changes the
           pid: run polipo in the foreground under a supervisor. */
        do_log(L_WARN, "Socket activation: LISTEN_PID (%s) does not match "
               "this process (%ld); ignoring the passed descriptors.\n",
               env ? env : "(unset)", (long)getpid());
        return -1;
    }

    if(fstat(fd, &buf) < 0) {
        do_log_error(L_WARN, errno, "Socket activation: descriptor 3");
        return -1;
    }
    if(!S_ISSOCK(buf.st_mode)) {
        do_log(L_WARN, "Socket activation: descriptor 3 is not a socket; "
               "ignoring it.\n");
        return -1;
    }
    len = sizeof(type);
    if(getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) < 0) {
        do_log_error(L_WARN, errno, "Socket activation: getsockopt(SO_TYPE)");
        return -1;
    }
    if(type != SOCK_STREAM) {
        do_log(L_WARN, "Socket activation: descriptor 3 is not a stream "
               "socket; ignoring it.\n");
        return -1;
    }
    len = sizeof(type);
    if(getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &type, &len) < 0) {
        do_log_error(L_WARN, errno, "Socket activation: getsockopt(SO_ACCEPTCONN)");
        return -1;
    }
    if(!type) {
        do_log(L_WARN, "Socket activation: descriptor 3 is not listening; "
               "ignoring it.\n");
        return -1;
    }

    flags = fcntl(fd, F_GETFL, 0);
    if(flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        do_log_error(L_WARN, errno, "Socket activation: could not set "
                     "descriptor 3 non-blocking");
        return -1;
    }
    flags = fcntl(fd, F_GETFD, 0);
    if(flags >= 0)
        fcntl(fd, F_SETFD, flags | FD_CLOEXEC);

    /* The supervisor owns the environment; do not pass these on. */
    unsetenv("LISTEN_FDS");
    unsetenv("LISTEN_PID");
    return fd;
}

#endif

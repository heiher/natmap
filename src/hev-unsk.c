/*
 ============================================================================
 Name        : hev-unsk.c
 Author      : hev <git@hev.cc>
 Copyright   : Copyright (c) 2022 - 2025 xyz
 Description : UDP NAT session keeper
 ============================================================================
 */

#include <stdio.h>

#include <hev-task.h>
#include <hev-task-io.h>
#include <hev-task-io-socket.h>

#include "hev-conf.h"
#include "hev-misc.h"
#include "hev-sock.h"
#include "hev-stun.h"
#include "hev-ufwd.h"
#include "hev-xnsk.h"

#include "hev-unsk.h"

static struct sockaddr_storage saddr;
static struct sockaddr_storage daddr;
static HevTask *task;
static int port_next;
static int timeout;
static unsigned int cycle;

static void
stun_handler (void)
{
    const char *ufwd = hev_conf_taddr ();

    if (ufwd) {
        hev_ufwd_run ((struct sockaddr *)&saddr);
    }
}

static void
unsk_keep_alive (void)
{
    int n = 0;

    do {
        socklen_t addrlen;
        ssize_t res;
        int fd = -1;

        if (hev_task_sleep (timeout) > 0) {
            break;
        }

        fd = hev_ufwd_fd ();
        if ((fd < 0) || (++n >= cycle)) {
            hev_stun_run ((struct sockaddr *)&saddr, stun_handler);
            n = 0;
            continue;
        }

        switch (daddr.ss_family) {
        case AF_INET:
            addrlen = sizeof (struct sockaddr_in);
            break;
        case AF_INET6:
        default:
            addrlen = sizeof (struct sockaddr_in6);
            break;
        }

        res = hev_task_io_socket_sendto (
            fd, "k", 1, 0, (struct sockaddr *)&daddr, addrlen, NULL, NULL);
        if (res < 0) {
            LOG (E);
            break;
        }
    } while (timeout);
}

static void
unsk_run (void)
{
    const char *ufwd;
    const char *addr;
    const char *port;
    const char *stun;
    const char *sport;
    const char *iface;
    unsigned int mark;
    int type;
    int fd;

    type = hev_conf_type ();
    ufwd = hev_conf_taddr ();
    addr = hev_conf_baddr ();
    port = hev_conf_bport (port_next);
    stun = hev_conf_stun ();
    sport = hev_conf_sport ();
    iface = hev_conf_iface ();
    mark = hev_conf_mark ();
    timeout = hev_conf_keep ();
    cycle = hev_conf_ucount ();

    fd = hev_sock_client_base (type, SOCK_DGRAM, addr, port, stun, sport, iface,
                               mark, &saddr, &daddr);
    port_next = (fd < 0);
    if (fd < 0) {
        LOGV (E, "%s", "Start UDP keep-alive service failed.");
        return;
    }
    hev_task_del_fd (hev_task_self (), fd);
    hev_task_io_close (fd);

    hev_stun_run ((struct sockaddr *)&saddr, stun_handler);

    unsk_keep_alive ();

    if (ufwd) {
        hev_ufwd_kill ();
    }
}

static void
task_entry (void *data)
{
    for (;;) {
        unsk_run ();
        hev_task_sleep (5000);
    }
}

static void
unsk_kill (void)
{
    timeout = 0;
    if (task) {
        hev_task_wakeup (task);
    }
}

void
hev_unsk_run (void)
{
    hev_xnsk_init (unsk_kill);

    task = hev_task_new (-1);
    hev_task_run (task, task_entry, NULL);
}

/*
 ============================================================================
 Name        : hev-xnsk.c
 Author      : hev <git@hev.cc>
 Copyright   : Copyright (c) 2022 - 2026 hev
 Description : NAT session keeper
 ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <hev-sys.h>

#include <hev-task.h>
#include <hev-task-dns.h>

#include "hev-conf.h"
#include "hev-misc.h"
#include "hev-tfwd.h"
#include "hev-tnsk.h"
#include "hev-ufwd.h"
#include "hev-unsk.h"

#include "hev-xnsk.h"

static void (*killer) (void);
static int pfwd_failed;

static void
pfwd_kill (void)
{
    pfwd_failed = 1;
}

static int
pfwd_addr (struct sockaddr_storage *saddr, int next)
{
    const char *port = hev_conf_bport (next);
    struct addrinfo hints = { 0 };
    struct addrinfo *ai = NULL;
    int res;

    hints.ai_family = hev_conf_type ();
    hints.ai_socktype = hev_conf_mode ();

    res = hev_task_dns_getaddrinfo (hev_conf_baddr (), port, &hints, &ai);
    if (res || !ai) {
        LOG (E);
        return -1;
    }

    memcpy (saddr, ai->ai_addr, ai->ai_addrlen);
    freeaddrinfo (ai);

    hev_conf_mport (strtoul (port, NULL, 10));

    return 0;
}

static void
pfwd_task_entry (void *data)
{
    static struct sockaddr_storage saddr;
    int res;

    res = pfwd_addr (&saddr, 0);

    for (;;) {
        if (res < 0 || pfwd_failed) {
            pfwd_failed = 0;
            res = pfwd_addr (&saddr, 1);
        }

        if (res == 0) {
            if (hev_conf_mode () == SOCK_STREAM) {
                hev_tfwd_run ((struct sockaddr *)&saddr);
            } else {
                hev_ufwd_run ((struct sockaddr *)&saddr);
            }
        }

        hev_task_sleep (5000);
    }
}

void
hev_xnsk_init (void *kill)
{
    killer = kill;
}

void
hev_xnsk_run (void)
{
    int mode = hev_conf_mode ();

    if (!hev_conf_stun ()[0]) {
        hev_xnsk_init (pfwd_kill);
        hev_task_run (hev_task_new (-1), pfwd_task_entry, NULL);
        return;
    }

    switch (mode) {
    case SOCK_STREAM:
        hev_tnsk_run ();
        break;
    case SOCK_DGRAM:
        hev_unsk_run ();
        break;
    default:
        LOG (E);
    }
}

void
hev_xnsk_kill (void)
{
    killer ();
}

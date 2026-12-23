/*
 ============================================================================
 Name        : hev-ufwd.c
 Author      : hev <git@hev.cc>
 Copyright   : Copyright (c) 2022 - 2026 hev
 Description : UDP forwarder
 ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <hev-task.h>
#include <hev-task-io.h>
#include <hev-task-io-socket.h>
#include <hev-memory-allocator.h>
#include <hev-rbtree.h>

#include "hev-conf.h"
#include "hev-misc.h"
#include "hev-sock.h"
#include "hev-xnsk.h"

#include "hev-ufwd.h"

#define BUFSIZE 2048

typedef struct _Session Session;

struct _Session
{
    HevRBTreeNode node;
    HevTask *task;
    struct sockaddr_in6 addr;
    socklen_t alen;
    int active;
    int fd;
};

static HevRBTree sessions;
static HevTask *task;
static int sfd = -1;
static int quit;

static int
yielder (HevTaskYieldType type, void *data)
{
    hev_task_yield (type);

    return quit;
}

static Session *
session_find (struct sockaddr *saddr, socklen_t len)
{
    HevRBTreeNode *node = sessions.root;

    while (node) {
        Session *this;
        int res;

        this = container_of (node, Session, node);
        res = memcmp (&this->addr, saddr, len);

        if (res < 0)
            node = node->left;
        else if (res > 0)
            node = node->right;
        else
            return this;
    }

    return NULL;
}

static void
session_add (Session *s)
{
    HevRBTreeNode **new = &sessions.root, *parent = NULL;

    while (*new) {
        Session *this;
        int res;

        this = container_of (*new, Session, node);
        res = memcmp (&this->addr, &s->addr, s->alen);

        parent = *new;
        if (res < 0)
            new = &((*new)->left);
        else if (res > 0)
            new = &((*new)->right);
    }

    hev_rbtree_node_link (&s->node, parent, new);
    hev_rbtree_insert_color (&sessions, &s->node);
}

static void
session_del (Session *s)
{
    hev_rbtree_erase (&sessions, &s->node);
}

static Session *
session_new (struct sockaddr *saddr, socklen_t len)
{
    const char *addr;
    const char *port;
    const char *iface;
    Session *s;
    int mode;
    int fd;

    mode = hev_conf_mode ();
    addr = hev_conf_taddr ();
    port = hev_conf_tport ();
    iface = hev_conf_oface ();

    if (strtoul (port, NULL, 10) == 0)
        port = hev_conf_mport (-1);

    fd = hev_sock_client_pfwd (mode, addr, port, iface);
    if (fd < 0) {
        LOG (E);
        return NULL;
    }

    s = hev_malloc0 (sizeof (Session));
    if (!s) {
        LOG (E);
        hev_task_del_fd (hev_task_self (), fd);
        hev_task_io_close (fd);
        return NULL;
    }

    s->fd = fd;
    s->alen = len;
    s->task = hev_task_new (-1);
    memcpy (&s->addr, saddr, len);

    return s;
}

static void
session_free (Session *s)
{
    hev_task_io_close (s->fd);
    hev_free (s);
}

static void
client_task_entry (void *data)
{
    HevTask *task = hev_task_self ();
    struct sockaddr *pa;
    char buf[BUFSIZE];
    Session *s = data;
    int timeout;

    pa = (struct sockaddr *)&s->addr;
    hev_task_add_fd (task, s->fd, POLLIN);
    timeout = hev_conf_tmsec ();

    for (;;) {
        int len;

        s->active = 0;
        len = hev_task_io_socket_recvfrom (s->fd, buf, BUFSIZE, 0, NULL, NULL,
                                           io_yielder, &timeout);
        if (len <= 0) {
            if ((len == -2) && s->active) {
                continue;
            }
            break;
        }

        len = hev_task_io_socket_sendto (sfd, buf, len, 0, pa, s->alen, NULL,
                                         NULL);
        if (len <= 0) {
            break;
        }
    }

    hev_task_del_fd (task, s->fd);
    session_del (s);
    session_free (s);
}

static void
server_task_entry (void *data)
{
    const char *iface;
    int mode;
    int mark;

    mode = hev_conf_mode ();
    mark = hev_conf_mark ();
    iface = hev_conf_iface ();

    sfd = hev_sock_server_pfwd (data, mode, iface, mark);
    if (sfd < 0) {
        LOGV (E, "%s", "Start UDP forward service failed.");
        hev_xnsk_kill ();
        task = NULL;
        return;
    }

    quit = 0;
    for (;;) {
        struct sockaddr_storage addr = { 0 };
        socklen_t alen = sizeof (addr);
        struct sockaddr *pa;
        char buf[BUFSIZE];
        Session *s;
        int len;

        pa = (struct sockaddr *)&addr;
        len = hev_task_io_socket_recvfrom (sfd, buf, BUFSIZE, 0, pa, &alen,
                                           yielder, NULL);
        if (len < 0) {
            break;
        }

        s = session_find (pa, alen);
        if (!s) {
            s = session_new (pa, alen);
            if (!s) {
                LOG (E);
                continue;
            }
            session_add (s);
            hev_task_del_fd (task, s->fd);
            hev_task_run (s->task, client_task_entry, s);
        }

        hev_task_io_socket_send (s->fd, buf, len, 0, NULL, NULL);
        s->active = 1;
    }

    hev_task_del_fd (hev_task_self (), sfd);
    hev_task_io_close (sfd);
    task = NULL;
    sfd = -1;
}

void
hev_ufwd_run (struct sockaddr *saddr)
{
    if (task) {
        return;
    }

    task = hev_task_new (-1);
    hev_task_run (task, server_task_entry, saddr);
}

void
hev_ufwd_kill (void)
{
    quit = -1;
    if (task) {
        hev_task_wakeup (task);
    }
}

int
hev_ufwd_fd (void)
{
    return sfd;
}

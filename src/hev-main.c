/*
 ============================================================================
 Name        : hev-main.c
 Author      : hev <git@hev.cc>
 Copyright   : Copyright (c) 2022 - 2026 hev
 Description : Main
 ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <hev-sys.h>

#ifndef _WIN32
#include <signal.h>
#include <sys/time.h>
#include <sys/resource.h>
#endif

#include <hev-task-system.h>

#include "hev-conf.h"
#include "hev-misc.h"
#include "hev-xnsk.h"

#include "hev-main.h"

int
main (int argc, char *argv[])
{
#ifndef _WIN32
    struct rlimit limit = {
        .rlim_cur = 65536,
        .rlim_max = 65536,
    };
    struct timeval tv;
#endif
    int res;

    res = hev_conf_init (argc, argv);
    if (res < 0) {
        fprintf (stderr, "%s", hev_conf_help ());
#ifdef COMMIT_ID
        fprintf (stderr, "\nVersion: %s\n", COMMIT_ID);
#endif
        return -1;
    }

    res = hev_conf_daemon ();
    if (res) {
        hev_run_daemon ();
    }

#ifndef _WIN32
    gettimeofday (&tv, 0);
    srand (tv.tv_sec ^ tv.tv_usec);

    signal (SIGPIPE, SIG_IGN);
    setrlimit (RLIMIT_NOFILE, &limit);
#else
    srand (time (NULL) ^ clock ());
#endif

    res = hev_task_system_init ();
    if (res < 0) {
        LOG (E);
        return -2;
    }

    hev_xnsk_run ();
    hev_task_system_run ();

    hev_task_system_fini ();

    return 0;
}

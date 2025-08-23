/* Copyright (c) 2010 Sophos Group.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include <errno.h>
#include <string.h>
#include <stdlib.h>

#include "kit-alloc.h"
#include "kit-mock.h"
#include "sxe.h"
#include "sxe-log.h"
#include "sxe-socket.h"
#include "sxe-test-ev.h"
#include "sxe-test-leak.h"
#include "sxe-util.h"
#include "tap.h"

#define TEST_WAIT          2
#define TEST_COPIES        16

#define ALPHABET           "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789~`!@#$%^&*()-_=+[]{}\\|;:'\",<.>/?12345"                                                          // 100
#define ALPHABET_SOUP      ALPHABET      ALPHABET      ALPHABET      ALPHABET      ALPHABET      ALPHABET      ALPHABET      ALPHABET      ALPHABET      ALPHABET                           // 1,000
#define SOUP_KITCHEN       ALPHABET_SOUP ALPHABET_SOUP ALPHABET_SOUP ALPHABET_SOUP ALPHABET_SOUP ALPHABET_SOUP ALPHABET_SOUP ALPHABET_SOUP ALPHABET_SOUP ALPHABET_SOUP                      // 10,000
#define LARGE_BUFFER       SOUP_KITCHEN SOUP_KITCHEN SOUP_KITCHEN SOUP_KITCHEN SOUP_KITCHEN SOUP_KITCHEN                                                                                    // 60,000 (< 65535 limit in cl.exe)

static void
test_event_connect(SXE * this)
{
    tap_ev_queue q = SXE_USER_DATA(this);
    SXEE6I("test_event_connect()");
    tap_ev_queue_push(q, __func__, 1, "this", this);
    SXER6I("return");
}

static void
test_event_read(SXE * this, int length)
{
    tap_ev_queue q = SXE_USER_DATA(this);
    SXE_UNUSED_PARAMETER(length);
    SXEE6I("test_event_read(length=%d)", length);
    tap_ev_queue_push(q, __func__, 3, "this", this, "buf", test_leak(tap_dup(SXE_BUF(this), SXE_BUF_USED(this))), "used", SXE_BUF_USED(this));
    sxe_buf_clear(this);
    SXER6I("return");
}

static void
test_event_close(SXE * this)
{
    tap_ev_queue q = SXE_USER_DATA(this);
    SXEE6I("test_event_close()");
    tap_ev_queue_push(q, __func__, 1, "this", this);
    SXER6I("return");
}

static void
test_event_sent(SXE * this, SXE_RETURN sxe_return)
{
    tap_ev_queue q = SXE_USER_DATA(this);
    SXEE6I("test_event_sent(sxe_return=%s/%u)", sxe_return_to_string(sxe_return), sxe_return);
    tap_ev_queue_push(q, __func__, 2, "this", this, "sxe_return", sxe_return);
    SXER6I("return");
}

int
main(void)
{
    SXE             * client;
    SXE             * listener;
    SXE             * server;
    SXE_RETURN        result;
    SXE_BUFFER        buffers[1024];
    SXE_LIST          buffer_list;
    tap_ev_queue      q_client;
    tap_ev_queue      q_server;
    tap_ev            ev, sev;
    char              readbuf[1024];

    putenv((char *)(intptr_t)"SXE_LOG_LEVEL_LIBSXE_LIB_SXE_LIST=5");
    putenv((char *)(intptr_t)"SXE_LOG_LEVEL_LIBSXE_LIB_SXE_POOL=5");
    putenv((char *)(intptr_t)"SXE_LOG_LEVEL_LIBSXE_LIB_SXE=5");  // Increase this if you're debugging this particular test

    plan_tests(8);
    uint64_t start_allocations = kit_memory_allocations();
    KIT_ALLOC_SET_LOG(1);

    sxe_register(3, 0);

    q_client = tap_ev_queue_new();
    q_server = tap_ev_queue_new();

    sxe_init();

    listener = sxe_new_tcp(NULL, "INADDR_ANY", 0, test_event_connect, test_event_read, test_event_close);
    client   = sxe_new_tcp(NULL, "INADDR_ANY", 0, test_event_connect, test_event_read, test_event_close);

    SXE_USER_DATA(listener) = q_server;
    SXE_USER_DATA(client)   = q_client;

    sxe_listen(listener);
    sxe_connect(client, "127.0.0.1", SXE_LOCAL_PORT(listener));

    is_eq(test_tap_ev_queue_identifier_wait(q_client, TEST_WAIT, &ev), "test_event_connect", "Client connected");
    tap_ev_free(ev);
    is_eq(test_tap_ev_queue_identifier_wait(q_server, TEST_WAIT, &sev), "test_event_connect", "Server connected");
    server = SXE_CAST_NOCONST(SXE *, tap_ev_arg(sev, "this"));
    sxe_buffer_construct_const(&buffers[0], "Hello",    SXE_LITERAL_LENGTH("Hello"   ));
    sxe_buffer_construct_const(&buffers[1], ", world!", SXE_LITERAL_LENGTH(", world!"));

    sxe_buffer_list_construct(&buffer_list);
    sxe_list_push(&buffer_list, &buffers[0]);
    sxe_list_push(&buffer_list, &buffers[1]);

    if ((result = sxe_send_buffers(client, &buffer_list, test_event_sent)) == SXE_RETURN_IN_PROGRESS) {
        is_eq(test_tap_ev_queue_identifier_wait(q_client, TEST_WAIT, &ev), "test_event_sent", "Client send completed");
    }
    else {
        is(result, SXE_RETURN_OK, "sxe_send_buffers sent all data at once");
    }

    memset(readbuf, 0, sizeof readbuf);
    test_ev_queue_wait_read(q_server, TEST_WAIT, &ev, server, "test_event_read", readbuf, 5 + 8, "server");
    is_eq(readbuf, "Hello, world!", "Server got correct contents");

    /* Now send the current binary file TEST_COPIES times. That ought to require
     * multiple attempts! */
    {
        const char sendbuf[] = LARGE_BUFFER;
        char     * tempbuf;
        int        i;

        tempbuf = kit_calloc(TEST_COPIES, sizeof sendbuf);
        SXEA1(tempbuf != NULL, "failed to allocate %u bytes", SXE_CAST(unsigned, TEST_COPIES * sizeof(sendbuf)));
        sxe_buffer_list_construct(&buffer_list);

        for (i = 0; i < TEST_COPIES; i++) {
            sxe_buffer_construct_const(&buffers[i], sendbuf, sizeof(sendbuf));
            sxe_list_push(&buffer_list, &buffers[i]);
        }

        result = sxe_send_buffers(client, &buffer_list, test_event_sent);
        test_ev_queue_wait_read(q_server, TEST_WAIT, &ev, server, "test_event_read", tempbuf, TEST_COPIES * sizeof sendbuf, "server");

        if (result == SXE_RETURN_IN_PROGRESS) {
            is_eq(test_tap_ev_queue_identifier_wait(q_client, TEST_WAIT, &ev), "test_event_sent", "Client send completed");
        }
        else {
            is(result, SXE_RETURN_OK, "sxe_send_buffers sent all data at once");
        }

        kit_free(tempbuf);
    }

    tap_ev_free(sev);
    sxe_close(listener);
    sxe_close(client);
    free(q_client);    // CONVENTION EXCLUSION: OK in a test program
    free(q_server);    // CONVENTION EXCLUSION: OK in a test program
    test_plug();

    sxe_fini();
    is(kit_memory_allocations(), start_allocations, "No memory was leaked");
    return exit_status();
}

/* vim: set expandtab list: */

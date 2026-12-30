#!/usr/bin/env python3
"""del_timer_sync() must also stop a timer whose running callback re-arms itself.

Compiles the real timer functions against a mock thread_call whose cancel_wait lets the
in-flight callback finish first, which is the losing side of the race.
"""
import pathlib
import re
import subprocess
import tempfile

src = (pathlib.Path(__file__).parent.parent / 'src/compat/rtw88_compat.c').read_text()
body = re.search(r'static void timer_call_fn.*?\nint del_timer_sync.*?\n}\n', src, re.S).group(0)

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
typedef void *thread_call_param_t;
typedef struct tc { void (*fn)(void *, void *); void *p; int pending, freed; } *thread_call_t;
struct timer_list { void (*function)(struct timer_list *); unsigned long expires; int active; thread_call_t call; };
#define jiffies 0UL
#define kMillisecondScale 1
static struct tc the_call; static int in_flight;
static thread_call_t thread_call_allocate(void (*f)(void *, void *), void *p) { the_call = (struct tc){f, p}; return &the_call; }
static void clock_interval_to_deadline(uint32_t a, int b, uint64_t *d) { *d = a * b; }
static void thread_call_enter_delayed(thread_call_t c, uint64_t d) { (void)d; c->pending = 1; }
static void thread_call_cancel(thread_call_t c) { c->pending = 0; }
int mod_timer(struct timer_list *, unsigned long);
static struct timer_list t;
static void rearm(struct timer_list *x) { mod_timer(x, 2000); }
static void thread_call_cancel_wait(thread_call_t c) { c->pending = 0; if (in_flight) { in_flight = 0; rearm(&t); } }
static void thread_call_free(thread_call_t c) { assert(!c->pending && "freed while armed"); c->freed = 1; }
''' + body + r'''
int main(void) {
    timer_setup(&t, rearm, 0);
    mod_timer(&t, 2000);
    in_flight = 1;              /* callback passed its active check, about to re-arm */
    del_timer_sync(&t);
    assert(the_call.freed && !the_call.pending && !t.active && !t.call);
    return 0;
}
'''
with tempfile.TemporaryDirectory() as d:
    c = pathlib.Path(d) / 't.c'
    c.write_text(HARNESS)
    subprocess.run(['clang', '-Wno-everything', str(c), '-o', f'{d}/t'], check=True)
    subprocess.run([f'{d}/t'], check=True)
print('timer re-arm OK')

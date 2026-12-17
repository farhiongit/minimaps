// (c) L. Farhi, 2024
// Language: C (C11 or higher)
#include "timer.h"
#include "map.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <threads.h>
#include <time.h>

struct timer_elem {
  struct timespec timeout;
  void (*callback) (void *arg);
  void *arg;
};

static const void *
timer_get_key (void *pa) {
  struct timer_elem *a = pa;
  return &a->timeout;
}

static int
timer_cmp_key (const void *pa, const void *pb, const void *arg) {
  (void)arg;
  const struct timespec *a = pa;
  const struct timespec *b = pb;
  return (a->tv_sec < b->tv_sec ? -1 : (a->tv_sec > b->tv_sec ? 1 : (a->tv_nsec < b->tv_nsec ? -1 : (a->tv_nsec > b->tv_nsec ? 1 : 0))));
}

static struct // Ordered list of struct timer_elem stored in an ordered binary tree.
{
  thrd_t thread;
  mtx_t mutex;
  cnd_t condition;
  map *map;
  int stop;
} Timers = { 0 };

static void *
Timers_add (struct timespec timeout, void (*callback) (void *arg), void *arg) {
  if (!Timers.map)
    return 0;

  struct timer_elem *new = calloc (1, sizeof (*new));
  if (!new)
    return 0;
  new->timeout = timeout;
  new->callback = callback;
  new->arg = arg;

  mtx_lock (&Timers.mutex);
  if (!map_insert_data (Timers.map, new)) {
    mtx_unlock (&Timers.mutex);
    free (new);
    return 0;
  } else {
    mtx_unlock (&Timers.mutex);
    cnd_broadcast (&Timers.condition);
    return new;
  }
}

static int
timer_by_id (const void *data, void *timer, const void *context) {
  (void)context;
  return data == timer;
}

static int
Timers_rm (void *timer) {
  void *t;
  mtx_lock (&Timers.mutex);
  if (Timers.map && map_traverse (Timers.map, MAP_REMOVE_ONE, &t, timer_by_id, timer)) {
    mtx_unlock (&Timers.mutex);
    free (t);
    cnd_broadcast (&Timers.condition);
    return 1;
  }
  mtx_unlock (&Timers.mutex);
  return 0;
}

static int
Timers_loop (void *arg) {
  (void)arg;
  mtx_lock (&Timers.mutex);
  while (!Timers.stop) {
    struct timer_elem *earliest = 0;
    if (!Timers.map || !map_traverse (Timers.map, MAP_REMOVE_ONE, &earliest, 0, 0) || !earliest)
      cnd_wait (&Timers.condition, &Timers.mutex);
    else if (map_insert_data (Timers.map, earliest)) {
      void (*callback) (void *arg) = earliest->callback;
      void *arg = earliest->arg;
      struct timespec timeout = earliest->timeout;
      if (cnd_timedwait (&Timers.condition, &Timers.mutex, &timeout) == thrd_timedout) {
        Timers_rm (earliest);
        if (callback)
          callback (arg); // mtx_recursive : callbacks can set timers.
      }
    } else if (earliest->callback) // We should not be here.
      earliest->callback (earliest->arg);
  }
  mtx_unlock (&Timers.mutex);
  return 0;
}

static void
Timers_clear (void) {
  Timers.stop = 1; // Will be stopped when the thread of the caller to timer_set will end.
  cnd_broadcast (&Timers.condition);
  thrd_join (Timers.thread, 0);
  if (Timers.map) {
    map_traverse (Timers.map, MAP_REMOVE_ALL, free, 0, 0);
    map_destroy (Timers.map);
  }
  cnd_destroy (&Timers.condition);
  mtx_destroy (&Timers.mutex);
}

static once_flag TIMERS_INIT = ONCE_FLAG_INIT;
static void
Timers_init (void) // Called once.
{
  mtx_init (&Timers.mutex, mtx_plain | mtx_recursive); // mtx_recursive : allow callbacks to set timers.
  cnd_init (&Timers.condition);
  mtx_lock (&Timers.mutex);
  if ((Timers.map = map_create (timer_get_key, timer_cmp_key, 0, /* unicity = */ 0)))
    thrd_create (&Timers.thread, Timers_loop, 0); // The thread won't be destroyed and will never end. It will be stopped when the thread of the caller to timer_set will end.
  mtx_unlock (&Timers.mutex);
  // Timers are multi-threaded and should persist even when a thread exits.
  (void)Timers_clear;
  // atexit (Timers_clear); // Called when the thread of the caller to timer_set will end.
}

struct timespec
delay_to_abs_timespec (double seconds) {
  long sec = (long)(seconds);
  long nsec = (long)(seconds * 1000 * 1000 * 1000) - (sec * 1000 * 1000 * 1000);
  struct timespec t;
  timespec_get (&t, TIME_UTC); // C standard function, returns now. UTC since cnd_timedwait is UTC-based.
  t.tv_sec += sec + (t.tv_nsec + nsec) / (1000 * 1000 * 1000);
  t.tv_nsec = (t.tv_nsec + nsec) % (1000 * 1000 * 1000);
  return t;
}

void *
timer_set (struct timespec timeout, void (*callback) (void *arg), void *arg) {
  // Completion of an effective call to the call_once function synchronizes with all subsequent calls to the call_once function with the same value of flag.
  call_once (&TIMERS_INIT, Timers_init);
  cnd_broadcast (&Timers.condition);
  mtx_lock (&Timers.mutex);
  void *ret = Timers_add (timeout, callback, arg);
  mtx_unlock (&Timers.mutex);
  return ret;
}

int
timer_unset (void *timer) {
  cnd_broadcast (&Timers.condition);
  mtx_lock (&Timers.mutex);
  int ret = Timers_rm (timer);
  mtx_unlock (&Timers.mutex);
  return ret;
}

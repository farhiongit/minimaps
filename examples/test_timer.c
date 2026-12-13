#define _POSIX_C_SOURCE 199309L
#undef NDEBUG
#include "timer.h"
#include <assert.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <threads.h>
#include <time.h>
#include <unistd.h>

static double TWO = 2;
static double THREE = 3;

static void
hello (void *arg) {
  printf ("\nTimer callback: Hello (after %g seconds since creation).\n\n", *(double *)arg);
}

// _Atomic (see C language specifications ISO/IEC 9899:2011 or later):
// - Loads and stores of objects with atomic types (_Atomic) are done with memory_order_seq_cst semantics (see §§7.17.3 Order and consistency);
// - Postfix ++ on an object with atomic type is a read-modify-write operation with memory_order_seq_cst memory order semantics.
static _Atomic size_t Nb_timers_done = 0;
static _Atomic size_t Nb_timers_started = 0;

static void
timer_handler (void *arg) {
  (void)arg;
  Nb_timers_done++; // Atomic
}

static int
timer_start_all (void *) {
  static const size_t NB_TIMERS = 50'000;
  static const double MAXDELAY = 1.; // Seconds.
  for (size_t i = 0; i < NB_TIMERS; i++)
    if (timer_set (delay_to_abs_timespec (1. * MAXDELAY * rand () / RAND_MAX), timer_handler, 0))
      Nb_timers_started++;
  return 0;
}

int
main (void) {
#define logtime                                                                                     \
  do {                                                                                              \
    timespec_get (&t, TIME_UTC);                                                                    \
    printf ("%.3f s: ", difftime (t.tv_sec, t0.tv_sec) + 1.e-9 * (double)(t.tv_nsec - t0.tv_nsec)); \
  } while (0)

  setlocale (LC_ALL, "");
  struct timespec t0, t;
  timespec_get (&t0, TIME_UTC);

  logtime;
  printf ("Set timer in %g seconds from start.\n", TWO);
  void *timera = timer_set (delay_to_abs_timespec (TWO), hello, &TWO);
  if (!timera)
    fprintf (stderr, "ERROR: Could not set the timer ending in %g seconds.\n", TWO);
  logtime;
  printf ("Set timer in %g seconds from start.\n", THREE);
  void *timerb = timer_set (delay_to_abs_timespec (THREE), hello, &THREE);
  if (!timerb)
    fprintf (stderr, "ERROR: Could not set the timer ending in %g seconds.\n", THREE);
  logtime;
  printf ("Wait %g seconds from now.\n", 1.);
  sleep (1);
  logtime;
  printf ("Remove the timer ending in %g seconds from start.\n", TWO);
  if (!timer_unset (timera))
    fprintf (stderr, "ERROR: Could not remove the timer ending in %g seconds.\n", TWO);
  logtime;
  printf ("Wait %g seconds from now.\n", 3.);
  sleep (3); // Keep the program alive until the timer has timed out.
  logtime;
  printf ("Done.\n");
  assert (timers_nb () == 0);

  printf ("----------------------------------\n");

  static const size_t NB_TIMERS = 500'000;
  static const double MAXDELAY = 5.; // Seconds.

  srand ((unsigned int)time (0));
  timespec_get (&t0, TIME_UTC);
  Nb_timers_started = 0;
  Nb_timers_done = 0;
  for (size_t i = 0; i < NB_TIMERS; i++)
    if (timer_set (delay_to_abs_timespec (1. * MAXDELAY * rand () / RAND_MAX), timer_handler, 0)) {
      Nb_timers_started++;
      fprintf (stdout, "\r");
      logtime;
      fprintf (stdout, "%'zu created / %'zu.", Nb_timers_started, NB_TIMERS);
    }
  fprintf (stdout, "\n");

  timespec_get (&t0, TIME_UTC);
  static const struct timespec duration = { 0, 100'000'000 }; /* 100 ms */
  while (Nb_timers_done < Nb_timers_started) {
    fprintf (stdout, "\r");
    logtime;
    fprintf (stdout, "%'zu elapsed / %'zu created.", Nb_timers_done, Nb_timers_started);
    fflush (stdout);
    nanosleep (&duration, 0);
  }
  fprintf (stdout, "\r");
  logtime;
  fprintf (stdout, "%'zu elapsed / %'zu created.\n", Nb_timers_done, Nb_timers_started);
  assert (timers_nb () == 0);

  printf ("----------------------------------\n");

  Nb_timers_started = 0;
  Nb_timers_done = 0;
  thrd_t threads[4];
  for (size_t i = 0; i < sizeof (threads) / sizeof (*threads); i++)
    assert (thrd_create (&threads[i], timer_start_all, 0) == thrd_success);

  for (size_t i = 0; i < sizeof (threads) / sizeof (*threads); i++)
    thrd_join (threads[i], 0);

  timespec_get (&t0, TIME_UTC);
  while (Nb_timers_done < Nb_timers_started) {
    fprintf (stdout, "\r");
    logtime;
    fprintf (stdout, "%'zu elapsed / %'zu created.", Nb_timers_done, Nb_timers_started);
    fflush (stdout);
    nanosleep (&duration, 0);
  }

  assert (Nb_timers_done == Nb_timers_started);

  fprintf (stdout, "\r");
  logtime;
  fprintf (stdout, "%'zu elapsed / %'zu created.\n", Nb_timers_done, Nb_timers_started);
  assert (timers_nb () == 0);
}

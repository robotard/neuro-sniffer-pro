/* lte_sense.h — public API for lte_sense.c. New file for NSP, MIT licensed.
 * See lte_sense.c's header comment for the licensing/receive-only boundary
 * around the nomodem_scan component this calls into. */
#ifndef LTE_SENSE_H_
#define LTE_SENSE_H_

#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the periodic, receive-only LTE cell-scan task (core 0, see lte_sense.c
 * for why this runs on a 5-minute period, not Ghost Tracker's 500ms). Safe to
 * call even if nomodem_scan can't initialise (e.g. no antenna) — logs and
 * returns, doesn't block the rest of S3's init. */
void lte_sense_init(void);

/* Same contract as ghost_tracker_get_reply() on C5 (ADR-018): non-blocking
 * pull of one pending CELLSCAN:{...} line. Returns true and NUL-terminates
 * `out` if one was queued; false (no error) if nothing is pending yet. */
bool lte_sense_get_reply(char *out, size_t maxlen);

#ifdef __cplusplus
}
#endif

#endif

#pragma once
#include <stdbool.h>
#include <stdint.h>

// Owned by the display task. Input timestamps also identify cancelled requests.
typedef struct {
    int64_t accepted, retired, last_paint;
    const char *label, *painted_label;
    unsigned percent, shown;
    bool painted, detailed;
} activity_t;

static inline void activity_retire(activity_t *a, int64_t through)
{
    if (through > a->retired) a->retired = through;
    if (a->accepted <= through) *a = (activity_t){.retired = a->retired};
}

static inline void activity_watch(activity_t *a, int64_t accepted, const char *label, unsigned percent)
{
    if (accepted <= a->retired || (a->accepted && accepted != a->accepted)) return;
    if (!label && a->accepted) return; // A late input notification cannot replace a specific action.
    a->accepted = accepted;
    a->label = label ? label : "Working...";
    a->percent = percent;
}

// No animation. Update a changed label once and throttle measured progress.
static inline int64_t activity_deadline(const activity_t *a)
{
    if (!a->accepted) return 0;
    if (!a->painted) return a->accepted + 300000;
    if (!a->detailed && a->label != a->painted_label)
        return a->accepted + 1000000;
    if (!a->percent || (a->shown && a->percent/25 <= a->shown/25)) return 0;
    int64_t earliest = a->accepted + 3000000;
    return a->last_paint + 1000000 > earliest ? a->last_paint + 1000000 : earliest;
}

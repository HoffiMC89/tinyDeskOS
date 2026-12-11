// What changed in this release, shown in the "Update installed" note on the display.
// Update both lines with every version bump: one or two short bullets, plain words.
#pragma once

#include <stdio.h>
#include <string.h>

#define WHATS_NEW_FOR "0.9.11"
#define WHATS_NEW     "\xC2\xB7 Demo mode under Settings, Privacy: made-up data on every screen, for filming or showing the display"

// The note's text for the running `version`. Notes written for another version are left out.
static inline void whats_new_text(char *out, size_t len, const char *version)
{
    if (!strcmp(version, WHATS_NEW_FOR)) snprintf(out, len, "tinyDeskOS %s is running.\n%s", version, WHATS_NEW);
    else snprintf(out, len, "tinyDeskOS %s is running and has been kept.", version);
}

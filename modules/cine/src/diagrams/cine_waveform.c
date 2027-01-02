/* Around the camera's own waveform (cine_waveform.h): may the diagram be over the picture now, and if not, why; what Canon says about the picture.
 * Reads only words of Canon's. The unit itself: cine_waveform_driver.c. */
#include "cine_waveform_inside.h"

/* The sentence for the user that says why there is no diagram. The menu shows it, and the log has it too.
 * why: a number of enum cine_why. Returns "" when nothing is in the way, and for a number that is not known. */
const char *cine_reason_text(uint32_t why)
{
    static const char *const texts[CINE_WHYS] = {
        [CINE_FINE]           = "",
        [CINE_NOT_WANTED]     = "It is off.",
        [CINE_NEXT_LIVE_VIEW] = "Starts when you close the menu.",
        [CINE_PHOTO]          = "Movie mode only.",
        [CINE_RAW]            = "Not with RAW video. It comes back when that is off.",
        [CINE_OPEN_GATE]      = "Not with open gate.",
        [CINE_DCI]            = "Not with 4K DCI.",
        [CINE_OTHER_RATE]     = "Only from 23.98p to 59.94p.",
        [CINE_CABLE]          = "Not while an HDMI cable is in use.",
        [CINE_HOT]            = "Canon warns of heat: starts again when it is over.",
        [CINE_CANON_ERROR]    = "Canon shows an error.",
        [CINE_MAGNIFIED]      = "Not while the picture is magnified.",
        [CINE_COVERED]        = "Something stands over the picture.",
        [CINE_CLIP_FIRST]     = "The recording needs the memory: back after the clip.",
        [CINE_OTHER_PICTURE]  = "Not with this kind of live picture.",
        [CINE_OTHER_SIZE]     = "Not with this movie size.",
        [CINE_HDR]            = "Not in HDR movie.",
        [CINE_NO_POWER]       = "This movie mode leaves the unit without power.",
        [CINE_BUSY]           = "The camera was busy. Open and close this menu.",
        [CINE_OTHER_PROGRAM]  = "Canon's program is not the known one.",
        [CINE_NO_PATCH]       = "Canon's program could not be changed. Off and On tries again.",
        [CINE_NO_ROOM]        = "It needs 3 free patches: switch another feature off.",
        [CINE_NO_MEMORY]      = "Less than 2.3 MB of memory free.",
        [CINE_MEMORY_TAKEN]   = "The camera uses the memory of the waveform.",
        [CINE_NOT_STOPPED]    = "The live view did not stop. Open and close this menu.",
        [CINE_NOT_CLOSED]     = "The unit did not close. Off and On tries again.",
        [CINE_NOT_OPEN]       = "The unit did not open. Off and On tries again.",
        [CINE_NO_RIGHT]       = "No right to write into memory: asked again.",
        [CINE_NO_START]       = "The unit did not come free: tried again.",
        [CINE_NO_MAP]         = "The unit counts nothing: tried again.",
        [CINE_NO_LAYER]       = "Canon's display refused it: tried again.",
    };
    return why < CINE_WHYS ? texts[why] : "";
}

/* ---- looking ---- */

/* CINE_OVER: what stands over the live picture without closing it */
#define OVER_QUICK_CONTROL 3u
#define OVER_MESSAGE 61u

#define BUFFER_MOST 75u     /* percent */

/* The clip goes before the diagram. When the camera cannot write fast enough its memory for the clip fills up, and full it ends the
 * clip. From this level on the diagram is off, until the clip is over: with each new decision it would only come and go */
static uint32_t watch_clip_memory(void)
{
    if (!word(CINE_CLIP))
        return cine_waveform_state.clip_first = 0;
    const uint32_t recorder = word(CINE_RECORDER);
    const uint32_t clip = cine_pointer_is_valid(recorder, CINE_RECORDER_CLIP + 4u) ? word(recorder + CINE_RECORDER_CLIP) : 0;
    const uint32_t used = cine_pointer_is_valid(clip, CINE_CLIP_BUFFER + 4u) ? word(clip + CINE_CLIP_BUFFER) : 0;
    if (used > BUFFER_MOST)
        cine_waveform_state.clip_first = 1;
    return cine_waveform_state.clip_first;
}

/* May the diagram be over the live picture now? Our task asks this at each tick.
 * camera: what Magic Lantern knows about the camera. Returns CINE_FINE, or the first thing that is in the way. */
uint32_t cine_view_check(const struct cine_camera *camera)
{
    const uint32_t over = word(CINE_OVER), clip_first = watch_clip_memory();
    if (!camera->movie)
        return CINE_PHOTO;
    if (cine_has_external_display())
        return CINE_CABLE;
    if (word(CINE_HEAT))
        return CINE_HOT;
    if (word(CINE_ERROR))
        return CINE_CANON_ERROR;
    if (!camera->live)
        return CINE_COVERED;
    if (word(CINE_MAGNIFY) != 1u)
        return CINE_MAGNIFIED;
    if (!camera->idle || over == OVER_QUICK_CONTROL || over == OVER_MESSAGE)
        return CINE_COVERED;
    return clip_first ? CINE_CLIP_FIRST : CINE_FINE;
}

/* Does the camera record, take a photo or write one? Then the live view is not stopped and no log is written. 1: yes. */
uint32_t cine_camera_is_busy(void)
{
    return word(CINE_CLIP) || word(CINE_PHOTO_JOB) || word(CINE_PHOTO_JOB + 4u);
}

/* Canon's number for the curve of the picture on this display, for the lines. 0 when its words are not where they should be: then they are those of
 * a movie without Canon Log */
uint32_t cine_picture_curve(uint32_t display)
{
    const uint32_t record = word(CINE_DISPLAY_RECORD);
    return cine_pointer_is_valid(record, CINE_RECORD_LIVE + 2u * CINE_RECORD_BYTES) ? word(record + CINE_RECORD_LIVE + display * CINE_RECORD_BYTES + 12u) : 0;
}

/* May the unit open with the live view that Canon prepares just now? The hook asks this on core 1, in Canon's own task. See cine_waveform.h */
#include "cine_waveform_inside.h"

struct cine_opening cine_opening;

/* The size of the live picture in Canon's record of the next one, in bytes from its start */
#define PICTURE_WIDTH 0xE0u
#define PICTURE_HEIGHT 0xE4u

#define KIND 0x1Cu
#define KIND_LOG 1u
#define IN_PARAMETERS 0x100u    /* "address" is an offset in them */
#define ANY UINT32_MAX          /* not 0, and the same at the second look */
#define USERS(unit) (CINE_UNIT_USERS + 4u * (unit))
#define HANDLER(number) (CINE_INTERRUPTS + 8u * (number))
#define CORES(number) (CINE_INTERRUPTS + 0x1600u + 4u * ((number) / 16u))     /* two bits for each number */
#define CLEARED  0x1C5u         /* interrupt: the memory of the counter is empty */
#define FINISHED 0x185u         /* interrupt: a map is finished */
/* The words of an interrupt have one value before the first opening of the unit and another one after it, all of them together */
enum { ALWAYS, OF_CLEARED, OF_FINISHED, GROUPS };

static const struct condition { uint32_t address, first, later; uint16_t group, why; } conditions[] = {
    /* what kind of live view Canon prepares */
    { IN_PARAMETERS | 0x10u, 0x57u, 0, ALWAYS, CINE_PHOTO },
    { IN_PARAMETERS | 0x14u, 13u, 0, ALWAYS, CINE_MAGNIFIED },
    { IN_PARAMETERS | 0x3Cu, 13u, 0, ALWAYS, CINE_MAGNIFIED },
    { IN_PARAMETERS | 0x18u, 0, 0, ALWAYS, CINE_OTHER_PICTURE },
    { IN_PARAMETERS | KIND, 3u, 0, ALWAYS, CINE_OTHER_PICTURE },      /* or 1: Canon Log, HDR PQ, RAW */
    { IN_PARAMETERS | ENABLED, 0, 0, ALWAYS, CINE_BUSY },
    /* the units on the way from the picture to the map are on, for Canon's own work */
    { USERS(8u), ANY, 0, ALWAYS, CINE_NO_POWER },
    { USERS(3u), ANY, 0, ALWAYS, CINE_NO_POWER },
    { USERS(9u), ANY, 0, ALWAYS, CINE_NO_POWER },
    { USERS(4u), ANY, 0, ALWAYS, CINE_NO_POWER },
    /* no picture is at work, and it is started as always */
    { CINE_PICTURE_WAITS, 0, 0, ALWAYS, CINE_BUSY },
    { CINE_TRIGGER, CINE_TRIGGER_GOOD, 0, ALWAYS, CINE_BUSY },
    /* nobody but Canon's own code of the unit has the two interrupts and their receivers */
    { HANDLER(CLEARED), 0, CINE_CLEARED_HANDLER, OF_CLEARED, CINE_BUSY },
    { HANDLER(CLEARED) + 4u, 0, 0, ALWAYS, CINE_BUSY },
    { CORES(CLEARED), 0, 2u, OF_CLEARED, CINE_BUSY },
    { HANDLER(FINISHED), 0, CINE_FINISHED_HANDLER, OF_FINISHED, CINE_BUSY },
    { HANDLER(FINISHED) + 4u, 0, 0, ALWAYS, CINE_BUSY },
    { CORES(FINISHED), 0, 2u, OF_FINISHED, CINE_BUSY },
    { CINE_MAP_RECEIVER, 0, 0, ALWAYS, CINE_BUSY },
    { CINE_CLEARED_RECEIVER, 0, CINE_CLEARED_CANON, OF_CLEARED, CINE_BUSY },
    /* the unit is closed, no photo is taken or written. A clip may run: Canon opens its live view anew for it */
    { CINE_PATH + 8u, 0, 0, ALWAYS, CINE_BUSY },
    { CINE_UNIT + 0x20u, 0, 0, ALWAYS, CINE_BUSY },
    { CINE_PHOTO_JOB, 0, 0, ALWAYS, CINE_BUSY },
    { CINE_PHOTO_JOB + 4u, 0, 0, ALWAYS, CINE_BUSY },
    { CINE_ERROR, 0, 0, ALWAYS, CINE_CANON_ERROR },
    { CINE_HEAT, 0, 0, ALWAYS, CINE_HOT },
};
#define CONDITIONS LENGTH(conditions)
/* Numbers of the conditions that are no single word */
enum { OF_CALLER = CONDITIONS + 1, OF_SIZE, OF_HDR, OF_OUTPUT, OF_LISTS, OF_BOTH_INTERRUPTS };

struct look
{
    uint32_t users[4];
    uint32_t later[GROUPS]; /* 1 the unit was open before, 0 never, 2 not known yet */
    uint32_t width, height;
};

/* Notes why the unit does not open with this live view, for the menu and the log. Returns 0, the "no" for the hook.
 * why: enum cine_why. condition: number of the condition that failed, 0: none of them. value: what was found there. */
static uint32_t refuse(uint32_t why, uint32_t condition, uint32_t value)
{
    cine_opening.why = why;
    cine_opening.condition = condition;
    cine_opening.value = value;
    return 0;
}

/* Reads the value for one line of the table of conditions.
 * c: the line. parameters: where Canon's parameters of this live view are, for the lines that look into them. Of the word for the cores of an
 * interrupt only its own two bits count. */
static uint32_t read_condition(const struct condition *c, uint32_t parameters)
{
    if (c->address < IN_PARAMETERS + PARAMETERS_BYTES)
        return word(parameters + (c->address & ~IN_PARAMETERS));
    const uint32_t value = word(c->address);
    /* both numbers end in 5 */
    return c->address == CORES(CLEARED) || c->address == CORES(FINISHED) ? value >> 10 & 3u : value;
}

/* The width that is counted, 0 for a picture that is not in the list of this camera */
uint32_t cine_picture_counted_width(uint32_t width, uint32_t height)
{
    static const uint16_t sizes[][3] = CINE_SIZES;
    for (uint32_t i = 0; i < LENGTH(sizes); i++)
        if (sizes[i][0] == width && sizes[i][1] == height)
            return sizes[i][2];
    return 0;
}

/* Reads the size of the live picture that Canon is about to open, both numbers from the same record. 0 and 0 when there is none. */
static void read_next_picture(uint32_t *width, uint32_t *height)
{
    const uint32_t record = word(CINE_PICTURE), valid = cine_pointer_is_valid(record, PICTURE_HEIGHT + 4u);
    *width = valid ? word(record + PICTURE_WIDTH) : 0;
    *height = valid ? word(record + PICTURE_HEIGHT) : 0;
}

/* Is this live view mode an HDR movie? There another reader of the chip is at work, so the unit stays closed. mode: the word CINE_LIVE_MODE. */
static uint32_t is_hdr_movie(uint32_t mode)
{
    static const uint8_t modes[] = CINE_HDR_MOVIE;
    for (uint32_t i = 0; i < LENGTH(modes); i++)
        if (modes[i] == mode)
            return 1;
    return 0;
}

/* Does the picture go to an HDMI cable? No diagram then. 1: yes. */
uint32_t cine_has_external_display(void)
{
    return word(CINE_OUTPUT) > 1u || (word(CINE_OUTPUT_4K) & 4u);
}

/* All conditions. The second look has to find the same again, because Canon works on meanwhile */
static uint32_t check_conditions(uint32_t parameters, struct look *look, uint32_t second)
{
    uint32_t users = 0;
    for (uint32_t i = 0; i < CONDITIONS; i++)
    {
        const struct condition *c = &conditions[i];
        const uint32_t value = read_condition(c, parameters);
        uint32_t good = c->first;
        if (c->group != ALWAYS)
        {
            if (look->later[c->group] == 2u)    /* the first word of the interrupt decides for the others */
                look->later[c->group] = value != c->first;
            good = look->later[c->group] ? c->later : c->first;
        }
        else if (c->first == ANY)
        {
            if (!second)
                look->users[users] = value;
            good = value ? look->users[users] : ANY;
            users++;
        }
        else if (c->address == (IN_PARAMETERS | KIND) && value == KIND_LOG)
            good = value;
        if (value != good)
            return refuse(second ? CINE_BUSY : c->why, i + 1u, value);
    }
    /* A size that the unit does not know stops the camera, so it is asked before the opening */
    uint32_t width, height;
    read_next_picture(&width, &height);
    if (!cine_picture_counted_width(width, height))
        return refuse(CINE_OTHER_SIZE, OF_SIZE, width << 16 | (height & 0xFFFFu));
    if (second && (width != look->width || height != look->height))
        return refuse(CINE_BUSY, OF_SIZE, width << 16 | (height & 0xFFFFu));
    look->width = width;
    look->height = height;
    if (is_hdr_movie(word(CINE_LIVE_MODE)))
        return refuse(CINE_HDR, OF_HDR, word(CINE_LIVE_MODE));
    if (cine_has_external_display())
        return refuse(CINE_CABLE, OF_OUTPUT, word(CINE_OUTPUT));
    if (word(CINE_LIST_WORD) != (uint32_t)(uintptr_t)cine_lists)
        return refuse(CINE_NO_PATCH, OF_LISTS, word(CINE_LIST_WORD));
    return 1;
}

/* For the log: only numbers of the live view, nothing about a person or a camera */
static void log_opening(uint32_t parameters)
{
    uint32_t *to = cine_opening.log;
    *to++ = word(CINE_LIVE_MODE);
    read_next_picture(to, to + 1);
    to += 2;
    for (uint32_t offset = 0x10u; offset < 0x20u; offset += 4u)
        *to++ = word(parameters + offset);
    *to++ = word(USERS(8u));
    *to++ = word(USERS(3u));
    *to++ = word(USERS(9u));
    *to++ = word(USERS(4u));
    *to++ = word(HANDLER(CLEARED));
    *to++ = word(CORES(CLEARED)) >> 10 & 3u;
    *to++ = word(CINE_CLEARED_RECEIVER);
    *to++ = word(HANDLER(FINISHED));
    *to++ = word(CORES(FINISHED)) >> 10 & 3u;
    *to++ = word(CINE_MAP_RECEIVER);
    *to++ = word(CINE_MEMORY_SET);
    *to++ = byte(CINE_MEMORY_RIGHT);
}

/* Has our task asked for the unit? It runs on the other core and can change its mind at any time, so this is asked at the beginning and at the
 * end. */
static uint32_t unit_is_wanted(void)
{
    return __atomic_load_n(&cine_opening.wanted, __ATOMIC_ACQUIRE);
}

/* Looks at everything that speaks against opening the unit, for cine_opening_decide(). The conditions are looked at twice, because Canon works on
 * meanwhile, and both times have to agree.
 * Returns 1: open it. 0: no, and cine_opening says why. */
static uint32_t decide_opening(uint32_t parameters, uint32_t zero, uint32_t one)
{
    if (!unit_is_wanted())
        return refuse(CINE_NOT_WANTED, 0, 0);
    /* Canon does this on core 1, with these registers, for its one record of parameters */
    if (cine_canon.core() != 1u || zero || one != 1u || parameters != word(CINE_PARAMETERS) || !cine_pointer_is_valid(parameters, PARAMETERS_BYTES))
        return refuse(CINE_BUSY, OF_CALLER, parameters);
    log_opening(parameters);
    struct look look;
    look.later[OF_CLEARED] = look.later[OF_FINISHED] = 2u;
    if (!check_conditions(parameters, &look, 0))
        return 0;
    if (look.later[OF_FINISHED] && !look.later[OF_CLEARED])
        return refuse(CINE_BUSY, OF_BOTH_INTERRUPTS, 0);  /* nobody leaves the two like that */
    if (!check_conditions(parameters, &look, 1u))
        return 0;
    if (!unit_is_wanted())
        return refuse(CINE_NOT_WANTED, 0, 0);
    cine_opening.why = cine_opening.condition = cine_opening.value = 0;
    cine_opening.parameters = parameters;
    __atomic_store_n(&cine_opening.given, cine_opening.asked, __ATOMIC_RELEASE);
    return 1;
}

/* Shall Canon open the waveform unit together with the live view that it prepares just now? The hook at CINE_HOOK asks this in Canon's own task on
 * core 1, for each live view.
 * parameters, zero, one: three registers as Canon has them at this place. The first one is the address of the parameters of the live view. If the
 * other two are not 0 and 1, it is not the place that we know, and the answer is no.
 * Returns 1: open it. 0: the live view starts as always. cine_opening says why, for the menu and the log. */
uint32_t cine_opening_decide(uint32_t parameters, uint32_t zero, uint32_t one)
{
    cine_opening.asked++;
    BARRIER();  /* the task sees that the hook is at work before any other word changes */
    cine_opening.core = cine_canon.core();
    const uint32_t yes = decide_opening(parameters, zero, one);
    __atomic_store_n(&cine_opening.answered, cine_opening.asked, __ATOMIC_RELEASE);
    return yes;
}

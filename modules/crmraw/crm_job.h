/* Encoder jobs: the request and job layouts Canon's encoder manager takes, the lifetime of a
 * job's callback context, its lock-free mailbox, the checked submission, and the bounded
 * snapshot of a finished result. Pure C, no camera calls.
 *
 * A callback context Canon may still write to is never freed or reused: any doubt about who
 * owns it (timeout, refused check, ambiguous post) quarantines it until power-off.
 * Port of Lucian Paraian's r6_crx_* headers (GPL). */
#ifndef CRM_JOB_H
#define CRM_JOB_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* 1 for an aligned range of CPU RAM below 2 GiB that does not cross the cached / uncached
 * alias boundary */
static inline int crm_ptr_ok(const void *p, uint32_t n)
{
    uintptr_t v = (uintptr_t)p;
    return n && v >= 0x1000u && v < 0x80000000u && !(v & 3u) && n <= 0x80000000u - v
        && !((v ^ (v + n - 1u)) & 0x40000000u);
}

/* ---- Canon's layouts ---- */
struct crm_request              /* one encode request; unnamed fields stay 0 */
{
    uint32_t codec, width, height, field_0c, field_10, bits, source_lo, source_hi;
    uint32_t source_line, field_24, rate_profile, fps_x100, field_30, field_34, field_38, reserved[7];
};
_Static_assert(sizeof(struct crm_request) == 0x58, "request size");
_Static_assert(offsetof(struct crm_request, source_lo) == 0x18, "request source");

struct crm_job                  /* the job envelope posted to the manager (event 2) */
{
    uint32_t next, previous, requests, callback, callback_ctx;
    uint32_t current_request, request_count, slot, tile_index, tile_count;
    uint32_t field_28, encoding, output_node, second_output_node;
    uint32_t descriptor_count, descriptors, result_status, result_count;
    uint32_t result_addresses, result_lengths, margin;
    uint32_t temporary_results[4], output_handles[3];
};
_Static_assert(sizeof(struct crm_job) == 112, "job size");
_Static_assert(offsetof(struct crm_job, callback) == 12, "job callback");
_Static_assert(offsetof(struct crm_job, margin) == 80, "job margin");
_Static_assert(offsetof(struct crm_job, output_handles) == 100, "job result array");
#define CRM_JOB_RESULT_AT   100u        /* the callback's result pointer: job + 100 */

struct crm_handle               /* encoded output handle */
{
    uint32_t signature, codec, main_header, main_header_bytes, tile_count, tile_flags;
    uint32_t ring_count, ring_addresses, ring_lengths;      /* addresses: (lo, bank) pairs */
};
_Static_assert(sizeof(struct crm_handle) == 0x24, "handle size");

struct crm_release_msg { uint32_t handle, callback, callback_ctx; };   /* event 4 */
struct crm_packet { uint32_t context, event, payload, bytes; };        /* task event packet */
_Static_assert(sizeof(struct crm_packet) == 16, "packet size");

#define CRM_CODEC_CRX       13u         /* lossy CRX, 12 bit, encoder slot 22 */
#define CRM_ENC_SLOT        22u

/* ---- job lifetime ---- */
enum crm_state { CRM_PRIVATE, CRM_SUBMITTED, CRM_COMPLETE, CRM_STORED, CRM_RELEASE_PENDING, CRM_SAFE_TO_FREE,
                 CRM_QUARANTINED, CRM_COPYING };
enum crm_event { CRM_EV_ACCEPTED, CRM_EV_QUEUE_READY, CRM_EV_JOB_COMPLETE, CRM_EV_FILE_STORED, CRM_EV_RELEASE_SENT,
                 CRM_EV_RELEASE_ACK, CRM_EV_TIMEOUT, CRM_EV_FAILURE };

/* Next state for an event: each state accepts only the next event of the sequence, anything
 * else quarantines; queue readiness and a wrong cookie change nothing. */
static inline uint32_t crm_step(uint32_t state, uint32_t cookie_now, enum crm_event ev, uint32_t cookie)
{
    if (state == CRM_SAFE_TO_FREE || state == CRM_QUARANTINED) return state;
    if (state > CRM_QUARANTINED || !cookie_now) return CRM_QUARANTINED;
    if (cookie != cookie_now || ev == CRM_EV_QUEUE_READY) return state;
    if (ev == CRM_EV_TIMEOUT || ev == CRM_EV_FAILURE) return CRM_QUARANTINED;
    static const uint8_t expected[5] = { CRM_EV_ACCEPTED, CRM_EV_JOB_COMPLETE, CRM_EV_FILE_STORED,
                                         CRM_EV_RELEASE_SENT, CRM_EV_RELEASE_ACK };
    return (uint32_t)ev == expected[state] ? state + 1u : CRM_QUARANTINED;
}

/* ---- mailbox: written by Canon's completion callback, read by the take task ---- */
#define CRM_MAIL_MAGIC 0x52434131u
struct crm_mail
{
    uint32_t magic, self, cookie, state;
    uint32_t expected_count, callback_seen, handles[3], expected_result;
};

static inline uint32_t crm_mail_state(const struct crm_mail *m) { return __atomic_load_n(&m->state, __ATOMIC_ACQUIRE); }

static inline void crm_mail_event(struct crm_mail *m, enum crm_event ev, uint32_t cookie)
{
    for (;;)
    {
        uint32_t old = crm_mail_state(m), next;
        if (old == CRM_COPYING)     /* the callback is copying: only a failure from it counts */
            next = cookie == m->cookie && ev != CRM_EV_QUEUE_READY ? CRM_QUARANTINED : old;
        else next = crm_step(old, m->cookie, ev, cookie);
        if (__atomic_compare_exchange_n(&m->state, &old, next, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return;
    }
}

/* Callback side, first call only: SUBMITTED -> COPYING. */
static inline int crm_mail_claim(struct crm_mail *m, uint32_t cookie)
{
    if (!crm_ptr_ok(m, sizeof(*m)) || m->magic != CRM_MAIL_MAGIC || m->self != (uint32_t)(uintptr_t)m
        || !cookie || m->cookie != cookie) return 0;
    if (__atomic_exchange_n(&m->callback_seen, 1, __ATOMIC_ACQ_REL)) { crm_mail_event(m, CRM_EV_FAILURE, cookie); return 0; }
    uint32_t want = CRM_SUBMITTED;
    if (!__atomic_compare_exchange_n(&m->state, &want, CRM_COPYING, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
    {
        if (want != CRM_QUARANTINED && want != CRM_SAFE_TO_FREE) crm_mail_event(m, CRM_EV_FAILURE, cookie);
        return 0;
    }
    return 1;
}

/* Callback side: copies the result handles Canon lends, COPYING -> COMPLETE. */
static inline int crm_mail_publish(struct crm_mail *m, uint32_t cookie, const uint32_t *borrowed, int readable)
{
    if (m->cookie != cookie || crm_mail_state(m) != CRM_COPYING) return 0;
    uint32_t n = m->expected_count, copy[3] = { 0, 0, 0 };
    if (n < 1 || n > 3 || !readable || (uint32_t)(uintptr_t)borrowed != m->expected_result || !crm_ptr_ok(borrowed, n * 4u))
        goto refuse;
    for (uint32_t i = 0; i < n; i++)
    {
        uint32_t h = borrowed[i];
        if (h < 0x1000u || h >= 0x80000000u || (h & 3u)) goto refuse;
        copy[i] = h;
    }
    memcpy(m->handles, copy, sizeof(copy));
    uint32_t want = CRM_COPYING;
    return __atomic_compare_exchange_n(&m->state, &want, CRM_COMPLETE, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
refuse:
    crm_mail_event(m, CRM_EV_FAILURE, cookie);
    return 0;
}

/* ---- submission ---- */
#define CRM_POST_AMBIGUOUS  (-2147483647 - 1)   /* Canon may or may not own the job */
enum crm_submit { CRM_QUEUED = 0, CRM_BAD_ARGS = -1, CRM_NO_JOB = -2, CRM_NO_REQUESTS = -3, CRM_POST_FAILED = -4,
                  CRM_OWNERSHIP_UNKNOWN = -5, CRM_NOT_ARMED = -6 };
struct crm_submit_ops
{
    void *(*alloc)(uint32_t);               /* Canon's heap */
    void (*release)(void *);
    int (*post)(struct crm_job *, uint32_t);  /* 0 queued, else refused or CRM_POST_AMBIGUOUS */
    int (*arm)(void *);                     /* mailbox to SUBMITTED, before the post */
    int (*callback_seen)(void *);
    void (*quarantine)(void *);
};

/* Copies the requests and the job envelope to Canon's heap and posts it. After a post the job
 * and its copy belong to Canon (its callback may already have run); after a failed post they
 * are freed only if the callback was never seen and the refusal is certain. */
static inline int crm_submit(const struct crm_request *req, uint32_t count, uint32_t callback, uint32_t ctx,
                             const struct crm_submit_ops *ops, void *control)
{
    if (!req || !count || count > 3 || !(callback & 1u) || callback < 0x1000u || callback >= 0x80000000u || !ctx
        || !control || !ops || !ops->alloc || !ops->release || !ops->post || !ops->arm || !ops->callback_seen || !ops->quarantine)
        return CRM_BAD_ARGS;
    uint32_t n = count * (uint32_t)sizeof(*req);
    struct crm_job *job = ops->alloc(sizeof(*job));
    if (!job) return CRM_NO_JOB;
    if (!crm_ptr_ok(job, sizeof(*job))) { ops->quarantine(control); return CRM_NO_JOB; }
    struct crm_request *copy = ops->alloc(n);
    if (!copy) { ops->release(job); return CRM_NO_REQUESTS; }
    if (!crm_ptr_ok(copy, n)) { ops->quarantine(control); ops->release(job); return CRM_NO_REQUESTS; }
    if ((uintptr_t)copy < (uintptr_t)job + sizeof(*job) && (uintptr_t)job < (uintptr_t)copy + n)
    { ops->quarantine(control); return CRM_NO_REQUESTS; }
    memset(job, 0, sizeof(*job));
    memcpy(copy, req, n);
    job->requests = (uint32_t)(uintptr_t)copy;
    job->callback = callback;
    job->callback_ctx = ctx;
    job->request_count = count;
    job->margin = req[0].codec >= 15 && req[0].codec <= 18 ? 100u : 200u;    /* Canon's own values */
    /* a small job may complete before the post returns: arm first */
    if (ops->arm(control) != 1) { ops->release(copy); ops->release(job); return CRM_NOT_ARMED; }
    int status = ops->post(job, sizeof(*job));
    if (!status) return CRM_QUEUED;
    int seen = ops->callback_seen(control);
    ops->quarantine(control);
    if (seen || status == CRM_POST_AMBIGUOUS) return CRM_OWNERSHIP_UNKNOWN;
    ops->release(copy); ops->release(job);
    return CRM_POST_FAILED;
}

/* ---- result snapshot (taken in Canon's callback) and DMA plans ---- */
#define CRM_MAX_SEGMENTS    83u
#define CRM_MAX_EXTENTS     4u
#define CRM_MAX_SAMPLE      33554432u   /* bytes of one encoded frame */
#define CRM_PLAN_BYTES      131072u     /* one DMA piece at most */
#define CRM_BANKS           5u
struct crm_seg { uint32_t lo, hi, bytes; };             /* bus address (lo, bank) */
struct crm_plan { uint32_t lo, hi, dma_bytes, prefix, useful; };
struct crm_snapshot
{
    uint32_t handle, header_cpu, header_bytes, segment_count, extent_count, sample_bytes;
    uint8_t config[96];
    uint32_t config_bytes, warn, why;
    struct crm_seg segments[CRM_MAX_SEGMENTS], extents[CRM_MAX_EXTENTS];
};
struct crm_reader { int (*copy)(void *dst, uint32_t src, uint32_t n, void *ctx); void *ctx; };

static inline uint32_t crm_rd_be(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* inside bank hi of the sizes Canon reports (limits: channel sizes 1..5) */
static inline int crm_seg_ok(struct crm_seg s, const uint32_t limits[CRM_BANKS])
{
    return s.bytes && s.hi >= 1 && s.hi <= CRM_BANKS && s.lo < limits[s.hi - 1] && s.bytes <= limits[s.hi - 1] - s.lo;
}
static inline int crm_seg_inside(struct crm_seg s, struct crm_seg e)
{
    return s.bytes && s.hi == e.hi && s.lo >= e.lo && s.lo - e.lo < e.bytes && s.bytes <= e.bytes - (s.lo - e.lo);
}

/* The DMA for the part of segment s from offset on: 32-byte aligned start and length, at most
 * CRM_PLAN_BYTES, inside one output extent. 0 if it cannot be placed. */
static inline int crm_plan_segment(struct crm_seg s, const struct crm_seg *ext, uint32_t n_ext, uint32_t offset,
                                   const uint32_t limits[CRM_BANKS], struct crm_plan *out)
{
    if (!ext || !out || !limits || !n_ext || n_ext > CRM_MAX_EXTENTS || offset >= s.bytes || !crm_seg_ok(s, limits)) return 0;
    uint32_t e = 0;
    while (e < n_ext && !(crm_seg_ok(ext[e], limits) && crm_seg_inside(s, ext[e]))) e++;
    if (e == n_ext) return 0;
    uint32_t at = s.lo + offset, start = at & ~31u, prefix = at - start, useful = s.bytes - offset;
    if (useful > CRM_PLAN_BYTES - prefix) useful = CRM_PLAN_BYTES - prefix;
    uint32_t bytes = (prefix + useful + 31u) & ~31u;
    struct crm_seg aligned = { start, s.hi, bytes };
    if (!crm_seg_ok(aligned, limits) || !crm_seg_inside(aligned, ext[e])) return 0;
    *out = (struct crm_plan){ start, s.hi, bytes, prefix, useful };
    return 1;
}

static inline int crm_read(const struct crm_reader *r, void *dst, uint32_t src, uint32_t n)
{
    return r && r->copy && crm_ptr_ok((const void *)(uintptr_t)src, n) && r->copy(dst, src, n, r->ctx) == 1;
}

/* Checks and copies what Canon returned for one job (codec 13, slot 22, one tile) while Canon
 * still holds it. 0 on success, else the number of the failed check (kept for the log). Content
 * that does not guard memory only sets warn bits: 1 codec, 2 size, 4 profile, 8 header kind. */
static inline uint32_t crm_snapshot_job(uint32_t job_cpu, uint32_t result_cpu, struct crm_snapshot *out,
                                        const struct crm_reader *r, const uint32_t limits[CRM_BANKS],
                                        uint32_t signature, uint32_t width, uint32_t height)
{
    if (!out || !limits || !signature || job_cpu > 0x7FFFFF8Fu || result_cpu != job_cpu + CRM_JOB_RESULT_AT) return 1;
    out->warn = 0;
    struct crm_job job;
    if (!crm_read(r, &job, job_cpu, sizeof(job))) return 2;
    if (job.request_count != 1) return 3;
    if (job.slot != CRM_ENC_SLOT) return 4;
    if (job.tile_index != 1 || job.tile_count != 1) return 5;
    if (job.result_status != 0) return 7;
    struct crm_handle h;
    uint32_t handle = job.output_handles[0];
    if (!crm_read(r, &h, handle, sizeof(h))) return 8;
    if (h.signature != signature) return 9;
    if (h.codec != CRM_CODEC_CRX) out->warn |= 1u;
    if (h.tile_count != 1) return 11;
    /* main header: 52 bytes for stills, 64 for codec 13; up to 96 kept */
    if (h.main_header_bytes < 52 || h.main_header_bytes > 96 || (h.main_header_bytes & 3u)) return 12;
    if (h.ring_count < 2 || h.ring_count > CRM_MAX_SEGMENTS) return 13;
    out->handle = handle; out->segment_count = h.ring_count; out->extent_count = 0; out->sample_bytes = 0;
    out->config_bytes = h.main_header_bytes;
    memset(out->config, 0, sizeof(out->config));
    if (!crm_read(r, out->config, h.main_header, out->config_bytes)) return 14;
    const uint8_t *c = out->config;
    if (c[0] != 0xFF || c[1] != 0x10 || c[2] != 0 || c[3] != (uint8_t)(out->config_bytes - 4u)) return 15;
    if (c[4] != 2 || c[5] != 0 || crm_rd_be(c + 8) != width || crm_rd_be(c + 12) != height
        || crm_rd_be(c + 16) != width || crm_rd_be(c + 20) != height) out->warn |= 2u;
    if (c[24] != 12 || c[25] != 0x40 || c[26] != 0x33 || c[27] != 0) out->warn |= 4u;
    if ((out->config_bytes == 52) != !(c[32] & 128)) out->warn |= 8u;
    /* the output nodes give the extents (pool halves) the pieces must lie in */
    uint32_t nodes[2] = { job.output_node, job.second_output_node };
    if (!nodes[0]) return 16;
    for (uint32_t k = 0; k < 2; k++)
    {
        if (!nodes[k] || (k && nodes[k] == nodes[0])) continue;
        uint32_t node[12];
        if (!crm_read(r, node, nodes[k], sizeof(node))) return 17;
        if ((node[2] != 2 && node[2] != 3 && node[2] != 0x102) || !node[9] || node[10] > node[9]) return 17;
        if ((node[2] == 2 || node[2] == 3) && node[9] == node[10]) return 18;
        for (uint32_t j = 0; j < 2; j++)
        {
            struct crm_seg e = { node[4 + 2 * j], node[5 + 2 * j], node[8] };
            if (!crm_seg_ok(e, limits)) return 19;
            out->extents[out->extent_count++] = e;
        }
    }
    /* piece 0 is the CRX header in CPU memory, the others encoded data in the pool */
    uint32_t first[2], first_bytes;
    if (!crm_read(r, first, h.ring_addresses, 8) || !crm_read(r, &first_bytes, h.ring_lengths, 4)) return 20;
    out->header_cpu = first[0]; out->header_bytes = first_bytes;
    if (first[1] || !crm_ptr_ok((const void *)(uintptr_t)out->header_cpu, out->header_bytes)
        || out->header_bytes != crm_rd_be(c + 28) || !out->header_bytes || out->header_bytes > 4096) return 21;
    out->sample_bytes = out->header_bytes;
    for (uint32_t i = 0; i < out->segment_count; i++)
    {
        uint32_t address[2], length;
        if (!crm_read(r, address, h.ring_addresses + i * 8u, 8) || !crm_read(r, &length, h.ring_lengths + i * 4u, 4)) return 22;
        struct crm_seg s = { address[0], address[1], length };
        out->segments[i] = s;
        if (!i || !s.bytes) continue;
        if (s.bytes > CRM_MAX_SAMPLE - out->sample_bytes) return 23;
        struct crm_plan plan;
        if (!crm_plan_segment(s, out->extents, out->extent_count, 0, limits, &plan)) return 24;
        if (!crm_plan_segment(s, out->extents, out->extent_count, s.bytes - 1, limits, &plan)) return 25;
        out->sample_bytes += s.bytes;
    }
    if (out->sample_bytes <= out->header_bytes) return 26;
    return 0;
}
_Static_assert(sizeof(struct crm_snapshot) <= 2048, "snapshot size");

#endif

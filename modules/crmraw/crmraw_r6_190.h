/* Canon EOS R6 firmware 1.9.0: every Canon address the crmraw module uses.
 * Functions are Thumb (called with address | 1); each is called only after its first bytes
 * match the signature below. Found by Lucian Paraian for his R6 RAW recorder (GPL). */
#ifndef CRMRAW_R6_190_H
#define CRMRAW_R6_190_H

#include <stdint.h>

/* ---- functions ---- */
#define CRM_F_LEASE_GET     0xE07B2B3Eu     /* (resource id, cbr(ctx, info), ctx) */
#define CRM_F_LEASE_PUT     0xE07B2B9Cu     /* (resource row, cbr(ctx), ctx) */
#define CRM_F_DMA           0xE03EF770u     /* (dst lo, dst bank, src lo, src bank, bytes, 1, 2): 0 = done */
#define CRM_F_HEAP_ALLOC    0xE07D53E0u     /* (heap, bytes) from Canon's encoder heap */
#define CRM_F_HEAP_FREE     0xE07D568Cu
#define CRM_F_PACKET_GET    0xE07C0AD6u     /* a task event packet */
#define CRM_F_PACKET_PUT    0xE07C099Cu     /* back, when the queue refused it */
#define CRM_F_QUEUE_POST    0xE07B916Eu     /* (queue, packet): 0 queued, 13 full */
#define CRM_F_ENC_HOOK_SET  0xE04E6A36u     /* (cbr, ctx): the encoder task calls cbr once on event 1 */
#define CRM_F_ENC_HOOK_CLR  0xE04E6A74u
#define CRM_F_POOL_ADD      0xE031FCCCu     /* adds one output pool half to the encoder manager */
#define CRM_F_TASK_ATTR     0xE02CAC34u     /* (-1, attr[15]): the calling task's attributes */
#define CRM_F_SND_INIT      0xE04F9DDCu     /* Canon's movie sound: SetAudioInit(1, 0, 2, 1) */
#define CRM_F_SND_PARAM     0xE04FA470u     /* SetRecParam(block) */
#define CRM_F_SND_START     0xE04F9FFEu     /* SetMovieStart(2) */
#define CRM_F_SND_IN        0xE04FA118u     /* SetInStart() */
#define CRM_F_SND_STOP      0xE04FA058u     /* SetMovieStop(3) */
#define CRM_F_SND_POS       0xE085C5CEu     /* GetRecAdr(): write position in the sound ring */
#define CRM_F_IS_REC        0xE06B9312u     /* in-body IS: (1) recording, (0) stopped */
#define CRM_F_RC_REPLY      0xE08CD2A8u     /* GuiUtil_RemoteMovieStartStop(handled): answers a remote movie request */

struct crm_sig8 { uint32_t at; uint8_t b[8]; };
static const struct crm_sig8 crm_sig8[] = {
    { CRM_F_LEASE_GET,   { 0x1c, 0xb5, 0x01, 0x23, 0x04, 0x46, 0x00, 0x20 } },
    { CRM_F_LEASE_PUT,   { 0x70, 0xb5, 0x04, 0x46, 0x90, 0xf5, 0x66, 0xf1 } },
    { CRM_F_ENC_HOOK_SET,{ 0xfe, 0xb5, 0x04, 0x46, 0x43, 0x4e, 0x0d, 0x46 } },
    { CRM_F_ENC_HOOK_CLR,{ 0x10, 0xb5, 0x34, 0x4c, 0x20, 0x68, 0x20, 0xb9 } },
    { CRM_F_POOL_ADD,    { 0x2d, 0xe9, 0xf0, 0x4f, 0x04, 0x46, 0x85, 0xb0 } },
    { 0xE0320A42u,       { 0x70, 0xb5, 0x00, 0x26, 0x86, 0xb0, 0x0d, 0x46 } },  /* encoder manager code */
    { 0xE035C836u,       { 0x2d, 0xe9, 0xff, 0x4f, 0x04, 0x46, 0xd0, 0xf8 } },
    { 0xE031FF86u,       { 0x2d, 0xe9, 0xf0, 0x4f, 0x00, 0x24, 0x01, 0x26 } },
    { CRM_F_TASK_ATTR,   { 0xfe, 0xb5, 0x0d, 0x46, 0x04, 0x46, 0x4f, 0xf0 } },
    { CRM_F_HEAP_ALLOC,  { 0x2d, 0xe9, 0xf0, 0x47, 0x05, 0x28, 0x0c, 0x46 } },
    { CRM_F_HEAP_FREE,   { 0x01, 0x46, 0x50, 0x48, 0x00, 0x68, 0x6a, 0xe7 } },
    { CRM_F_PACKET_GET,  { 0x74, 0x48, 0x10, 0xb5, 0xda, 0xf7, 0x57, 0xf4 } },
    { CRM_F_PACKET_PUT,  { 0x10, 0xb5, 0x04, 0x46, 0xc1, 0x48, 0xda, 0xf7 } },
    { CRM_F_QUEUE_POST,  { 0x10, 0xb5, 0x08, 0xb1, 0xc2, 0x07, 0x02, 0xd0 } },
    { CRM_F_DMA,         { 0x2d, 0xe9, 0xff, 0x5f, 0x81, 0x46, 0x00, 0x20 } },
    { 0xE0320D8Au,       { 0x2d, 0xe9, 0xf0, 0x4f, 0x04, 0x46, 0x48, 0x69 } },
    { 0xE0321442u,       { 0x2d, 0xe9, 0xf0, 0x4f, 0x00, 0x26, 0xd1, 0xf8 } },
    { 0xE03C0C4Eu,       { 0x2d, 0xe9, 0xf0, 0x41, 0x06, 0x46, 0xcf, 0x4c } },
    { 0xE03C171Eu,       { 0x62, 0x49, 0x01, 0x22, 0x64, 0x39, 0x0a, 0x60 } },
    { 0xE07B2DE8u,       { 0x10, 0xb5, 0x91, 0xf5, 0x5e, 0xf0, 0xbd, 0xe8 } },
    { 0xE0143F0Cu,       { 0x2d, 0xe9, 0xf0, 0x4f, 0x4f, 0xf0, 0x00, 0x07 } },
};
/* checked before each remote reply (GUI task), not part of the take's checks */
static const struct crm_sig8 crm_sig_rc_reply = { CRM_F_RC_REPLY, { 0x38, 0xb5, 0x04, 0x46, 0xce, 0xf6, 0xe0, 0xfc } };

/* GUI events: a remote movie request (PTP / Bluetooth remote, gimbal), obj 1 = start, 0 = stop */
#define CRM_EVENT_REMOTE        3
#define CRM_REMOTE_MOVIE        0x35

/* RAW source path code (DMA copy helpers, RAW engine callback), 4 little-endian words each */
struct crm_sig16 { uint32_t at, w[4]; };
static const struct crm_sig16 crm_sig_source[] = {
    { 0xE03EF770u, { 0x5FFFE92Du, 0x20004681u, 0xE9DD4690u, 0x469B760Eu } },
    { 0xE03EF610u, { 0x5FFFE92Du, 0xB0822500u, 0x46984616u, 0x9F10468Au } },
    { 0xE03EF520u, { 0xE92D81F0u, 0x468A5FFFu, 0x2100B082u, 0x460D4680u } },
    { 0xE07BE378u, { 0xB5704770u, 0x46024616u, 0x28051E48u, 0x460C461Du } },
    { 0xE085449Cu, { 0x1C402103u, 0xEE04F68Du, 0x6AA06021u, 0xFD12F771u } },
    { 0xE0854F32u, { 0x68202103u, 0xF68D1C40u, 0x6021E8B8u, 0xF7706AA0u } },
    { 0xE0854874u, { 0x0003CEB8u, 0x7FFF0000u, 0x0018C0A4u, 0xE0854475u } },   /* literal pool */
};
static const struct crm_sig16 crm_sig_sound[] = {
    { CRM_F_SND_INIT,  { 0x48f0e92du, 0x4b1f461fu, 0x468b4616u, 0x21034604u } },
    { CRM_F_SND_PARAM, { 0x43f8e92du, 0x4bf34604u, 0x0800f04fu, 0x621cf2afu } },
    { CRM_F_SND_START, { 0x2500b570u, 0x46044be4u, 0x12a4f2afu, 0x200c2103u } },
    { CRM_F_SND_IN,    { 0xb5104b9eu, 0x33482400u, 0x2234f2afu, 0x200c2103u } },
    { CRM_F_SND_STOP,  { 0x2500b570u, 0x46044bcdu, 0xf2af3318u, 0x21032200u } },
    { CRM_F_SND_POS,   { 0xb08eb510u, 0xf041a802u, 0x491bfdd6u, 0x9804a234u } },
};
static const struct crm_sig16 crm_sig_is = { CRM_F_IS_REC, { 0x4604b570u, 0x3d804deau, 0xd0072801u, 0x49e82004u } };

/* ROM data words the functions above rely on: { address, expected value } */
static const uint32_t crm_rom_words[][2] = {
    { 0xE0FE5F48u, 2u },          { 0xE0FE5F4Cu, 0xE03212E9u }, { 0xE0D9E840u, 0xE1F92F34u },
    { 0xE07C0CACu, 0xE0D9E844u }, { 0xE0D9E844u, 0xE1F92F40u }, { 0xE07D57D0u, 0x5348u },
};
static const uint32_t crm_rom_words_sound[][2] = {
    { 0xE085EEF0u, 0xE62Cu }, { 0xE0860EE0u, 0xE62Cu }, { 0xE085C648u, 0xE598u },
    { 0xE04FA390u, 0x6734u }, { 0xE04FA85Cu, 0x6734u },
};
static const uint32_t crm_rom_words_is[][2] = {
    { 0xE06B96C0u, 0x5710u }, { 0xE06B96C4u, 0x1048F8u }, { 0xE04E516Cu, 0x104988u },
    { 0xE04E5174u, 0x6580u }, { 0xE06BCB08u, 0x5690u },
};

/* ---- memory and resources ---- */
#define CRM_UNCACHED        0x40000000u     /* uncached alias of RAM */
#define CRM_PSR_MASK        0xDFFC4FA8u     /* DRAM channels in self-refresh (bit ch - 1) */
#define CRM_CH_SIZES        0x106484u       /* DRAM channel sizes, 5 words */
#define CRM_ALIAS_MAP       0x1355A4u       /* CPU address window -> bus bank, 12 words */
#define CRM_RES_GLOBALS     0x7A4Cu         /* -> mode; +4 wait list, +8 revoke list, +12 defs */
#define CRM_RES_CONFLICTS   0x7DF8u         /* -> conflict list per block */
#define CRM_RES_OWNED       0x108C30u       /* bitmap of allocated blocks (231 blocks) */
#define CRM_RES_BLOCKS      231u
#define CRM_MEMIF           0x13290u        /* DMA client registry, CRM_MEMIF_BANK bytes per bank */
#define CRM_MEMIF_BANK      367u
#define CRM_MEMIF_CLIENT    146u            /* byte: copy engine registered on the bank */
#define CRM_MEMIF_POOL      102u            /* byte: encoder pool client registered */

/* source: lease 0x31, two components of RFF_BLOCK on bank 2 (band staging, then build area) */
#define CRM_SRC_LEASE       0x31u
#define CRM_SRC_ROW         0xE0DA3048u     /* the lease's resource row */
#define CRM_SRC_LOW         0x11410000u     /* bus address, bank 2 */
#define CRM_SRC_CPU         0x71410000u     /* its uncached CPU address */
#define CRM_SRC_BLOCK       37244928u
#define CRM_SRC_BLOCK_IDS   0x004D004Cu     /* row +128: blocks 76 and 77 */
#define CRM_SRC_CONF76      0xE0DA0F38u     /* their conflict lists: blocks 78 and 83 */
#define CRM_SRC_CONF77      0xE0DA0F40u
#define CRM_SRC_SECTION     0x54402u        /* L1 supersection attributes of the component mapping */

/* Canon's RAW ring: navigator descriptors and the RAW engine */
#define CRM_NAV_ROOT        0xA000u         /* -> root; +8 layout */
#define CRM_NAV_RAW_TYPE    0x12u
#define CRM_NAV_BYTES       0x146Cu
#define CRM_RAW_FORMAT      0x303F8u        /* +0x24 active, +0x78/+0x7C writer address, +0x98 format */
#define CRM_RAW_ENGINE      0x3CEB8u        /* +0 index, +0x10 callback, +0x30 pending, +0x70/+0x74 size */
#define CRM_RAW_CALLBACK    0xE0854979u
#define CRM_COPY_CHECKS     0x7248u
#define CRM_COPY_DRIVER     0x72C8u         /* +0x20: base, ready, mutex, done, lock */
#define CRM_COPY_BASE       0xD2A29000u
#define CRM_RAW_BYTES       23940576u       /* one 5496 x 2904 12-bit buffer */
#define CRM_RAW_WIDTH       5496u
#define CRM_RAW_HEIGHT      2904u
#define CRM_RAW_BANK        4u
/* With open gate active its module edits the ring to two 0x1E70000 slots and the RAW engine
 * writes 5496 x 3660 (read on the camera, open gate 3:2 and 4:3 alike) */
#define CRM_OG_RAW_BYTES    0x1E70000u
#define CRM_OG_RAW_HEIGHT   3660u
#define CRM_RATE_WORDS      0x11E28u        /* frame divider */
#define CRM_LV_UNI          CRM_RATE_WORDS  /* byte: Canon's LV frame divider "Uni", 1 normal */
#define CRM_RATE_COLUMN     (CRM_RATE_WORDS + 0xA4u)    /* 0 59.94p, 1 50p, 3 25p, 4 23.98p */
#define CRM_LOW_RES_SETTING 0x132A60u       /* byte: Standby: Low res. (DTS copy of prop 0x800000D8) */

/* GUI: Canon's dialog mode (0 = shooting screen, no Canon menu open), as CURRENT_GUI_MODE */
#define CRM_GUI_MODE        0x8D70u

/* encoder (AlgsMgr) */
#define CRM_ENC_MANAGER     0x68CCu         /* -> manager */
#define CRM_ENC_MANAGER_SIG 0xE1F925ECu     /* manager +0, also the output handle signature */
#define CRM_ENC_STATE_SIG   0xE1F92F34u     /* state object: +0, +12, +16 */
#define CRM_ENC_STATE_W12   0xE07C19C3u
#define CRM_ENC_STATE_W16   0xE0FE5F10u
#define CRM_ENC_TASK_SIG    0xE1F92F40u     /* manager +4 -> task +0 */
#define CRM_ENC_TASK_ENTRY  0xE07C0A0Du     /* the encoder task's entry (task attributes +12) */
#define CRM_ENC_DRIVER      0x1E3E4u        /* -> driver; +8 global mode */
#define CRM_ENC_HEAP        0x5348u         /* -> Canon's encoder heap */
#define CRM_ENC_BROKER      0x81C4u         /* -> resource broker */
/* The output pool on store lease 0x5C, two contiguous 0x2385000 blocks on bank 4, so each pool
 * half is one whole block: Canon's stock pool (0x410C, halves 0x11C2800) holds frames up to
 * 10.98 MP only, the 5.5K formats need these sizes. Undefine for the stock pool. */
#define CRM_BIG_POOL
#ifdef CRM_BIG_POOL
#define CRM_POOL_LEASE      0x5Cu           /* encoder output pool lease (store lease 0x5C) */
#define CRM_POOL_ROW        0xE0DA3A68u
#define CRM_POOL_LOW        0x28A35800u     /* bank 4, blocks 110 and 111 */
#define CRM_POOL_BYTES      0x0470A000u
#define CRM_POOL_HALF       0x02385000u
#define CRM_POOL_BLOCKS     2u
#define CRM_POOL_BLOCK_IDS  { 110u, 111u }
#else
#define CRM_POOL_LEASE      0x410Cu         /* encoder output pool lease */
#define CRM_POOL_ROW        0xE0DA50E8u
#define CRM_POOL_LOW        0x266B0800u     /* bank 4 */
#define CRM_POOL_BYTES      0x02385000u
#define CRM_POOL_HALF       0x011C2800u
#define CRM_POOL_BLOCKS     1u
#define CRM_POOL_BLOCK_IDS  { 162u }
#endif
#define CRM_POOL_BANK       4u

/* sound */
#define CRM_SND_CTRL        0xE62Cu         /* -> audio control object */
#define CRM_SND_CTRL_TABLE  0xE104D5ACu     /* its state machine: 23 events, 6 states */
#define CRM_SND_APROC       0xE598u         /* +0x24 -> APROC object */
#define CRM_SND_API         0x6734u         /* sound API object: 1 when set up, +0x10 nonzero */
#define CRM_SND_RING        0x6040EC00u     /* Canon's 5 s sound ring, big-endian 16-bit stereo */
#define CRM_SND_RING_BYTES  0xEAC00u

/* in-body IS */
#define CRM_IS_DEBUG        0x57C4u         /* Canon's IS debug flag: must be 0 */
#define CRM_IS_MODE         0x6580u         /* byte, 0..2 */
#define CRM_IS_BLOCK        0x104988u       /* +1: state byte, 0..7; 5 = recording */

/* other modules: open gate patches this ROM word (stock 52), fps24 this one (stock 0) */
#define CRM_OPENGATE_WORD   0xE1F1E7CCu
#define CRM_OPENGATE_STOCK  52u
#define CRM_FPS24_WORD      0xE1F107D0u
#define CRM_FPS24_STOCK     0u

/* Store leases: resources on DRAM banks 3-5 free in movie standby (4K 25p) that conflict with
 * nothing the recorder holds. row: ROM resource row; block: Canon block index; conf: expected
 * conflict list (1 = none). Largest first. */
struct crm_lease_def { uint32_t id, row, count, block[4], lo[4], hi[4], bytes[4], conf[4]; };
#ifdef CRM_BIG_POOL
#define CRM_STORE_LEASES 18u                /* 0x5C is the output pool */
#else
#define CRM_STORE_LEASES 19u
#endif
static const struct crm_lease_def crm_store_defs[CRM_STORE_LEASES] = {
    {0x4118,0xe0da5b08u,1,{180},{0x1fe89000u},{5},{538406912u},{0xe0da1534u}},
    {0x4116,0xe0da59e8u,1,{178},{0x2bd43000u},{3},{338415616u},{0xe0da1510u}},
    {0x4117,0xe0da5a78u,1,{179},{0x2f4c4800u},{4},{280211456u},{0xe0da1524u}},
    {0x3b,0xe0da3558u,1,{98},{0x1a36a400u},{3},{146557952u},{0xe0da10a4u}},
    {0x5b,0xe0da39d8u,3,{107,108,109},{0x17075000u,0x193fa000u,0x1b77f000u},{5,5,5},{37244928u,37244928u,37244928u},{0xe0da1138u,0xe0da1144u,0xe0da1158u}},
    {0x37,0xe0da3318u,2,{88,89},{0x0b8a0000u,0x0a7f0000u},{4,5},{55050240u,55050240u},{0xe0da1014u,0xe0da1020u}},
    {0x1c,0xe0da2598u,4,{30,31,32,33},{0x05180000u,0x06698000u,0x07bb0000u,0x090c8000u},{3,3,3,3},{22118400u,22118400u,22118400u,22118400u},{0xe0da0c9cu,0xe0da0ca4u,0xe0da0cacu,0xe0da0cb4u}},
    {0x3a,0xe0da34c8u,1,{97},{0x15280000u},{3},{84845568u},{0xe0da1094u}},
#ifndef CRM_BIG_POOL
    {0x5c,0xe0da3a68u,2,{110,111},{0x28a35800u,0x2adba800u},{4,4},{37244928u,37244928u},{0xe0da116cu,0xe0da117cu}},
#endif
    {0x25,0xe0da2988u,1,{51},{0x21a80800u},{4},{44236800u},{0xe0da0de0u}},
    {0x96,0xe0da5958u,1,{177},{0x1db04000u},{5},{37244928u},{0xe0da1500u}},
    {0x92,0xe0da54d8u,1,{169},{0x2d13f800u},{4},{37244928u},{0xe0da1478u}},
    {0x8e,0xe0da5058u,1,{161},{0x299be000u},{3},{37244928u},{0xe0da13f4u}},
    {0x8d,0xe0da4f38u,1,{159},{0x27639000u},{3},{37244928u},{0xe0da13ccu}},
    {0x8c,0xe0da4e18u,1,{157},{0x252b4000u},{3},{37244928u},{0xe0da13a8u}},
    {0x8b,0xe0da4cf8u,1,{155},{0x22f2f000u},{3},{37244928u},{0xe0da1388u}},
    {0x810007,0xe0da5f88u,1,{199},{0x14cf0000u},{5},{37244928u},{0x00000001u}},
    {0x26,0xe0da2a18u,1,{52},{0x244b0800u},{4},{35651584u},{0xe0da0decu}},
    {0x7c,0xe0da4488u,1,{137},{0x04490000u},{4},{27931648u},{0xe0da12a8u}},
};

#endif

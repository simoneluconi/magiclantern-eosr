/** \file
 * EOS R5 2.2.1: one USB (PTP) operation for development, only in builds with CONFIG_PTP=y.
 * docs/r5/USB-PTP.md
 *
 * Operation 0x9999 uses the CHDK numbers of src/ptp-chdk.h for what it shares with Magic Lantern
 * (version, read memory, download a file). It is not src/ptp-chdk.c: it runs before Magic Lantern
 * and without it, so that a build that does not start can still be replaced.
 *
 * What it can change: its own log, B:/AUTOEXEC.BIN and files below B:/ML/.
 */
#include "shim.h"
#include "ptp.h"
#include "ptp-chdk.h"
#include "fw-signature.h"
#include <string.h>
#include "ml.h"

#define DRIVER_VERSION  29          /* raise it with every build that goes on a camera */
#define STR_(x)        #x
#define STR(x)          STR_(x)
#define BUF_BYTES       (32 * 1024)
#define LOG_NAME        "B:/R5USB.LOG"

/* our own sub-operations, far from the CHDK numbers. Used by earlier test builds, do not use them again for
 * something else: 0x5201 to 0x5203, 0x5205 to 0x5208, 0x5221, 0x5222 */
#define R5_INFO         0x5200
#define R5_TEMPERATURE  0x5204
#define R5_MENU_COMMAND 0x5209
#define R5_FILE_DATA    0x520A
#define R5_FILE_DONE    0x520B
#define R5_MAKE_FOLDER  0x520C
#define R5_UPDATE_DATA  0x5210
#define R5_UPDATE_DONE  0x5211

#define RC_DEVICE_BUSY  0x2019

extern void *_alloc_dma_memory(uint32_t size);
extern int _FIO_OpenFile(const char *name, int flags);
extern int _FIO_CreateFile(const char *name);
extern int _FIO_RemoveFile(const char *name);
extern int _FIO_ReadFile(int fd, void *buf, int size);
extern int _FIO_WriteFile(int fd, const void *buf, int size);
extern int FIO_CloseFile(int fd);
extern int _FIO_GetFileSize64(const char *name, uint64_t *size);
extern int _FIO_RenameFile(const char *from, const char *to);
extern int _FIO_CreateDirectory(const char *name);
extern int is_dir(const char *path);                     /* src/fio-ml.c */
extern volatile uint32_t ptp_command_manager;

static uint8_t *dma;            /* the only transfer buffer, allocated once */
static uint32_t busy;
static uint32_t registered;     /* how often the operation was registered */
static uint32_t log_state;      /* 0 = not written, 1 = written, 2 = failed */
static char file_name[64];

/* ---- log ---- */

static char *put(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    return p;
}

static char *put_hex(char *p, const char *label, uint32_t v)
{
    p = put(p, label);
    for (int i = 28; i >= 0; i -= 4)
        *p++ = "0123456789ABCDEF"[(v >> i) & 15];
    *p++ = '\n';
    return p;
}

static int write_log(void)
{
    char *p = (char *) dma;
    p = put(p, "EOS R5 2.2.1 USB driver " STR(DRIVER_VERSION) "\n");
    p = put_hex(p, "registered  ", registered);
    p = put_hex(p, "manager     ", ptp_command_manager);
    p = put_hex(p, "camif       ", camif_result);
    p = put_hex(p, "camif polls ", camif_polls);
    p = put(p, "end\n");
    int n = p - (char *) dma;

    /* Canon's create adds a second entry if the name exists. Driver version 1 did not
     * remove the old log, so there can be several. */
    for (int i = 0; i < 16 && _FIO_RemoveFile(LOG_NAME) >= 0; i++) { }
    int fd = _FIO_CreateFile(LOG_NAME);
    if (fd < 0)
        return 0;
    int ok = _FIO_WriteFile(fd, dma, n) == n;
    FIO_CloseFile(fd);
    return ok;
}

/* ---- USB ---- */

/* On 2.2.1 send_data waits for the end of the transfer itself (0xE02A4B1A) and accepts
 * a missing callback (0xE02A4BC6). total: whole size with the first part, then 0. */
static int send(struct ptp_context *c, const void *buf, int n, int total)
{
    return (c->send_data(c->handle, (void *) buf, n, total, 0, 0, 0) & 1) == 0;
}

/* Take the whole host data phase (at most max bytes are usable); -1 if too large.
 * Canon asserts if a response is sent while host data is pending. */
static int receive(struct ptp_context *c, int max)
{
    int size = c->get_data_size(c->handle);
    if (size <= 0)
        return 0;
    int left = size;
    while (left > 0)
    {
        int n = left < BUF_BYTES ? left : BUF_BYTES;
        if (c->recv_data(c->handle, dma, n, 0, 0) & 1)
            return -1;
        left -= n;
    }
    return size <= max ? size : -1;
}

/* normal RAM (cached view, and the same RAM uncached at 0x40000000, where Canon keeps what other
 * processors write) and the two flash areas; no hardware registers */
static int readable(uint32_t a, uint32_t n)
{
    #define INSIDE(lo, hi) (a >= (lo) && a < (hi) && n <= (hi) - a)
    return n && (INSIDE(0x00001000u, 0x40000000u)
              || INSIDE(0x40001000u, 0x80000000u)
              || INSIDE(0xE0000000u, 0xE4000000u)
              || INSIDE(0xF0000000u, 0xF4000000u));
}

static void copy_memory(uint8_t *to, uint32_t from, uint32_t n)
{
    if (((from | n) & 3) == 0)
        for (uint32_t i = 0; i < n; i += 4)
            *(uint32_t *) (to + i) = *(volatile uint32_t *) (from + i);
    else
        for (uint32_t i = 0; i < n; i++)
            to[i] = *(volatile uint8_t *) (from + i);
}

static int send_memory(struct ptp_context *c, uint32_t a, uint32_t n)
{
    int total = n;
    while (n)
    {
        uint32_t part = n < BUF_BYTES ? n : BUF_BYTES;
        copy_memory(dma, a, part);
        if (!send(c, dma, part, total))
            return 0;
        total = 0;
        a += part;
        n -= part;
    }
    return 1;
}

/* Canon writes its data from other tasks: read it to dma + 0x20 until two reads agree */
static int copy_stable(uint32_t from, uint32_t n)
{
    uint8_t *now = dma + 0x20, *again = dma + 0x200;
    for (int tries = 0; tries < 8; tries++)
    {
        copy_memory(now, from, n);
        copy_memory(again, from, n);
        uint32_t i = 0;
        while (i < n && now[i] == again[i])
            i++;
        if (i == n)
            return 1;
    }
    return 0;
}

/* 0x20 byte header, then Canon's table of temperature sensors */
static int send_temperature(struct ptp_context *c)
{
    uint32_t *h = (uint32_t *) dma;
    memset(h, 0, 0x20);
    h[0] = 0x504D4554;          /* "TEMP" */
    h[1] = 1;                   /* format */
    h[2] = copy_stable(TEMPERATURE_ADDR, TEMPERATURE_SIZE);
    h[3] = TEMPERATURE_SIZE;
    return send(c, dma, 0x20 + TEMPERATURE_SIZE, 0x20 + TEMPERATURE_SIZE);
}

static int send_file(struct ptp_context *c, uint32_t *size_out)
{
    uint64_t size = 0;
    if (!file_name[0] || _FIO_GetFileSize64(file_name, &size) != 0
        || size == 0 || size > 0x7FFFFFFF)
        return 0;
    int fd = _FIO_OpenFile(file_name, 0);
    if (fd < 0)
        return 0;
    int left = size, total = size, ok = 1;
    while (left > 0)
    {
        int n = left < BUF_BYTES ? left : BUF_BYTES;
        if (ok && _FIO_ReadFile(fd, dma, n) != n)
            ok = 0;
        if (!ok)                /* the size is announced: fill up, then report the error */
            memset(dma, 0, n);
        if (!send(c, dma, n, total))
        {
            ok = 0;
            break;
        }
        total = 0;
        left -= n;
    }
    FIO_CloseFile(fd);
    *size_out = size;
    return ok;
}

#define NEW_NAME "B:/AUTOEXEC.NEW"
#define BIN_NAME "B:/AUTOEXEC.BIN"
#define OLD_NAME "B:/AUTOEXEC.OLD"

static int new_fd = -1;
static uint32_t new_bytes;

static void close_new(void)
{
    if (new_fd >= 0)
        FIO_CloseFile(new_fd);
    new_fd = -1;
}

/* files from the computer: only below B:/ML/, for Magic Lantern itself */
static int inside_ml(const char *name)
{
    if (strncmp(name, "B:/ML/", 6) || !name[6])
        return 0;
    for (const char *p = name; *p; p++)
        if ((p[0] == '.' && p[1] == '.') || p[0] == '\\' || *p < ' ')
            return 0;
    return 1;
}

/* one part of the new file, in order; offset 0 starts again */
static int write_part(struct ptp_context *c, const char *name, uint32_t offset)
{
    int n = receive(c, BUF_BYTES);
    if (n <= 0 || !name)
        return 0;
    if (offset == 0)
    {
        close_new();
        _FIO_RemoveFile(name);
        new_fd = _FIO_CreateFile(name);
        new_bytes = 0;
    }
    if (new_fd < 0 || offset != new_bytes)
        return 0;
    if (_FIO_WriteFile(new_fd, dma, n) != n)
    {
        close_new();
        return 0;
    }
    new_bytes += n;
    return 1;
}

/* read the new file back from the card and compare */
static int check_new(const char *name, uint32_t size, uint32_t sum)
{
    close_new();
    if (size != new_bytes)
        return 0;
    int fd = _FIO_OpenFile(name, 0);
    if (fd < 0)
        return 0;
    uint32_t left = size, s = 0x811C9DC5;
    while (left)
    {
        int n = left < BUF_BYTES ? left : BUF_BYTES;
        if (_FIO_ReadFile(fd, dma, n) != n)
            break;
        for (int i = 0; i < n; i++)
            s = (s ^ dma[i]) * 0x01000193;      /* FNV-1a */
        left -= n;
    }
    FIO_CloseFile(fd);
    return !left && s == sum;
}

/* then swap the names */
static int update_done(uint32_t size, uint32_t sum)
{
    if (size < 0x200 || (size & 3) || !check_new(NEW_NAME, size, sum))
        return 0;
    _FIO_RemoveFile(OLD_NAME);
    if (_FIO_RenameFile(BIN_NAME, OLD_NAME) != 0)
        return 0;
    if (_FIO_RenameFile(NEW_NAME, BIN_NAME) != 0)
    {
        _FIO_RenameFile(OLD_NAME, BIN_NAME);
        return 0;
    }
    new_bytes = 0;
    return 1;
}

int usb_operation(void *priv, struct ptp_context *c, uint32_t opcode, uint32_t session,
                  uint32_t transaction, uint32_t op, uint32_t p2, uint32_t p3,
                  uint32_t p4, uint32_t p5)
{
    struct ptp_msg msg = { .id = PTP_RC_OK, .session = session, .transaction = transaction };
    int ok = 1;

    if (__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE))
    {
        msg.id = RC_DEVICE_BUSY;
        c->send_resp(c->handle, &msg);
        return 0;
    }

    switch (op)
    {
    case PTP_CHDK_Version:
        msg.param_count = 2;
        msg.param[0] = PTP_CHDK_VERSION_MAJOR;
        msg.param[1] = PTP_CHDK_VERSION_MINOR;
        break;

    case PTP_CHDK_GetMemory:
        ok = readable(p2, p3) && send_memory(c, p2, p3);
        break;

    case PTP_CHDK_TempData:             /* host -> camera: name for DownloadFile */
    {
        file_name[0] = 0;
        int n = receive(c, sizeof(file_name) - 1);
        /* Canon asserts on names without a drive letter */
        if (n < 4 || (dma[0] != 'A' && dma[0] != 'B') || dma[1] != ':' || dma[2] != '/')
        {
            ok = 0;
            break;
        }
        memcpy(file_name, dma, n);
        file_name[n] = 0;
        break;
    }

    case PTP_CHDK_DownloadFile:
    {
        uint32_t size = 0;
        ok = send_file(c, &size);
        msg.param_count = ok;
        msg.param[0] = size;
        break;
    }

    case R5_INFO:
        msg.param_count = 5;
        msg.param[0] = DRIVER_VERSION;
        msg.param[1] = 1;
        msg.param[2] = registered;
        msg.param[3] = log_state;
        msg.param[4] = camif_result;
        break;

    case R5_TEMPERATURE:
        ok = send_temperature(c);
        break;

    case R5_MENU_COMMAND:       /* see ml_command() */
    {
        uint32_t result[5] = { 0 };
        ok = ml_command(p2, p3, result);
        for (int i = 0; ok && i < 5; i++)
            msg.param[i] = result[i];
        msg.param_count = ok ? 5 : 0;
        break;
    }

    case R5_FILE_DATA:          /* p2: offset; the name comes with TempData */
        ok = write_part(c, inside_ml(file_name) ? file_name : 0, p2);
        break;
    case R5_FILE_DONE:          /* p2: size, p3: checksum */
        ok = inside_ml(file_name) && check_new(file_name, p2, p3);
        if (!ok && inside_ml(file_name))
            _FIO_RemoveFile(file_name);
        break;
    case R5_MAKE_FOLDER:        /* Canon would add a second folder of the same name [measured] */
        ok = (inside_ml(file_name) || !strcmp(file_name, "B:/ML"))
             && (is_dir(file_name) || _FIO_CreateDirectory(file_name) == 0);
        break;
    case R5_UPDATE_DATA:
        ok = write_part(c, NEW_NAME, p2);
        break;
    case R5_UPDATE_DONE:
        ok = update_done(p2, p3);
        break;
    /* CHDK operations with host data that this build does not offer: take the data */
    case PTP_CHDK_SetMemory:
    case PTP_CHDK_CallFunction:
    case PTP_CHDK_UploadFile:
    case PTP_CHDK_ExecuteScript:
    case PTP_CHDK_WriteScriptMsg:
        receive(c, 0);
        msg.id = PTP_RC_ParameterNotSupported;
        break;

    default:
        msg.id = PTP_RC_ParameterNotSupported;
    }

    if (!ok)
        msg.id = PTP_RC_GeneralError;
    /* free before answering: the host may send the next command at once */
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    c->send_resp(c->handle, &msg);
    return 0;
}

/* ---- start ---- */

/* one round every 500 ms, start.c */
void usb_step(uint32_t round)
{
    static uint32_t manager;

    uint32_t now = ptp_command_manager;
    if (now && now != manager)
    {
        if (!dma)
            dma = _alloc_dma_memory(BUF_BYTES);
        /* 0 = new, 0x13 = replaced an older entry; both are success */
        if (dma)
        {
            uint32_t r = ptp_register_handler(PTP_OC_CHDK, (void *) usb_operation, 0);
            if (r == 0 || r == 0x13)
            {
                manager = now;
                registered++;
            }
        }
    }

    /* the card needs some time after power-on; give up after 30 s. The buffer is
     * shared with the USB operation. */
    if (registered && !log_state && round >= 6
        && !__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE))
    {
        if (write_log())
            log_state = 1;
        else if (round > 60)
            log_state = 2;
        __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
    }
}

/** \file
* PTP handlers to extend Magic Lantern to the USB port.
*
* These handlers are registered to allow Magic Lantern to interact with
* a PTP client on the USB port.
*/

#include "dryos.h"
#include "ptp.h"
#include "ptp-chdk.h"
#include "tasks.h"
#include "menu.h"
#include "bmp.h"
#include "property.h"
#include "lens.h"

/* PTP handlers run while the camera is in PC connection mode. fio_malloc
 * uses MEM_TEMPORARY, which sends buffers >= 64 KiB to shoot_malloc, and
 * on R6 1.9.0 holding shoot memory here gives ERR70 (128 KiB DownloadFile
 * buffer, 200 KB GetMemory). Without MEM_TEMPORARY, buffers below
 * shoot_malloc's preferred minimum (512 KiB) come from AllocateMemory. */
#undef fio_malloc
#define fio_malloc(len) __mem_malloc(len, MEM_DMA, __FILE__, __LINE__)

/* if this is defined, any memory read will read processor cache. hacker's toolbox. keep fingers off. */
//#define PTP_CACHE_ACCESS

/* access master processor memories instead of local (slave) */
#if defined(CONFIG_7D)
//#define PTP_7D_MASTER_ACCESS
#endif

#if defined(CONFIG_GDBSTUB)
#include "gdb.h"
extern uint32_t gdb_recv_buffer_length;
extern uint32_t gdb_send_buffer_length;
extern uint8_t gdb_recv_buffer[];
extern uint8_t gdb_send_buffer[];
extern void gdb_recv_callback(uint32_t);
extern void gdb_send_callback();
#endif


#if defined(PTP_7D_MASTER_ACCESS)
/* these can read any address in master, but if it is RAM, it is always in uncacheable.
   this means, we can not read the first 8k at 0x00000000 as this is cacheable only and not mirrored at 0x40000000
*/
uint32_t BulkOutIPCTransfer(int type, uint8_t *buffer, int length, uint32_t master_addr, void (*cb)(uint32_t, uint32_t, uint32_t), uint32_t cb_parm);
uint32_t BulkInIPCTransfer(int type, uint8_t *buffer, int length, uint32_t master_addr, void (*cb)(uint32_t, uint32_t, uint32_t), uint32_t cb_parm);

void ptp_bulk_cb(uint32_t *parm, uint32_t address, uint32_t length)
{
    *parm = 0;
}
#endif


/* want to access cache memory? */
#if defined(PTP_CACHE_ACCESS)
#include "cache_hacks.h"

uint32_t ptp_get_cache(uint32_t segment, uint32_t index, uint32_t word, uint32_t type, uint32_t want_tag)
{
    uint32_t tag = 0;
    uint32_t data = 0;

    cache_get_content(segment, index, word, type, &tag, &data);

    if(want_tag)
    {
        return tag;
    }
    else
    {
        return data;
    }
}
#endif

/* Data phases.
 *
 * Host -> camera: a handler must take the whole data phase before it
 * answers. On R6 1.9.0 Canon's send_resp (0xE029FC50) asserts when host
 * data is still pending (Communication::OperTrns.c:751, ERR70; seen with
 * libgphoto2's CHDK ExecuteScript), and with CONFIG_PTP_RECV_ONCE the
 * data must come in one recv_data() call (a partial one asserts at
 * OperTrns.c:701). So every path that answers without using the host data
 * receives it first with ptp_chdk_drop_data().
 *
 * get_data_size() is called once per transaction, and only by sub-ops
 * that carry host data in the CHDK protocol: Canon's transport waits up
 * to 5 s for a data phase there (0xE029FF3E), so calling it for a sub-op
 * without one would only stall. All such CHDK sub-ops are handled below;
 * the others have no host data.
 *
 * Camera -> host: once the first part has announced the total size, the
 * handler sends that many bytes (DownloadFile pads a short read), so the
 * host is never left waiting for the rest. Error paths that send nothing
 * just answer. */

/* Buffer for camera -> host parts: BUF_SIZE (or less, if want is
 * smaller), else the largest power of two that can be had, down to
 * PTP_PART_MIN. The DMA pool can be fragmented while it still has plenty
 * free (R6: Canon's AllocateMemory, largest region 2 MB -> 34 KB after
 * a few hundred LCD <-> EVF switches, 3.2 MB free); smaller parts only
 * cost speed. Parts stay multiples of the USB packet size (512), the
 * last one apart. */
#define PTP_PART_MIN (4 * 1024)

static void *ptp_part_alloc(uint32_t want, uint32_t *got)
{
    uint32_t n = (want < BUF_SIZE) ? want : BUF_SIZE;
    while (1)
    {
        void *buf = fio_malloc(n);
        if (buf)
        {
            *got = n;
            return buf;
        }
        if (n <= PTP_PART_MIN)
            return NULL;
        uint32_t p = PTP_PART_MIN;
        while (p * 2 < n)
            p *= 2;
        n = p;
    }
}

/* Receive and discard size bytes of host data (size from get_data_size,
 * or what is left of it). */
static void ptp_chdk_drop_data(struct ptp_context *context, int size)
{
    if (size <= 0)
        return;

#ifdef CONFIG_PTP_RECV_ONCE
    /* one call for the whole data phase; if even that buffer can't be
     * had, there is nothing left to do (the response may then assert) */
    char *buf = fio_malloc(size);
    if (buf)
    {
        recv_ptp_data(context, buf, size);
        fio_free(buf);
    }
#else
    static char scrap[512];
    int chunk = (size < BUF_SIZE) ? size : BUF_SIZE;
    char *buf = fio_malloc(chunk);
    char *dst = buf ? buf : scrap;
    if (!buf)
        chunk = sizeof(scrap);

    while (size > 0)
    {
        int n = (size < chunk) ? size : chunk;
        recv_ptp_data(context, dst, n);
        size -= n;
    }

    if (buf)
        fio_free(buf);
#endif
}

/* GetMemory: n bytes from address into buf */
static void ptp_chdk_read_mem(uint8_t *buf, uint32_t address, uint32_t n)
{
    uint32_t pos = 0;
    while ( pos < n )
    {
        if ( (n - pos) >= 4 )
        {
#if defined(PTP_CACHE_ACCESS)
            uint32_t tag = ptp_get_cache((address >> 16) & 3, (address & 0x7E0) >> 5, (address & 0x1C) >> 2, 0, 1);

            if((tag & 0x10) == 0)
            {
                ((uint32_t*)buf)[pos/4] = 0xEEEEEEEE;
            }
            else
            {
                ((uint32_t*)buf)[pos/4] = ptp_get_cache((address >> 16) & 3, (address & 0x7E0) >> 5, (address & 0x1C) >> 2, 0, (address >> 20) & 1);
            }
#else
            ((uint32_t*)buf)[pos / 4] = *((uint32_t*)(address));
#endif
            address += 4;
            pos += 4;
        }
        else
        {
            buf[pos] = *((uint8_t*)(address));
            pos++;
            address++;
        }
    }
}


PTP_HANDLER( PTP_OC_CHDK, 0 )
{
    struct ptp_msg msg =
    {
        .id          = PTP_RC_OK,
        .session     = session,
        .transaction = transaction,
        .param_count = 4,
        .param       = { 1, 2, 0xdeadbeef, 3 },
    };

    static int temp_data_kind = 0; // 0: nothing, 1: ascii string, 2: lua object
    static int temp_data_extra; // size (ascii string) or type (lua object)

    static union {
        char *str;
    } temp_data;

    uint32_t address = param2;
    uint32_t length = param3;
    uint8_t *buf = NULL;
#if defined(PTP_7D_MASTER_ACCESS)
    uint32_t ret = 0;
#endif

    // handle command
    switch ( param1 )
    {

        case PTP_CHDK_Version:
            msg.param_count = 2;
            msg.param[0] = PTP_CHDK_VERSION_MAJOR;
            msg.param[1] = PTP_CHDK_VERSION_MINOR;
    #if defined(CONFIG_DIGIC_V) && !defined(CONFIG_5D3)
            //~ unlock camera UI once ptpcam connects
            ptpPropSetUILock(0, 2);
    #endif
            break;



        /* camera -> host: length bytes from address */
        case PTP_CHDK_GetMemory:
            {
                if ( length == 0 || length > 0x7FFFFFFF )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

#if defined(PTP_7D_MASTER_ACCESS)
                buf = fio_malloc(length);

                if ( !buf )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                memset(buf, 0xEE, length);

                volatile uint32_t wait = 1;
                while((ret = BulkInIPCTransfer(0, buf, length, address, &ptp_bulk_cb, &wait)))
                {
                    msleep(100);
                }

                while(wait)
                {
                    msleep(100);
                }

                if ( !send_ptp_data(context, (char *) buf, length) )
                {
                    msg.id = PTP_RC_GeneralError;
                }

                fio_free(buf);
#else
                /* through one buffer of at most BUF_SIZE, sent part by
                 * part: no allocation of the whole length, which could
                 * reach shoot_malloc (ERR70 in PC connection mode, R6) */
                uint32_t chunk = 0;
                buf = ptp_part_alloc(length, &chunk);

                if ( !buf )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                uint32_t pos = 0;
                int total = length;
                while ( pos < length )
                {
                    uint32_t n = (length - pos < chunk) ? length - pos : chunk;
                    ptp_chdk_read_mem(buf, address + pos, n);
                    if ( ptp_send_part(context, buf, n, total) )
                    {
                        msg.id = PTP_RC_GeneralError;
                        break;
                    }
                    total = 0;
                    pos += n;
                }

                fio_free(buf);
#endif
            }
            break;

        /* host -> camera: data phase of exactly length bytes, to address */
        case PTP_CHDK_SetMemory:
            {
                int size = context->get_data_size(context->handle);

                if ( length < 1 || size != (int) length )
                {
                    ptp_chdk_drop_data(context, size);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

#if defined(PTP_7D_MASTER_ACCESS)
                buf = fio_malloc( length );

                if ( !buf )
                {
                    ptp_chdk_drop_data(context, size);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                if ( !recv_ptp_data(context, (char *) buf, length) )
                {
                    msg.id = PTP_RC_GeneralError;
                    fio_free(buf);
                    break;
                }

                volatile uint32_t wait = 1;

                while((ret = BulkOutIPCTransfer(0, buf, length, address, &ptp_bulk_cb, &wait)))
                {
                    msleep(100);
                }

                while(wait)
                {
                    msleep(100);
                }
                fio_free(buf);
#else
                if ( !recv_ptp_data(context, (char *) address, length) )
                {
                    msg.id = PTP_RC_GeneralError;
                }
#endif
            }
            break;

#ifdef CONFIG_GDBSTUB // Automatically defined by Make if CONFIG_GDB = y
        /* host -> camera: gdb packet into gdb_recv_buffer */
        case PTP_CHDK_GDBStub_Download:
            {
                int size = context->get_data_size(context->handle);

                if ( size <= 0 || size > GDB_TRANSMIT_BUFFER_SIZE )
                {
                    ptp_chdk_drop_data(context, size);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                /* buffer not processed yet */
                while(gdb_recv_buffer_length != 0)
                {
                    msleep(1);
                }

                if ( !recv_ptp_data(context, (char*)gdb_recv_buffer, size) )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                /* mark as filled */
                gdb_recv_callback(size);
            }
            break;

        /* camera -> host */
        case PTP_CHDK_GDBStub_Upload:
            {
                /* buffer not filled yet */
                if(gdb_send_buffer_length == 0)
                {
                    char dummy = 0;

                    if (!send_ptp_data(context, &dummy, 1) )
                    {
                        msg.id = PTP_RC_GeneralError;
                    }
                }
                else
                {
                    if (!send_ptp_data(context, (char*)gdb_send_buffer, gdb_send_buffer_length) )
                    {
                        msg.id = PTP_RC_GeneralError;
                    }

                    /* mark as free again */
                    gdb_send_callback();
                }
            }
            break;

#endif

        /* host -> camera: function pointer and up to 6 (7D master: 2)
         * arguments, 32 bit each */
        case PTP_CHDK_CallFunction:
            {
                uint32_t ret = 0;
                int size = context->get_data_size(context->handle);
                uint32_t *args = NULL;

                if ( size >= 4 && size <= 7 * 4 && (size & 3) == 0 )
                {
                    args = fio_malloc(size);
                }

                if ( !args )
                {
                    ptp_chdk_drop_data(context, size);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                if ( !recv_ptp_data(context, (char *)args, size) )
                {
                    fio_free(args);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                /* call with the DMA block already given back: what the
                 * function allocates (Canon's handlers, __mem_malloc) is
                 * not placed after a block freed right after it */
                uint32_t a[7];
                memcpy(a, args, size);
                fio_free(args);
                args = a;

                #if defined(PTP_7D_MASTER_ACCESS)
                switch((size/4) - 1)
                {
                case 0:
                    ret = ml_rpc_call(args[0], 0, 0);
                    break;
                case 1:
                    ret = ml_rpc_call(args[0], args[1], 0);
                    break;
                case 2:
                    ret = ml_rpc_call(args[0], args[1], args[2]);
                    break;
                default:
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                #else
                switch((size/4) - 1)
                {
                case 0:
                    ret = ((uint32_t (*)())args[0])();
                    break;
                case 1:
                    ret = ((uint32_t (*)(int))args[0])(args[1]);
                    break;
                case 2:
                    ret = ((uint32_t (*)(int,int))args[0])(args[1],args[2]);
                    break;
                case 3:
                    ret = ((uint32_t (*)(int,int,int))args[0])(args[1],args[2],args[3]);
                    break;
                case 4:
                    ret = ((uint32_t (*)(int,int,int,int))args[0])(args[1],args[2],args[3],args[4]);
                    break;
                case 5:
                    ret = ((uint32_t (*)(int,int,int,int,int))args[0])(args[1],args[2],args[3],args[4],args[5]);
                    break;
                case 6:
                    ret = ((uint32_t (*)(int,int,int,int,int,int))args[0])(args[1],args[2],args[3],args[4],args[5],args[6]);
                    break;
                }
                #endif

                if ( msg.id == PTP_RC_OK )
                {
                    msg.param_count = 1;
                    msg.param[0] = ret;
                }
            }
            break;

        case PTP_CHDK_TempData:
            if ( param2 & PTP_CHDK_TD_DOWNLOAD )
            {
                /* camera -> host */
                const char *s = NULL;
                size_t l = 0;

                if ( temp_data_kind == 0 )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                if ( temp_data_kind == 1 )
                {
                    s = temp_data.str;
                    l = temp_data_extra;
                }
                else
                {
                    s = 0;
                    //~ s = lua_tolstring(get_lua_thread(temp_data.lua_state),1,&l);
                }

                if ( !send_ptp_data(context,s,l) )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
            }
            else if ( !(param2 & PTP_CHDK_TD_CLEAR) )
            {
                /* host -> camera: the data to keep */
                if ( temp_data_kind == 1 )
                {
                    fio_free(temp_data.str);
                } else if ( temp_data_kind == 2 )
                {
                    //~ lua_close(temp_data.lua_state);
                }
                temp_data_kind = 0;

                int size = context->get_data_size(context->handle);
                if ( size <= 0 )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                temp_data.str = (char *) fio_malloc(size);
                if ( temp_data.str == NULL )
                {
                    ptp_chdk_drop_data(context, size);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                if ( !recv_ptp_data(context,temp_data.str,size) )
                {
                    fio_free(temp_data.str);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                temp_data_extra = size;
                temp_data_kind = 1;
            }
            if ( param2 & PTP_CHDK_TD_CLEAR )
            {
                if ( temp_data_kind == 1 )
                {
                    fio_free(temp_data.str);
                }
                else if ( temp_data_kind == 2 )
                {
                    //~ lua_close(temp_data.lua_state);
                }
                temp_data_kind = 0;
            }
            break;

        /* host -> camera: u32 name length, name, file contents */
        case PTP_CHDK_UploadFile:
            {
                FILE *f;
                int s,fn_len;
                char *fn;

                s = context->get_data_size(context->handle);

#ifdef CONFIG_PTP_RECV_ONCE
                /* receive the whole data phase at once */
                char *all = (s >= 4) ? (char *) fio_malloc(s) : NULL;
                if ( all == NULL )
                {
                    ptp_chdk_drop_data(context, s);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                if ( !recv_ptp_data(context, all, s) )
                {
                    fio_free(all);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                memcpy(&fn_len, all, 4);
                if ( fn_len <= 0 || fn_len > s - 4 )
                {
                    fio_free(all);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                fn = (char *) fio_malloc(fn_len+1);
                if ( fn == NULL )
                {
                    fio_free(all);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                memcpy(fn, all + 4, fn_len);
                fn[fn_len] = '\0';
                s -= 4 + fn_len;

                FIO_RemoveFile(fn);
                f = FIO_CreateFile(fn);
                fio_free(fn);
                if (!f)
                {
                    fio_free(all);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                if ( s > 0 && FIO_WriteFile(f, all + 4 + fn_len, s) != s )
                    msg.id = PTP_RC_GeneralError;
                FIO_CloseFile(f);
                fio_free(all);
                break;
#else
                /* in parts; every early exit takes what is left of the
                 * data phase first */
                if ( s < 4 )
                {
                    ptp_chdk_drop_data(context, s);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                recv_ptp_data(context,(char *) &fn_len,4);
                s -= 4;

                if ( fn_len <= 0 || fn_len > s )
                {
                    ptp_chdk_drop_data(context, s);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                fn = (char *) fio_malloc(fn_len+1);
                if ( fn == NULL )
                {
                    ptp_chdk_drop_data(context, s);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                fn[fn_len] = '\0';

                recv_ptp_data(context,fn,fn_len);
                s -= fn_len;

                FIO_RemoveFile(fn);
                f = FIO_CreateFile(fn);
                fio_free(fn);
                if (!f)
                {
                    ptp_chdk_drop_data(context, s);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                buf = (uint8_t *) fio_malloc(BUF_SIZE);
                if ( buf == NULL )
                {
                    FIO_CloseFile(f);
                    ptp_chdk_drop_data(context, s);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }
                while ( s > 0 )
                {
                    int n = ( s >= BUF_SIZE ) ? BUF_SIZE : s;
                    recv_ptp_data(context,(char *) buf,n);
                    /* a write error doesn't stop the data phase */
                    if ( FIO_WriteFile(f, buf, n) != n )
                        msg.id = PTP_RC_GeneralError;
                    s -= n;
                }

                FIO_CloseFile(f);

                fio_free(buf);
                break;
#endif
            }

        /* camera -> host: the file named by the last TempData upload */
        case PTP_CHDK_DownloadFile:
            {
                FILE *f;
                int total, left, read_ok = 1;
                uint32_t s;

                if ( temp_data_kind != 1 )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                char fn[101];
                if (temp_data_extra > 100)
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                memcpy(fn,temp_data.str,temp_data_extra);
                fn[temp_data_extra] = '\0';

                fio_free(temp_data.str);
                temp_data_kind = 0;

                /* sizes are sent as int: 2 GiB or more can't be */
                if( FIO_GetFileSize( fn, &s ) != 0 || s > 0x7FFFFFFF )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                f = FIO_OpenFile(fn, 0);
                if ( f == NULL )
                {
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                uint32_t part = 0;
                buf = (uint8_t *) ptp_part_alloc(s ? s : 4, &part);
                if ( buf == NULL )
                {
                    FIO_CloseFile(f);
                    msg.id = PTP_RC_GeneralError;
                    break;
                }

                /* the first part announces s bytes: send all of them; if
                 * the file reads short, the rest is zeros and the answer
                 * an error */
                total = s;
                left = s;
                while ( left > 0 )
                {
                    int n = (left < (int) part) ? left : (int) part;
                    int r = read_ok ? FIO_ReadFile(f, buf, n) : 0;
                    if ( r <= 0 || r > n )
                    {
                        read_ok = 0;
                        memset(buf, 0, n);
                        r = n;
                        msg.id = PTP_RC_GeneralError;
                    }
                    // cannot use send_ptp_data here
                    if ( ptp_send_part(context,buf,r,total) )
                    {
                        msg.id = PTP_RC_GeneralError;
                        break;
                    }
                    total = 0;
                    left -= r;
                }
                FIO_CloseFile(f);
                fio_free(buf);

                if ( msg.id == PTP_RC_OK )
                {
                    msg.param_count = 1;
                    msg.param[0] = s;
                }

                break;
            }
            break;

        /* No script engine. ExecuteScript and WriteScriptMsg always
         * carry host data (the script, the message): take it, then answer
         * as CHDK does without that support. */
        case PTP_CHDK_ExecuteScript:
            ptp_chdk_drop_data(context, context->get_data_size(context->handle));
            msg.param_count = 0;
            msg.id = PTP_RC_ParameterNotSupported;  /* language not supported */
            break;

        case PTP_CHDK_WriteScriptMsg:
            ptp_chdk_drop_data(context, context->get_data_size(context->handle));
            msg.param_count = 1;
            msg.param[0] = PTP_CHDK_S_MSGSTATUS_NOTRUN;
            break;

        case PTP_CHDK_ScriptSupport:    /* no PTP_CHDK_SCRIPT_SUPPORT_LUA */
        case PTP_CHDK_ScriptStatus:     /* nothing running, no message */
            msg.param_count = 1;
            msg.param[0] = 0;
            break;

        /* camera -> host: no message (type NONE), with the 1 zero byte the
         * protocol sends for an empty message */
        case PTP_CHDK_ReadScriptMsg:
            {
                char zero = 0;
                msg.param_count = 4;
                msg.param[0] = PTP_CHDK_S_MSGTYPE_NONE;
                msg.param[1] = 0;
                msg.param[2] = 0;
                msg.param[3] = 0;
                if ( !send_ptp_data(context, &zero, 1) )
                {
                    msg.id = PTP_RC_GeneralError;
                }
            }
            break;

        /* every CHDK sub-op with host data is handled above */
        default:
            msg.id = PTP_RC_ParameterNotSupported;
            break;
    }

    context->send_resp( context->handle, &msg );

    return 0;
}

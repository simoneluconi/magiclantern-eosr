/* PC test of crm_names.h with a fake card. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "../crm_names.h"

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* card B: root RAW_nnnn.{CRM,TXT,R6M} and MVI_nnnn.TXT */
static uint8_t root[3][CRM_TAKE_MAX + 1], mvi_txt[CRM_TAKE_MAX + 1];
static int lookups;
static void clear(void) { memset(root, 0, sizeof(root)); memset(mvi_txt, 0, sizeof(mvi_txt)); }

static int num4(const char *p)
{
    for (int i = 0; i < 4; i++) if (p[i] < '0' || p[i] > '9') return -1;
    return (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + (p[3] - '0');
}
static int fake_exists(const char *path, void *ctx)
{
    (void)ctx;
    lookups++;
    if (path[0] != 'B' || strlen(path) != 15) return 0;
    int n = num4(path + 7);
    if (n < 0) return 0;
    if (!strncmp(path, "B:/RAW_", 7))
    {
        static const char *const ext[3] = { "CRM", "TXT", "R6M" };
        for (int k = 0; k < 3; k++) if (!strcmp(path + 12, ext[k])) return root[k][n];
    }
    if (!strncmp(path, "B:/MVI_", 7) && !strcmp(path + 11, ".TXT")) return mvi_txt[n];
    return 0;
}

int main(void)
{
    char p[CRM_PATH_MAX];
    crm_root_name(p, 'A', 42, "TXT");
    CHECK(!strcmp(p, "A:/RAW_0042.TXT"));
    crm_dcim_name(p, 'B', 7);
    CHECK(!strcmp(p, "B:/DCIM/100CANON/MVI_0007.CRM"));
    crm_dcim_log_name(p, 'B', 9999);
    CHECK(!strcmp(p, "B:/MVI_9999.TXT"));

    /* card root */
    clear();
    CHECK(crm_root_free('B', 1, fake_exists, 0) == 1);
    for (int i = 1; i <= 5; i++) root[0][i] = 1;
    CHECK(crm_root_free('B', 1, fake_exists, 0) == 6);
    root[1][6] = 1;                                         /* only the log of 6 left */
    CHECK(crm_root_free('B', 1, fake_exists, 0) == 7);
    root[1][6] = 0; root[2][7] = 1;                         /* an R6M take after a hole */
    CHECK(crm_root_free('B', 0, fake_exists, 0) == 6);
    clear();
    for (int i = 1; i <= 3; i++) root[0][i] = 1;
    for (int i = 5; i <= 9; i++) root[0][i] = 1;
    CHECK(crm_root_free('B', 1, fake_exists, 0) == 4);      /* the search stops at the first hole it meets */
    CHECK(crm_root_free('B', 5, fake_exists, 0) == 10);     /* later takes: next free after the last */
    clear();
    for (int i = 1; i <= 1000; i++) root[0][i] = 1;
    lookups = 0;
    CHECK(crm_root_free('B', 1, fake_exists, 0) == 1001);
    CHECK(lookups < 200);                                   /* not one lookup per take */
    clear();
    root[0][9999] = 1; root[0][1] = 1; root[0][2] = 1;
    CHECK(crm_root_free('B', 9999, fake_exists, 0) == 3);   /* wraps to the deleted numbers */
    for (int i = 1; i <= 9999; i++) root[i % 3][i] = 1;
    CHECK(crm_root_free('B', 1, fake_exists, 0) == 0);      /* card full of takes */
    CHECK(crm_root_free('B', 5000, fake_exists, 0) == 0);

    /* DCIM numbers */
    CHECK(crm_dcim_number("IMG_0123.CR3") == 123);
    CHECK(crm_dcim_number("MVI_0042.MP4") == 42);
    CHECK(crm_dcim_number("_MG_0007.JPG") == 7);
    CHECK(crm_dcim_number("MVI_9999.CRM") == 9999);
    CHECK(crm_dcim_number("IMG_0000.JPG") == 0);
    CHECK(crm_dcim_number("img_0001.jpg") == 0);
    CHECK(crm_dcim_number("IMG_12A4.JPG") == 0);
    CHECK(crm_dcim_number("IMG_0001") == 0);
    CHECK(crm_dcim_number("IMG_0001.") == 0);
    CHECK(crm_dcim_number("IMG_00012.JPG") == 0);
    CHECK(crm_dcim_number("CANONMSC") == 0);
    CHECK(crm_dcim_number("") == 0);

    /* DCIM pick */
    uint8_t used[CRM_USED_BYTES];
    clear(); memset(used, 0, sizeof(used));
    CHECK(crm_dcim_pick(used, 'B', fake_exists, 0) == 1);
    for (uint32_t i = 1; i <= 10; i++) crm_used_mark(used, i);
    CHECK(crm_dcim_pick(used, 'B', fake_exists, 0) == 11);
    mvi_txt[11] = 1;                                        /* a log left by a take since deleted */
    CHECK(crm_dcim_pick(used, 'B', fake_exists, 0) == 12);
    clear(); memset(used, 0, sizeof(used));
    crm_used_mark(used, 9999); crm_used_mark(used, 1);
    mvi_txt[2] = 1;
    CHECK(crm_dcim_pick(used, 'B', fake_exists, 0) == 3);   /* after 9999: lowest free */
    crm_used_mark(used, 0); crm_used_mark(used, 10000);     /* out of range: ignored */
    CHECK(!crm_used_has(used, 0) && !crm_used_has(used, 10000));
    memset(used, 0xFF, sizeof(used));
    CHECK(crm_dcim_pick(used, 'B', fake_exists, 0) == 0);

    printf("test_names: %d failures\n", failures);
    return failures != 0;
}

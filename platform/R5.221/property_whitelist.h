#ifndef _property_whitelist_h_
#define _property_whitelist_h_

#include "property.h"

// See platform/R6.190/property_whitelist.h for how these lists work.

// deny reads / do not register property handlers for these (as on the R6)
const uint32_t prop_handler_deny[] =
{
    PROP_MVR_REC_START,
    PROP_LV_AFFRAME
};

// This port never writes camera settings. The list needs an entry; 0 is no property Canon changes.
const uint32_t prop_write_allow[] =
{
    0
};

#endif

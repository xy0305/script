#ifndef PAIDROOM_OFFSETS_H
#define PAIDROOM_OFFSETS_H
typedef enum { AOT_PATCH_FALSE = 0, AOT_PATCH_TRUE = 1, AOT_PATCH_NOP = 2 } aot_patch_kind_t;
typedef struct { const char *name; unsigned int rva; aot_patch_kind_t kind; } aot_patch_t;
static const aot_patch_t g_aot_patches[] = {
    { "_needPay", 0x00591114u, AOT_PATCH_FALSE },
    { "n3edPay", 0x000602e0u, AOT_PATCH_FALSE },
    { "isPreviewExpired", 0x008195acu, AOT_PATCH_FALSE },
    { "isPreviewFinishedFor", 0x00591298u, AOT_PATCH_FALSE },
    { "isPreviewingFor", 0x0059156cu, AOT_PATCH_TRUE },
    { "_updatePreviewCountdown", 0x00819334u, AOT_PATCH_NOP },
    { "_startPreviewTimer", 0x008191ccu, AOT_PATCH_NOP },
};
#endif

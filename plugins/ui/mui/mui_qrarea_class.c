/* Selecta_QrArea (I1544f): MUI_CreateCustomClass on Area. Draw paints a white field with the QR modules in black (RectFill), quiet
 * zone 4 modules, module = floor(min(w,h) / (n + 8)), at least 2 px, centred. Pens come from ObtainBestPenA per draw (canvas pattern). */
#include "mui_qrarea_class.h"

#include "qrcodegen.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <clib/alib_protos.h>
#include <clib/muimaster_protos.h>
#include <inline/macros.h>
#include <proto/exec.h>
#include "mui_gfxbase.h"
#include <proto/intuition.h>
#include <proto/muimaster.h>

extern struct Library* MUIMasterBase;

typedef struct qra_data {
    uint8_t* qr; /* qrcodegen_BUFFER_LEN_MAX bytes when set, else NULL */
    char* url;
    int n;
} qra_data;

static struct MUI_CustomClass* g_class;

static ULONG qra_new(struct IClass* cl, Object* obj, Msg msg) {
    obj = (Object*)DoSuperMethodA(cl, obj, msg);
    if (obj != NULL) {
        memset(INST_DATA(cl, obj), 0, sizeof(qra_data));
    }
    return (ULONG)obj;
}

static ULONG qra_dispose(struct IClass* cl, Object* obj, Msg msg) {
    qra_data* d = INST_DATA(cl, obj);
    free(d->qr);
    free(d->url);
    return DoSuperMethodA(cl, obj, msg);
}

static ULONG qra_askminmax(struct IClass* cl, Object* obj, struct MUIP_AskMinMax* msg) {
    qra_data* d = INST_DATA(cl, obj);
    LONG cells = d->n > 0 ? d->n + 8 : 29; /* version 1 plus quiet zone until the first URL */
    DoSuperMethodA(cl, obj, (Msg)msg);
    msg->MinMaxInfo->MinWidth += cells * 2; /* two pixels a module is the least a phone reads */
    msg->MinMaxInfo->DefWidth += cells * 4;
    msg->MinMaxInfo->MaxWidth += MUI_MAXMAX;
    msg->MinMaxInfo->MinHeight += cells * 2;
    msg->MinMaxInfo->DefHeight += cells * 4;
    msg->MinMaxInfo->MaxHeight += MUI_MAXMAX;
    return 0;
}

static ULONG qra_draw(struct IClass* cl, Object* obj, struct MUIP_Draw* msg) {
    qra_data* d = INST_DATA(cl, obj);
    struct ColorMap* cm;
    struct RastPort* rp;
    LONG white, black, w, h, mod, side, x0, y0, x, y;
    DoSuperMethodA(cl, obj, (Msg)msg);
    if ((msg->flags & MADF_DRAWOBJECT) == 0 || d->qr == NULL || d->n <= 0) {
        return 0;
    }
    w = _mwidth(obj);
    h = _mheight(obj);
    mod = (w < h ? w : h) / (d->n + 8);
    if (mod < 2) {
        mod = 2; /* shortcut: AskMinMax keeps the area at 2 px a module, a smaller window clips; raise if a small window must still scan */
    }
    side = (LONG)(d->n + 8) * mod;
    cm = _screen(obj)->ViewPort.ColorMap;
    rp = _rp(obj);
    white = ObtainBestPenA(cm, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, NULL);
    black = ObtainBestPenA(cm, 0u, 0u, 0u, NULL);
    if (white >= 0 && black >= 0) {
        x0 = _mleft(obj) + (w - side) / 2;
        y0 = _mtop(obj) + (h - side) / 2;
        SetAPen(rp, (ULONG)white);
        RectFill(rp, x0, y0, x0 + side - 1, y0 + side - 1);
        SetAPen(rp, (ULONG)black);
        for (y = 0; y < d->n; y++) {
            for (x = 0; x < d->n; x++) {
                if (qrcodegen_getModule(d->qr, (int)x, (int)y)) {
                    LONG px = x0 + (x + 4) * mod, py = y0 + (y + 4) * mod;
                    RectFill(rp, px, py, px + mod - 1, py + mod - 1);
                }
            }
        }
    }
    if (white >= 0) ReleasePen(cm, (ULONG)white);
    if (black >= 0) ReleasePen(cm, (ULONG)black);
    return 0;
}

static ULONG __attribute__((used)) qra_dispatch_c(struct IClass* cl, Object* obj, Msg msg);

extern ULONG qra_dispatch(void);
__asm__(".text\n.even\n.globl _qra_dispatch\n_qra_dispatch:\n"
        "\tmove.l a1,-(sp)\n\tmove.l a2,-(sp)\n\tmove.l a0,-(sp)\n"
        "\tjbsr _qra_dispatch_c\n\tlea 12(sp),sp\n\trts\n");

static ULONG __attribute__((used)) qra_dispatch_c(struct IClass* cl, Object* obj, Msg msg) {
    switch (msg->MethodID) {
    case OM_NEW:
        return qra_new(cl, obj, msg);
    case OM_DISPOSE:
        return qra_dispose(cl, obj, msg);
    case MUIM_AskMinMax:
        return qra_askminmax(cl, obj, (struct MUIP_AskMinMax*)msg);
    case MUIM_Draw:
        return qra_draw(cl, obj, (struct MUIP_Draw*)msg);
    }
    return DoSuperMethodA(cl, obj, msg);
}

Object* mui_qrarea_new(void) {
    if (g_class == NULL) {
        g_class = MUI_CreateCustomClass(NULL, (char*)MUIC_Area, NULL, sizeof(qra_data), (APTR)(uintptr_t)qra_dispatch);
    }
    return g_class == NULL ? NULL : NewObject(g_class->mcc_Class, NULL, MUIA_FillArea, FALSE, MUIA_ShowMe, FALSE, TAG_DONE);
}

int mui_qrarea_set(Object* obj, const char* url) {
    qra_data* d;
    uint8_t tmp[qrcodegen_BUFFER_LEN_MAX];
    if (obj == NULL || g_class == NULL) {
        return 0;
    }
    d = INST_DATA(g_class->mcc_Class, obj);
    if (url == NULL || url[0] == '\0') {
        d->n = 0;
        return 0;
    }
    if (d->url != NULL && d->n > 0 && strcmp(d->url, url) == 0) {
        return d->n; /* unchanged: no encode, no redraw */
    }
    if (d->qr == NULL) {
        d->qr = malloc(qrcodegen_BUFFER_LEN_MAX);
    }
    if (d->qr == NULL || !qrcodegen_encodeText(url, tmp, d->qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                                              qrcodegen_Mask_AUTO, true)) {
        d->n = 0;
        return 0;
    }
    free(d->url);
    d->url = strdup(url);
    d->n = qrcodegen_getSize(d->qr);
    MUI_Redraw(obj, MADF_DRAWOBJECT);
    return d->n;
}

void mui_qrarea_class_free(void) {
    if (g_class != NULL) {
        MUI_DeleteCustomClass(g_class);
        g_class = NULL;
    }
}

/* Jam join QR: see jam_qr.h. */
#include "jam_qr.h"

#include "qrcodegen.h"

int sel_jam_qr(const char* text, unsigned char* qr) {
    unsigned char tmp[SEL_JAM_QR_BUFFER];
    if (text == 0 || *text == '\0' ||
        !qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX,
                              qrcodegen_Mask_AUTO, true)) {
        return 0;
    }
    return qrcodegen_getSize(qr);
}

int sel_jam_qr_dark(const unsigned char* qr, int x, int y) {
    return qrcodegen_getModule(qr, x, y) ? 1 : 0;
}

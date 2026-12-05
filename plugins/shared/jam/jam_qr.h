/* Jam join QR (I1544d, I1544g; design thoughts/shared/designs/2026-12-05-i1543-jam-party.md section 7, row "Join info").
 * One encode path for every UI that draws the join QR (desktop bitmap, text UI half blocks or console cells): nayuki
 * qrcodegen (third_party/qrcodegen, MIT), ECC medium boosted, smallest version. C89, no OS headers. */
#ifndef SEL_JAM_QR_H
#define SEL_JAM_QR_H

#define SEL_JAM_QR_BUFFER 3918 /* qrcodegen_BUFFER_LEN_MAX */
/* QR code of `text`. qr must hold SEL_JAM_QR_BUFFER bytes. Returns the side in modules, 0 when the text does not fit. */
int sel_jam_qr(const char* text, unsigned char* qr);
/* 1 when module (x, y) is dark. */
int sel_jam_qr_dark(const unsigned char* qr, int x, int y);

#endif

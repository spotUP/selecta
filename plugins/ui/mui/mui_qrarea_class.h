/* Selecta_QrArea (I1544f, design 2026-12-05-i1543-jam-party section 7): the Jam window's join QR. Amiga only, MUI 3.8.
 * Same encoder as the Mac panel (third_party/qrcodegen, MIT). */
#ifndef MUI_QRAREA_CLASS_H
#define MUI_QRAREA_CLASS_H

#include <exec/types.h>
#include <libraries/mui.h>

/* Creates the class (once) and one QR area; NULL when MUI refuses the class. Starts empty and hidden. */
Object* mui_qrarea_new(void);
/* Encodes `url` and redraws when it differs from the current one; NULL or "" (or text that does not fit) clears it. Returns the
 * QR side in modules, 0 when empty. The caller shows or hides the object (MUIA_ShowMe) on a 0 / non-0 change. */
int mui_qrarea_set(Object* obj, const char* url);
/* Deletes the class; call after the application object is disposed. */
void mui_qrarea_class_free(void);

#endif

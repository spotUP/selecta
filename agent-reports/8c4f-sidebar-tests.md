# 8c4f sidebar tests (agent af2bb794, 2026-12-04)

## dui-sidebar-library (I655 menu-edge pixel check)
Real bug. A song menu opened from the bottom list row overlaps the player bar.
Hover repaint redrew only the transport, so the shadow over the cover and title
block was blended again on each hover and grew darker.
Fix 246a92f94: hover_region_mask grows the panel by the shadow radius before the
region overlap test; hover_paint_region HR_PLAYER calls draw_player_left while
sm_open. Test step 3 now clicks row 3 (alpha) so the Recents order check holds.

## dui-row-text-widths at 900x700
Real layout defect. Five wrapped library chip rows left a 20 px list, so alpha
scrolled out of reach and the click missed.
Fix 5157d0e64: new side_chip_label_mode() uses the existing I669 single chip
label (chevrons) when wrapped chips would leave fewer than 3 list rows. Bitmap
text keeps label mode. 1280x800 keeps wrapped chips. Test logic unchanged
(stale comment updated).

## Results
build14.rc 0. ctest dui-(sidebar-library|row-text-widths|search|gestures): 4/4 PASS.
Not pushed. Johan Mac eye check: sidebar at a short window (900x700) shows the
single chip label with chevrons.

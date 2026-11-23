# I1488f cover overlay sync, crossfade, text fit

Files: plugins/ui/desktop/desktop_ui.c (cover_overlay_text and helpers, hover_repaint, hover_main_painted).

Root causes (by reading; no per-frame live trace was run):
1. Sync: the overlay was gated on art_is_photo(slide.idx), which flips the instant the slide show switches, while the pixels crossfade over 400 ms (ANIM_KEY_SLIDE). Overlay popped on/off against a fading image. Fix: cover_overlay_weight() derives overlay weight from the same tween (photo cur * t + photo prev * (1-t)); scrim and ink alpha scale by it.
2. Jerky crossfade: ANIM_KEY_SLIDE was in no repaint predicate. Live loop repaints only hovered regions or hover_main_painted() tweens, and the idle wake is 1 s, so the 400 ms fade only got frames when something else (playback, visualizer) repainted. Fix: slide tween counts in hover_main_painted (Now Playing page) and adds the detail region to hover_repaint (Now Playing panel).
3. Truncation: title drawn at fixed 24 px, ellipsized at ar.w-2*pad. Fix: overlay_fit_px shrinks 24 (title) / 14 (artist) down to 12 until the text fits; ellipsis only below that. Kept local to the desktop UI because font metrics live there (not a uimodel function).

Unverified: all of it on screen (needs Johan Mac retest on newest build, portrait cover with slide show, "The Great Giana Sisters").

## Build status (final)
Not compiled. Full selecta build stalled at 2506/2522 on the unrelated bbmp_psycle helper; the light syntax-only check of desktop_ui.c stayed queued behind other sessions' jobs and was cancelled. No ctest run. Root causes come from static reading, not a live per-frame trace. First action for the next agent: build desktop_ui.c (-Werror -Wshadow) and run dui-cover-slideshow, then Johan Mac retest.

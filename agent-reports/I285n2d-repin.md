# I285n2d re-pin guard

Ledger text: I285n2d [x] re-pin guard in sel_library_scan_batch (pin batches skip a key a saved file owns by sticker origin); test youtube-repin-local added. Proof: commit de0f4b13 on branch worktree-agent-a37c3b9d527001828, syntax log /private/tmp/claude-501/-Users-spot-Code-MusicPlayer/0fda0ae8-8cc5-47a2-bc0f-97ec166aa2ad/scratchpad/I285n2d-syntax.log (rc=0, scan.c). Test not run (no build).

Design: the engine thread cannot query the db, and every pin (search_pin from cmd_OPEN, queue_insert, SOURCE_PIN) ends in SEL_LIB_REQ_SCAN_BATCH with b.pin=1. The guard sits there, once: origin_owned() in src/library/db/scan.c (stickers_origin index lookup, same shape as meta_origin in user.c) skips the row.

Not done: cmd_OPEN of the online key still plays the online key (no redirect to the local file); only the new online row is prevented. A redirect needs a sync origin lookup on the engine thread or a worker round trip. Ask if wanted.

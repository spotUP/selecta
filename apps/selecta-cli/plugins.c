/* plugins [--lint] [--owner <format>]: lists the static registry; --lint walks every
 * descriptor and fails on unknown or duplicate tags (T5). `--machine <name>` lists what a fake
 * machine (sel_machine_fake) can run, `--stats` prints the registry filter counters (T49). */
#include <selecta/machine.h>
#include <selecta/registry.h>

#include "cli.h"
#include "../../src/core/manifest_dump.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --formats <plugin>: the plugin's SEL_RP_FORMATS list (comma separated ids)
 * as "<plugin>_players=N" and one "player <id>" line each. */
static int formats(const char* plugin, uint32_t count) {
    uint32_t i;
    for (i = 0; i < count; i++) {
        const sel_tag* d = sel_registry_get(i);
        const char* id = (const char*)sel_tag_find(d, SEL_PLUGIN_ID, (uintptr_t) "");
        const sel_tag* hooks;
        const char* list;
        unsigned n = 0;
        if (strcmp(id, plugin) != 0) {
            continue;
        }
        hooks = (const sel_tag*)sel_tag_find(d, SEL_PLUGIN_TAGS, 0);
        list = hooks != NULL ? (const char*)sel_tag_find(hooks, SEL_RP_FORMATS, 0) : NULL;
        if (list == NULL) {
            fprintf(stderr, "plugin %s reports no formats\n", plugin);
            return 1;
        }
        while (*list != '\0') {
            const char* e = strchr(list, ',');
            size_t len = e != NULL ? (size_t)(e - list) : strlen(list);
            n++;
            list += len + (e != NULL ? 1u : 0u);
        }
        printf("%s_players=%u\n", plugin, n);
        list = (const char*)sel_tag_find(hooks, SEL_RP_FORMATS, 0);
        while (*list != '\0') {
            const char* e = strchr(list, ',');
            size_t len = e != NULL ? (size_t)(e - list) : strlen(list);
            printf("player %.*s\n", (int)len, list);
            list += len + (e != NULL ? 1u : 0u);
        }
        return 0;
    }
    fprintf(stderr, "no plugin named %s\n", plugin);
    return 1;
}

/* --manifest-c <out> [hand-split plugin name...]: the registry's descriptors written as generated C (I1193b-M2,
 * src/core/manifest_dump.c). A descriptor that already names a SEL_PLUGIN_MODULE is itself a manifest and is skipped; so is
 * a module whose plugin has a hand-split manifest unit (M3, the names after <out>), whose entry is listed instead. */
static int is_hand_split(const char* origin, const char* const* names, uint32_t n) {
    const char* slash = origin != NULL ? strrchr(origin, '/') : NULL;
    const char* file = slash != NULL ? slash + 1 : origin;
    uint32_t i;
    for (i = 0; file != NULL && i < n; i++) {
        size_t l = strlen(names[i]);
        if (strncmp(file, "sel_", 4) == 0 && strncmp(file + 4, names[i], l) == 0 && file[4 + l] == '.') {
            return 1;
        }
    }
    return 0;
}

static int manifest_c(const char* path, uint32_t count, const char* const* hand, uint32_t hand_n) {
    const sel_tag** descs = (const sel_tag**)calloc(count + 1u, sizeof(*descs));
    const char** modules = (const char**)calloc(count + 1u, sizeof(*modules));
    uint32_t i, n = 0;
    FILE* out;
    int rc;
    if (descs == NULL || modules == NULL) {
        free((void*)descs);
        free((void*)modules);
        return 1;
    }
    for (i = 0; i < count; i++) {
        const sel_tag* d = sel_registry_get(i);
        const char* origin = sel_registry_origin(i);
        const char* slash = origin != NULL ? strrchr(origin, '/') : NULL;
        if (sel_tag_find(d, SEL_PLUGIN_MODULE, 0) != 0 || is_hand_split(origin, hand, hand_n)) {
            continue;
        }
        descs[n] = d;
        modules[n] = origin != NULL && strcmp(origin, "static") != 0 ? (slash != NULL ? slash + 1 : origin) : NULL;
        n++;
    }
    out = fopen(path, "w");
    if (out == NULL) {
        fprintf(stderr, "cannot write %s\n", path);
        rc = 1;
    } else {
        rc = sel_manifest_dump_c_ex(out, descs, modules, n, hand, hand_n) == 0 ? 0 : 1;
        if (fclose(out) != 0) {
            rc = 1;
        }
    }
    free((void*)descs);
    free((void*)modules);
    return rc;
}

int sel_cli_plugins(int argc, char** argv) {
    uint32_t i, n;
    const sel_tag* machine = NULL;
    int stats = 0;
    int a;

    for (a = 0; a < argc; a++) {
        if (strcmp(argv[a], "--machine") == 0 && a + 1 < argc) {
            ++a;
            /* "probe": the machine this runs on, as render/play see it (I1313: real SEL_MACHINE_FREE_RAM) */
            machine = strcmp(argv[a], "probe") == 0 ? sel_cli_probed_machine(sel_host_default())
                                                    : sel_machine_fake(argv[a]);
            if (machine == NULL) {
                fprintf(stderr, "unknown machine %s (a500, a1200, a1200-fpu, a060, probe)\n", argv[a]);
                return 1;
            }
        } else if (strcmp(argv[a], "--stats") == 0) {
            stats = 1;
        }
    }
    n = sel_registry_init_machine(sel_host_default(), machine);
    if (argc > 1 && strcmp(argv[0], "--manifest-c") == 0) {
        return manifest_c(argv[1], n, (const char* const*)argv + 2, (uint32_t)(argc - 2));
    }
    if (argc > 0 && strcmp(argv[0], "--lint") == 0) {
        sel_lint_report r;
        sel_registry_lint(&r);
        printf("plugins=%u unknown_tags=%u duplicate_tags=%u\n", (unsigned)r.plugins,
               (unsigned)r.unknown_tags, (unsigned)r.duplicate_tags);
        return (r.unknown_tags || r.duplicate_tags) ? 1 : 0;
    }
    if (argc > 1 && strcmp(argv[0], "--owner") == 0) {
        const sel_tag* o = sel_registry_format_owner(argv[1]);
        printf("owner=%s\n", o != NULL ? (const char*)sel_tag_find(o, SEL_PLUGIN_ID, (uintptr_t) "?") : "none");
        return 0;
    }
    if (argc > 1 && strcmp(argv[0], "--formats") == 0) {
        return formats(argv[1], n);
    }
    for (i = 0; i < n; i++) {
        const sel_tag* d = sel_registry_get(i);
        if (sel_tag_find(d, SEL_PLUGIN_KIND, 0) == SEL_PLUGIN_KIND_UI && !sel_registry_ui_listed(d)) {
            continue; /* a UI whose system library is absent is registered but not listed (MUI-P1-6) */
        }
        printf("%s kind=%u version=%u origin=%s\n", (const char*)sel_tag_find(d, SEL_PLUGIN_ID, (uintptr_t) "?"),
               (unsigned)sel_tag_find(d, SEL_PLUGIN_KIND, 0),
               (unsigned)sel_tag_find(d, SEL_PLUGIN_VERSION, 0), sel_registry_origin(i));
    }
    if (stats) {
        const sel_registry_stats* st = sel_registry_get_stats();
        printf("registry_total=%u\nfiltered=%u\nhidden_min_cpu=%u\nslow_needs_float=%u\nhidden_needs_fpu=%u\n"
               "hidden_memory=%u\nhidden_chip=%u\ndyn_loaded=%u\ndyn_rejected=%u\nbuiltin_loaded=%u\nbuiltin_missing=%u\nmodule_loads=%u\n"
               "manifest_entries=%u\n",
               (unsigned)st->total, (unsigned)st->filtered, (unsigned)st->hidden_min_cpu,
               (unsigned)st->slow_needs_float, (unsigned)st->hidden_needs_fpu, (unsigned)st->hidden_memory,
               (unsigned)st->hidden_chip, (unsigned)st->dyn_loaded, (unsigned)st->dyn_rejected,
               (unsigned)st->builtin_loaded, (unsigned)st->builtin_missing, (unsigned)st->module_loads,
               (unsigned)st->manifest_entries);
        if (machine != NULL) {
            /* The RAM the memory gate compared against, so a test can assert the gate, not a fixed RAM size. */
            printf("free_ram=%lu\n", (unsigned long)sel_tag_find(machine, SEL_MACHINE_FREE_RAM, 0));
        }
        /* I1313c: why each hidden plugin is off, as the filter decided it, then the line a UI shows. */
        for (i = 0; i < sel_registry_hidden_count(); i++) {
            const sel_registry_hidden* h = sel_registry_hidden_get(i);
            printf("hidden=%s reason=%s needed=%lu available=%lu\nhidden_line=%s\n", h->id,
                   sel_registry_hidden_reason_name(h->reason), (unsigned long)h->needed,
                   (unsigned long)h->available, h->line);
        }
    }
    return 0;
}

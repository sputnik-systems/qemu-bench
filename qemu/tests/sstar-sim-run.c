/*
 * Run an infinity6c SIM2 network on one NV12 frame, without booting a guest.
 * See docs/sigmastar.md for build and input formats.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <glib.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hw/misc/sstar-sim-net.h"

#define GRAPH_OFFSET 0x2000

static bool save_outputs(SstarSimNet *net, const char *dir, GError **err)
{
    g_autoptr(GString) meta = g_string_new("{\"outputs\":[");
    g_autofree char *path = g_build_filename(dir, "metadata.json", NULL);
    int i, j;

    for (i = 0; i < sstar_sim_net_outputs(net); i++) {
        const SstarSimTensor *t = sstar_sim_net_output(net, i);
        g_autofree char *name = g_strdup_printf("output%d.bin", i);
        g_autofree char *file = g_build_filename(dir, name, NULL);
        g_autofree int16_t *data = g_new(int16_t, t->count);
        char scale[G_ASCII_DTOSTR_BUF_SIZE];
        size_t k;

        if (t->bytes != 2 || t->nd != 4) {
            g_set_error(err, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                        "output %d is not NHWC int16", i);
            return false;
        }
        for (k = 0; k < t->count; k++) {
            data[k] = GINT16_TO_LE(t->data[k]);
        }
        if (!g_file_set_contents(file, (const char *)data,
                                 t->count * sizeof(*data), err)) {
            return false;
        }
        g_string_append_printf(meta, "%s{\"file\":\"%s\",\"shape\":[",
                               i ? "," : "", name);
        for (j = 0; j < t->nd; j++) {
            g_string_append_printf(meta, "%s%d", j ? "," : "", t->dim[j]);
        }
        g_string_append_printf(meta, "],\"scale\":%s,\"zero_point\":%d,"
                               "\"stride\":%d,\"dtype\":\"int16\"}",
                               g_ascii_dtostr(scale, sizeof(scale), t->scale),
                               t->zero, t->bytes * t->dim[3]);
    }
    g_string_append(meta, "]}\n");
    return g_file_set_contents(path, meta->str, meta->len, err);
}

int main(int argc, char **argv)
{
    g_autofree char *model = NULL;
    g_autofree char *frame = NULL;
    g_autoptr(GError) err = NULL;
    gsize len, bytes;
    const char *why;
    SstarSimNet *net;
    bool cancel = false;
    int ret = 1;

    if (argc != 4) {
        fprintf(stderr, "usage: %s MODEL.img INPUT.nv12 OUTDIR\n", argv[0]);
        return 2;
    }
    if (!g_file_get_contents(argv[1], &model, &len, &err) ||
        !g_file_get_contents(argv[2], &frame, &bytes, &err)) {
        fprintf(stderr, "%s\n", err->message);
        return 1;
    }
    if (len <= GRAPH_OFFSET || memcmp(model, "SGSI", 4)) {
        fprintf(stderr, "expected an infinity6c SGSI file\n");
        return 1;
    }
    net = sstar_sim_net_new((uint8_t *)model, len, SSTAR_SIM_I6C, &why);
    if (!net) {
        fprintf(stderr, "cannot load %s: %s\n", argv[1], why);
        return 1;
    }
    if (bytes != sstar_sim_net_input_bytes(net)) {
        fprintf(stderr, "expected %zu NV12 bytes, got %zu\n",
                sstar_sim_net_input_bytes(net), bytes);
    } else if (g_mkdir_with_parents(argv[3], 0755)) {
        perror(argv[3]);
    } else {
        sstar_sim_net_run(net, (uint8_t *)frame, &cancel);
        if (save_outputs(net, argv[3], &err)) {
            ret = 0;
        } else {
            fprintf(stderr, "%s\n", err->message);
        }
    }
    sstar_sim_net_free(net);
    return ret;
}

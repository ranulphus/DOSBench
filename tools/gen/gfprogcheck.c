/* gfprogcheck.c - GFORS's programs (src/glbench/gfprog.c) through DOS-GL's own parser and its cards' compilers, on the host
 * (make gfors-progcheck; RetroGPU's sources read, nothing built there): each vertex program for the NV30, NV40, R300
 * and R500, each fragment program for the R300 family (its 64 ALU instructions, four indirections: the X700 and
 * the X1650 Pro), the NV30 and the NV40; the full variants that fail the R300 named (the cards take the cheaper
 * one). 0 when every program fits. */
#include "radeon/r300fp.h"
#include "radeon/r500vs.h"
#include "nvidia/nv40vp.h"
#include "nvidia/nvfp.h"
#include "progparse.h"
#include "gfprog.h"
#include <stdio.h>
#include <string.h>

static int bad;

static void vp(int i)
{
    static dgl_arbprog ap;
    static pir_prog q;
    static nv40_vp v;
    static r500_vs rv;
    const char *t = gf_vp_text(i);
    int j, c, imap[PIR_VI_COUNT], omap[PIR_VO_COUNT], ni = 0, no = 0, r30, r40, rr3, rr5;
    if (dgl_arb_parse(PIR_VERTEX, t, (int)strlen(t), 0, &ap) != 0) {
        printf("%-14s PARSE ERROR at %d: %s\n", gf_vp_name(i), ap.error_pos, ap.error);
        bad++;
        return;
    }
    q = ap.prog;
    for (j = 0; j < q.n; j++)
        for (c = 0; c < 3; c++)
            if (q.ins[j].s[c].file == PIR_INPUT && q.ins[j].s[c].index >= PIR_VI_GENERIC0)
                q.ins[j].s[c].index = (int16_t)(q.ins[j].s[c].index - PIR_VI_GENERIC0);
    r30 = nv30_vp_compile(&q, 0, &v);
    printf("%-14s ARB %3d instr, %2d temps, %3d params, addr %d | NV30 %s %3d", gf_vp_name(i), ap.n_instructions,
           ap.n_temps, ap.n_params, ap.n_addr, r30 ? "FAIL" : "ok", r30 ? 0 : v.n);
    if (r30) printf(" (%s)", v.error ? v.error : "?");
    r40 = nv40_vp_compile(&q, 0, &v);
    printf(" | NV40 %s %3d", r40 ? "FAIL" : "ok", r40 ? 0 : v.n);
    if (r40) printf(" (%s)", v.error ? v.error : "?");
    for (j = 0; j < PIR_VI_COUNT; j++)
        imap[j] = ap.prog.inputs >> j & 1u ? ni++ : -1;
    for (j = 0; j < PIR_VO_COUNT; j++)
        omap[j] = ap.prog.outputs >> j & 1u ? no++ : -1;
    rr3 = r500_vs_compile_family(&ap.prog, imap, omap, 0, R500VS_FAMILY_R3XX, &rv);
    printf(" | R300 %s %3d", rr3 ? "FAIL" : "ok", rr3 ? 0 : rv.n);
    if (rr3) printf(" (%s)", rv.error ? rv.error : "?");
    rr5 = r500_vs_compile_family(&ap.prog, imap, omap, 0, R500VS_FAMILY_R5XX, &rv);
    printf(" | R500 %s %3d\n", rr5 ? "FAIL" : "ok", rr5 ? 0 : rv.n);
    bad += r30 != 0 || r40 != 0 || rr3 != 0 || rr5 != 0 || ap.n_addr;
}

static void fp(int i, int lite)
{
    static dgl_arbprog ap;
    static r300_fp o;
    static tnt2_nvfp nf;
    const char *t = gf_fp_text(i, lite);
    int r3, n30, n40;
    char name[40];
    snprintf(name, sizeof name, "%s%s", gf_fp_name(i), lite ? "_lite" : "");
    if (dgl_arb_parse(PIR_FRAGMENT, t, (int)strlen(t), 0, &ap) != 0) {
        printf("%-14s PARSE ERROR at %d: %s\n", name, ap.error_pos, ap.error);
        bad++;
        return;
    }
    r3 = r300_fp_compile(&ap.prog, &o);
    printf("%-14s ARB %2d alu %2d tex %d ind | R300 %s alu %2d/64 tex %2d nodes %d temps %2d consts %2d", name, ap.n_alu,
           ap.n_tex, ap.n_indirections, r3 ? "FAIL" : "ok", o.nalu, o.ntex, o.nodes, o.pixsize + 1, o.nconst);
    if (r3) printf(" (%s)", o.error ? o.error : "?");
    n30 = tnt2_nvfp_compile(&ap.prog, 0, &nf);
    printf(" | NV30 %s %3d insns %2d regs", n30 ? "FAIL" : "ok", nf.insns, nf.regs);
    n40 = tnt2_nvfp_compile(&ap.prog, 1, &nf);
    printf(" | NV40 %s %3d\n", n40 ? "FAIL" : "ok", nf.insns);
    bad += (r3 != 0 && !lite && i >= GF_FP_LITE_FAMILIES) || (r3 != 0 && lite) || n30 != 0 || n40 != 0;
    if (r3 != 0 && !lite && i < GF_FP_LITE_FAMILIES)
        printf("   (the R300 family takes %s's cheaper variant)\n", gf_fp_name(i));
}

int dgl_ff_unit(void) { return 1; }
/* (DOS-GL's log, which texq.c and fogcoord.c call: not linked here) */
void dgl_logf(const char *fmt, ...) { (void)fmt; }
void dgl_stub_hit(const char *name, int *seen) { (void)name, (void)seen; }

int main(void)
{
    int i;
    for (i = 0; i < GF_VP_COUNT; i++)
        vp(i);
    for (i = 0; i < GF_FP_COUNT; i++) {
        fp(i, 0);
        if (i < GF_FP_LITE_FAMILIES)
            fp(i, 1);
    }
    printf("gfprogcheck: %s\n", bad ? "PROBLEMS" : "all fit");
    return bad != 0;
}

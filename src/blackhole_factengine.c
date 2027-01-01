/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_factengine.c - see blackhole_factengine.h. Pure C, no GL. */
#include "bh_mass_source.h"
#include "blackhole_estimates_gen.h"
#include "blackhole_factengine.h"
#include "blackhole_datapanel.h"
#include "blackhole_facts.h"
#include "blackhole_objects_data_gen.h"
#include "blackhole_enrichment_gen.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static void copy_str(char *dst, size_t n, const char *src)
{
    if (!n) return;
    if (!src) { dst[0] = 0; return; }
    size_t l = strlen(src);
    if (l >= n) l = n - 1;
    memcpy(dst, src, l);
    dst[l] = 0;
}

/* The host column as a sentence. The column also carries the constellation, which
 * the panel shows on its own line, and catalog remarks that are not for the screen. */
static void host_sentence(char *dst, size_t n, const char *host, const char *constellation)
{
    char h[200];
    if (strstr(host, "unresolved")) {
        copy_str(dst, n, "Its host galaxy has not been resolved.");
        return;
    }
    copy_str(h, sizeof h, host);
    char *end = strstr(h, ". ");
    if (end) *end = 0;
    static const char *const remarks[] = {" (not re-verified)", ", not re-verified"};
    for (size_t i = 0; i < sizeof remarks / sizeof *remarks; i++)
        for (char *at; (at = strstr(h, remarks[i])) != NULL;)
            memmove(at, at + strlen(remarks[i]), strlen(at + strlen(remarks[i])) + 1);
    char *tail = strstr(h, "; ");
    if (tail && constellation && !strcmp(tail + 2, constellation)) *tail = 0;
    snprintf(dst, n, "It lives in %.180s.", h);
}

/* Copy src to dst (n bytes) cutting at a word boundary with "..." when it is longer than max. */
static void copy_clip(char *dst, size_t n, const char *src, int max)
{
    if (!n) return;
    if (max <= 0) { dst[0] = 0; return; }   /* no room left in the budget */
    if (max < 4) max = 4;
    if ((size_t)max >= n) max = (int)n - 1;
    size_t l = src ? strlen(src) : 0;
    if (l <= (size_t)max) { copy_str(dst, n, src); return; }
    size_t cut = (size_t)max - 3;
    size_t sp = cut;
    while (sp > 0 && src[sp] != ' ') sp--;
    if (sp > cut / 2) cut = sp;
    while (cut > 0 && (src[cut - 1] == ' ' || src[cut - 1] == ',' || src[cut - 1] == ';')) cut--;
    memcpy(dst, src, cut);
    memcpy(dst + cut, "...", 4);
}

static const char *arena_put(bhf_pool *p, const char *text)
{
    size_t l = strlen(text) + 1;
    if (p->used + l > sizeof p->arena) return NULL;
    char *d = p->arena + p->used;
    memcpy(d, text, l);
    p->used += l;
    return d;
}

static int add_item(bhf_pool *p, bhf_kind kind, const char *text, unsigned phases)
{
    if (!text || !*text || p->n >= BHF_POOL_MAX) return -1;
    const char *t = arena_put(p, text);
    if (!t) return -1;
    bhf_item *it = &p->items[p->n];
    size_t l = strlen(t);
    it->text = t;
    it->len = (unsigned short)(l > 65535 ? 65535 : l);
    it->kind = (unsigned char)kind;
    it->phases = (unsigned char)phases;
    return p->n++;
}

/* ------------------------------------------------------------------ */
/* layouts, budgets, phases                                            */
/* ------------------------------------------------------------------ */

bhf_aspect bhf_aspect_of(int w, int h)
{
    if (w < 1 || h < 1) return BHF_WIDE;
    if (w * 10 >= h * 13) return BHF_WIDE;
    if (h * 10 >= w * 13) return BHF_PORTRAIT;
    return BHF_SQUARE;
}

bhf_budget bhf_budget_for(bhf_layout layout, bhf_aspect aspect)
{
    bhf_budget b;
    memset(&b, 0, sizeof b);
    static const int sc[3] = { 120, 96, 72 };      /* single: short facts on the scene screen */
    static const int ds[3] = { 90, 72, 56 };       /* dual, scene side: caption only */
    static const int look[3] = { 230, 170, 150 }, note[3] = { 440, 340, 300 }, dyk[3] = { 200, 150, 130 };
    static const int ref[3] = { 150, 110, 90 }, meth[3] = { 90, 70, 60 };
    int a = aspect < 0 || aspect > 2 ? 0 : (int)aspect;
    if (layout == BHF_SINGLE) {
        b.caption_chars = b.look_chars = b.dyk_chars = sc[a];
        b.caption_s = b.look_s = b.dyk_s = 12.0;
    } else if (layout == BHF_DUAL_SCENE) {
        b.caption_chars = ds[a];
        b.caption_s = 20.0;
    } else {
        b.look_chars = look[a]; b.note_chars = note[a]; b.dyk_chars = dyk[a];
        b.ref_chars = ref[a]; b.method_chars = meth[a];
        b.look_s = 20.0; b.note_s = 30.0; b.dyk_s = 24.0; b.ref_s = 36.0;
    }
    return b;
}

static const char *const PH_NAME[BHF_PH_N] = { "orbit", "dread", "edge", "wall", "look-up", "plunge", "reveal", "flyby" };

const char *bhf_phase_name(bhf_phase p) { return (p >= 0 && p < BHF_PH_N) ? PH_NAME[p] : "orbit"; }

bhf_phase bhf_phase_of(const char *shot)
{
    if (!shot) return BHF_PH_NONE;
    for (int i = 1; i < BHF_PH_N; i++) {
        size_t l = strlen(PH_NAME[i]);
        if (!strncmp(shot, PH_NAME[i], l) && (shot[l] == ' ' || shot[l] == 0)) return (bhf_phase)i;
    }
    return BHF_PH_NONE;
}

const char *bhf_tag_for_confidence(const char *c)
{
    if (!c) return "unverified";
    if (!strcmp(c, "measured")) return "measured";
    if (!strcmp(c, "estimated") || !strcmp(c, "model-dependent")) return "estimated";
    if (!strcmp(c, "disputed")) return "contested";
    return "unverified";   /* candidate and anything unknown */
}

/* ------------------------------------------------------------------ */
/* catalog lookups                                                     */
/* ------------------------------------------------------------------ */

const void *bhf_data_for(const bh_object *o)
{
    if (!o || !o->catalog_id) return NULL;
    for (size_t i = 0; i < BH_OBJECT_DATA_COUNT; i++)
        if (!strcmp(bh_object_datas[i].id, o->catalog_id)) return &bh_object_datas[i];
    return NULL;
}

const void *bhf_enrichment_for(const bh_object *o)
{
    if (!o || !o->catalog_id) return NULL;
    for (size_t i = 0; i < BHE_RECORD_COUNT; i++)
        if (!strcmp(bhe_records[i].id, o->catalog_id)) return &bhe_records[i];
    return NULL;
}

/* ------------------------------------------------------------------ */
/* the pool                                                            */
/* ------------------------------------------------------------------ */

/* Shot targets are clamped to the camera range and smoothed over time.
 * These descriptions also run for dark objects with no emitting disk. */
static const struct { const char *shortt, *longt; } LOOK[BHF_PH_N] = {
    { "Gravity bends light from the background.",
      "Light passing near a black hole can reach the camera along several different paths." },
    { "A slow approach toward the shadow.",
      "As the camera moves closer, the shadow covers more of the sky." },
    { "A low grazing pass.",
      "The camera aims for a grazing view near the orbital plane." },
    { "The camera skims the orbital plane.",
      "The camera moves toward a nearly edge-on view of the orbital plane." },
    { "Looking up from below the orbital plane.",
      "The camera dips below the orbital plane to show the system from underneath." },
    { "A radial dive toward the hole, braking outside it.",
      "The camera brakes outside the horizon. The innermost stable circular orbit depends on spin and orbital direction." },
    { "The camera pulls back for a wider view.",
      "The camera pulls back to show how gravity distorts the surrounding sky." },
    { "A flyby with a close pass.",
      "The camera follows a path inspired by a spacecraft encounter, scaled for this view." },
};

static const char *accretion_words(const char *a)
{
    if (!a) return "";
    if (!strcmp(a, "disk")) return "luminous thin disk";
    if (!strcmp(a, "riaf")) return "hot, thick, dim flow";
    if (!strcmp(a, "none")) return "no luminous disk";
    return "";
}

/* Split text into sentences (a period, question or exclamation mark followed by a space
 * and a capital letter) and add each as an item of the kind. */
static void add_sentences(bhf_pool *p, bhf_kind kind, const char *text, int max_len)
{
    char buf[BHF_BLOCK_MAX + 8];
    const char *s = text;
    while (s && *s) {
        while (*s == ' ') s++;
        const char *e = s;
        while (*e) {
            if ((*e == '.' || *e == '!' || *e == '?') && (e[1] == 0 || (e[1] == ' ' && isupper((unsigned char)e[2])))) { e++; break; }
            e++;
        }
        size_t l = (size_t)(e - s);
        if (l > 0) {
            if (l > sizeof buf - 1) l = sizeof buf - 1;
            memcpy(buf, s, l);
            buf[l] = 0;
            char clipd[BHF_BLOCK_MAX + 8];
            copy_clip(clipd, sizeof clipd, buf, max_len);
            add_item(p, kind, clipd, BHF_PH_ALL);
        }
        s = e;
    }
}

static const char *first_sentence(const char *text, char *out, size_t n)
{
    const char *e = text;
    while (*e) {
        if (*e == '.' && (e[1] == 0 || (e[1] == ' ' && isupper((unsigned char)e[2])))) { e++; break; }
        e++;
    }
    size_t l = (size_t)(e - text);
    if (l >= n) l = n - 1;
    memcpy(out, text, l);
    out[l] = 0;
    return out;
}

void bhf_pool_build(bhf_pool *p, const bh_object *o)
{
    memset(p->items, 0, sizeof p->items);
    p->n = 0;
    p->used = 0;
    for (int k = 0; k < BHF_K_N; k++) p->lead[k] = -1;
    p->obj = o;
    p->data = bhf_data_for(o);
    p->enrich = bhf_enrichment_for(o);
    p->has_enrichment = p->enrich != NULL;
    const bhe_record *e = (const bhe_record *)p->enrich;
    char b[BHF_BLOCK_MAX], b2[200];

    /* CAPTION: the shot line for each phase, the object caption, the summary's first sentence */
    const int no_hole = bh_object_no_hole(o);
    for (int ph = 0; ph < BHF_PH_N && !no_hole; ph++) add_item(p, BHF_K_CAPTION, LOOK[ph].shortt, 1u << ph);
    if (o && o->caption[0]) add_item(p, BHF_K_CAPTION, o->caption, BHF_PH_ALL);
    if (e && e->summary[0]) {
        first_sentence(e->summary, b, sizeof b);
        add_item(p, BHF_K_CAPTION, b, BHF_PH_ALL);
    }

    /* LOOK: per shot, then lines about this object */
    for (int ph = 0; ph < BHF_PH_N && !no_hole; ph++) add_item(p, BHF_K_LOOK, LOOK[ph].longt, 1u << ph);
    if (o) {
        const bh_object_data *d = (const bh_object_data *)p->data;
        char dist[96] = "";
        if (bh_object_local_distance(o)) {
            bhd_fmt_distance(dist, sizeof dist, o->distance_pc);
            snprintf(b, sizeof b, "You are looking at %s, %s, %s away.", o->name, o->type, dist);
        } else snprintf(b, sizeof b, "You are looking at %s, %s.", o->name, o->type);
        char *low = strstr(b, o->type);   /* "Galactic nucleus" reads fine capitalized; keep as in the catalog */
        (void)low;
        add_item(p, BHF_K_LOOK, b, BHF_PH_ALL);
        const char *aw = accretion_words(o->accretion);
        if (aw[0] && !no_hole) {
            if (o->group && !strcmp(o->group, "gw"))
                copy_str(b, sizeof b, "The background glow and ripples illustrate the merger. Detectors measured gravitational waves.");
            else if (!strcmp(o->accretion, "none"))
                copy_str(b, sizeof b, "This model has no luminous accretion disk.");
            else
                snprintf(b, sizeof b, "The model uses a %s.", aw);
            add_item(p, BHF_K_LOOK, b, BHF_PH_ALL);
        }
        if (d && d->host[0]) {
            host_sentence(b, sizeof b, d->host, d->constellation);
            add_item(p, BHF_K_LOOK, b, BHF_PH_ALL);
        }
        if (e && (e->illustrative & (1u << 3)))
            add_item(p, BHF_K_LOOK, "The spin drawn here is illustrative: the catalog has no measured spin for this object.", BHF_PH_ALL);
    } else {
        add_item(p, BHF_K_LOOK, "This scene is illustrative: its mass and spin are drawn for the picture, not taken from an observed object.", BHF_PH_ALL);
    }

    /* NOTE: the science note, one sentence per item, read in order */
    if (e && e->science_note[0]) add_sentences(p, BHF_K_NOTE, e->science_note, BHF_BLOCK_MAX - 8);
    else if (e && e->summary[0]) add_sentences(p, BHF_K_NOTE, e->summary, BHF_BLOCK_MAX - 8);
    else if (o && bh_object_about(o)) add_sentences(p, BHF_K_NOTE, bh_object_about(o), BHF_BLOCK_MAX - 8);
    else if (o && o->caption[0]) add_item(p, BHF_K_NOTE, o->caption, BHF_PH_ALL);
    else add_item(p, BHF_K_NOTE, "An illustrative scene: the numbers shown with it are drawn for the picture and are labeled as such.", BHF_PH_ALL);

    /* DYK: the object's own fact leads, then its notable events, then general facts */
    char own[64] = "";
    if (o && o->catalog_id) snprintf(own, sizeof own, "o-%s", o->catalog_id);
    if (own[0])
        for (size_t i = 0; i < BH_FACT_COUNT; i++)
            if (!strcmp(bh_facts[i].id, own)) { p->lead[BHF_K_DYK] = add_item(p, BHF_K_DYK, bh_facts[i].text, BHF_PH_ALL); break; }
    if (e)
        for (int i = 0; i < e->nnotable; i++) {
            snprintf(b2, sizeof b2, "Notable: %s.", e->notable[i]);
            add_item(p, BHF_K_DYK, b2, BHF_PH_ALL);
        }
    for (size_t i = 0; i < BH_FACT_COUNT; i++)
        if (strncmp(bh_facts[i].id, "o-", 2)) add_item(p, BHF_K_DYK, bh_facts[i].text, BHF_PH_ALL);

    /* REF */
    if (e)
        for (int i = 0; i < e->nrefs; i++) add_item(p, BHF_K_REF, e->refs[i], BHF_PH_ALL);
}

/* ------------------------------------------------------------------ */
/* the scheduler                                                       */
/* ------------------------------------------------------------------ */

static uint32_t xrand(uint32_t *x)
{
    uint32_t v = *x;
    v ^= v << 13; v ^= v >> 17; v ^= v << 5;
    *x = v ? v : 1u;
    return *x;
}

void bhf_sched_init(bhf_sched *s, uint32_t seed)
{
    memset(s, 0, sizeof *s);
    s->seed = seed;
    for (int k = 0; k < BHF_K_N; k++) {
        uint32_t x = seed * 2654435761u ^ (0x9E3779B9u * (uint32_t)(k + 1));
        s->rng[k] = x ? x : 1u;
        s->cur[k] = -1;
        s->slot[k] = -1;
        s->phase[k] = -1;
    }
}

static int is_used(const bhf_sched *s, int k, int i) { return (int)((s->used[k][i / 64] >> (i % 64)) & 1u); }
static void set_used(bhf_sched *s, int k, int i) { s->used[k][i / 64] |= (uint64_t)1 << (i % 64); }
static void clear_used(bhf_sched *s, int k, int i) { s->used[k][i / 64] &= ~((uint64_t)1 << (i % 64)); }

static int eligible(const bhf_pool *p, int kind, int i, bhf_phase phase, int max_chars)
{
    const bhf_item *it = &p->items[i];
    return it->kind == kind && ((it->phases >> phase) & 1u) && (int)it->len <= max_chars;
}

int bhf_pick(bhf_sched *s, const bhf_pool *p, bhf_kind kind, bhf_phase phase, int max_chars)
{
    int k = (int)kind;
    if (k < 0 || k >= BHF_K_N || phase < 0 || phase >= BHF_PH_N) return -1;
    int fresh = 0, total = 0;
    for (int i = 0; i < p->n; i++)
        if (eligible(p, k, i, phase, max_chars)) { total++; if (!is_used(s, k, i)) fresh++; }
    if (!total) return -1;
    if (!fresh) {
        /* every eligible item has been shown: start over, keeping the last one out of the first draw */
        for (int i = 0; i < p->n; i++)
            if (eligible(p, k, i, phase, max_chars) && !(total > 1 && i == s->cur[k])) clear_used(s, k, i);
        if (total > 1 && s->cur[k] >= 0) set_used(s, k, s->cur[k]);
        fresh = 0;
        for (int i = 0; i < p->n; i++)
            if (eligible(p, k, i, phase, max_chars) && !is_used(s, k, i)) fresh++;
        if (!fresh) return -1;
        s->cursor[k] = 0;
    }
    int pick = -1;
    int lead = p->lead[k];
    if (!s->started[k] && lead >= 0 && eligible(p, k, lead, phase, max_chars) && !is_used(s, k, lead)) {
        pick = lead;
    } else if (k == (int)BHF_K_NOTE) {
        /* read in order from the cursor */
        for (int j = 0; j < p->n && pick < 0; j++) {
            int i = (s->cursor[k] + j) % p->n;
            if (eligible(p, k, i, phase, max_chars) && !is_used(s, k, i)) pick = i;
        }
    } else {
        int r = (int)(xrand(&s->rng[k]) % (uint32_t)fresh);
        for (int i = 0; i < p->n; i++)
            if (eligible(p, k, i, phase, max_chars) && !is_used(s, k, i)) {
                if (r-- == 0) { pick = i; break; }
            }
    }
    if (pick < 0) return -1;
    set_used(s, k, pick);
    s->cur[k] = pick;
    s->cursor[k] = (pick + 1) % (p->n ? p->n : 1);
    s->started[k] = 1;
    return pick;
}

int bhf_pick_slot(bhf_sched *s, const bhf_pool *p, bhf_kind kind, long slot, bhf_phase phase, int max_chars)
{
    int k = (int)kind;
    if (k < 0 || k >= BHF_K_N) return -1;
    if (s->slot[k] == slot && s->phase[k] == (int)phase && s->max_chars[k] == max_chars) return s->cur[k];
    int idx = bhf_pick(s, p, kind, phase, max_chars);
    s->slot[k] = slot;
    s->phase[k] = (int)phase;
    s->max_chars[k] = max_chars;
    s->cur[k] = idx;
    return idx;
}

void bhf_reject(bhf_sched *s, bhf_kind kind, int idx)
{
    int k = (int)kind;
    if (k < 0 || k >= BHF_K_N || idx < 0 || idx >= BHF_POOL_MAX) return;
    set_used(s, k, idx);
    s->slot[k] = -1;   /* the next pick_slot draws again */
}

/* ------------------------------------------------------------------ */
/* value rows                                                          */
/* ------------------------------------------------------------------ */

static const bhe_field *efield(const bhe_record *e, const char *label)
{
    if (!e) return NULL;
    for (int i = 0; i < e->nfields; i++)
        if (!strcmp(e->fields[i].label, label)) return &e->fields[i];
    return NULL;
}

static bhf_row *add_row(bhf_row *out, int *n, int max, const char *label, const char *value, const char *tag, const char *method, int method_chars)
{
    if (!value || !*value || *n >= max) return NULL;
    bhf_row *r = &out[(*n)++];
    memset(r, 0, sizeof *r);
    copy_str(r->label, sizeof r->label, label);
    copy_str(r->value, sizeof r->value, value);
    copy_str(r->tag, sizeof r->tag, tag && *tag ? tag : "unverified");
    if (method && *method && method_chars > 0) copy_clip(r->method, sizeof r->method, method, method_chars);
    return r;
}

static int add_enriched(bhf_row *out, int *n, int max, const bhe_record *e, const char *label, int method_chars)
{
    const bhe_field *f = efield(e, label);
    if (!f) return 0;
    return add_row(out, n, max, label, f->value, f->tag, f->method, method_chars) != NULL;
}

int bhf_rows(const bhf_pool *p, const bhf_scene_info *si, int method_chars, bhf_row *out, int max)
{
    const bh_object *o = p->obj;
    const bh_object_data *d = (const bh_object_data *)p->data;
    const bhe_record *e = (const bhe_record *)p->enrich;
    const char *ctag = o ? bhf_tag_for_confidence(o->confidence) : "illustrative";
    unsigned illus = e ? e->illustrative : 0;
    int n = 0;
    char b1[160], b2[160];

    /* distance */
    if (!add_enriched(out, &n, max, e, "DISTANCE", method_chars)) {
        if (o && o->distance_pc > 0) {
            bhd_fmt_distance(b1, sizeof b1, o->distance_pc);
            add_row(out, &n, max, "DISTANCE", b1, ctag, d ? d->distance_method : NULL, method_chars);
        }
    }
    if (!add_enriched(out, &n, max, e, "REDSHIFT", method_chars) && o && o->redshift > 0) {
        snprintf(b1, sizeof b1, "z = %.4g", o->redshift);
        add_row(out, &n, max, "REDSHIFT", b1, ctag, "catalog redshift", method_chars);
    }

    /* mass */
    if (!add_enriched(out, &n, max, e, "MASS", method_chars)) {
        if (o && o->mass_msun > 0) {
            bhd_fmt_mass(b1, sizeof b1, o->mass_msun);
            if (o->mass_lo_msun > 0 && o->mass_hi_msun > o->mass_lo_msun) {
                char lo[48], hi[48];
                bhd_fmt_mass(lo, sizeof lo, o->mass_lo_msun);
                bhd_fmt_mass(hi, sizeof hi, o->mass_hi_msun);
                size_t l = strlen(lo);
                if (l > 5 && !strcmp(lo + l - 5, " Suns")) lo[l - 5] = 0;
                snprintf(b2, sizeof b2, "%.60s (range %.30s to %.30s)", b1, lo, hi);
            } else copy_str(b2, sizeof b2, b1);
            add_row(out, &n, max, "MASS", b2, ctag, d ? d->mass_method : NULL, method_chars);
        } else if (si && si->mass_msun > 0 && !si->mass_illustrative) {
            bhd_fmt_mass(b1, sizeof b1, si->mass_msun);
            add_row(out, &n, max, "MASS", b1, "illustrative", "set by the user", method_chars);
        } else if (o && !bh_object_no_hole(o)) {
            bh_mass_note(b1, sizeof b1, o->mass_lo_msun, o->mass_hi_msun);
            const char *est = o->preset ? bh_mass_estimate_line(o->preset) : "";
            int bounded = o->mass_lo_msun > 0 || o->mass_hi_msun > 0;
            if (est[0]) snprintf(b2, sizeof b2, "%s%s%s Suns", bounded ? b1 + 5 : "", bounded ? ", " : "", est);
            add_row(out, &n, max, "MASS", est[0] ? b2 : b1 + 5,
                    bounded ? ctag : est[0] ? "estimated" : "unverified",
                    bounded ? "published range or limit" : est[0] ? "no dynamical mass available" : "no published value",
                    method_chars);
        }
    }

    /* spin: the published value if there is one; the scene's own spin is labeled by its basis */
    int spin_pub = add_enriched(out, &n, max, e, "SPIN", method_chars);
    if (!spin_pub && o && o->spin_max > 0) {
        if (o->spin_max - o->spin_min > 0.0005) snprintf(b1, sizeof b1, "a/M = %.4g to %.4g", o->spin_min, o->spin_max);
        else snprintf(b1, sizeof b1, "a/M = %.4g", o->spin_max);
        add_row(out, &n, max, "SPIN", b1, ctag, "catalog value", method_chars);
        spin_pub = 1;
    }
    if (si && si->has_spin && (!spin_pub || (illus & (1u << 3)))) {
        const char *basis = si->spin_basis ? si->spin_basis : "";
        /* Negative: the disk turns against the spin. The scene picks that, so it is no catalog value. */
        int est = !strcmp(basis, "est") && si->spin >= 0;
        const char *tag = est ? "estimated" : "illustrative";
        const char *meth = !strcmp(basis, "set") ? "set by the user" : est ? "catalog estimate" :
                           !strcmp(basis, "model") ? "preset or default model" : "drawn for this launch, not measured";
        snprintf(b1, sizeof b1, "a/M = %.3g", (double)si->spin);
        add_row(out, &n, max, spin_pub ? "SPIN IN SCENE" : "SPIN", b1, tag, meth, method_chars);
    }

    /* inclination and view angle */
    int inc_pub = add_enriched(out, &n, max, e, "INCLINATION", method_chars);
    if (!inc_pub && o && o->inclination_max_deg > 0) {
        if (o->inclination_max_deg - o->inclination_min_deg > 0.5) snprintf(b1, sizeof b1, "%.3g to %.3g deg", o->inclination_min_deg, o->inclination_max_deg);
        else snprintf(b1, sizeof b1, "%.3g deg", o->inclination_max_deg);
        add_row(out, &n, max, "INCLINATION", b1, "estimated", "catalog value", method_chars);
    }
    if (si && si->has_view) {
        snprintf(b1, sizeof b1, "%.3g deg above the disk plane", (double)si->view_deg);
        int from_cat = o && o->view_elevation_deg >= 0 && fabs(si->view_deg - o->view_elevation_deg) < 0.05;
        add_row(out, &n, max, "VIEW ANGLE", b1, from_cat ? "estimated" : "illustrative", from_cat ? "matches the catalog inclination" : "model camera", method_chars);
    }

    /* flow and jets */
    const char *acc = o ? o->accretion : (si ? si->accretion : NULL);
    if (acc && accretion_words(acc)[0] && !bh_object_no_hole(o))
        add_row(out, &n, max, "ACCRETION", accretion_words(acc), "illustrative", "rendering model", method_chars);
    if (!bh_object_no_hole(o) && !add_enriched(out, &n, max, e, "JETS", method_chars)) {
        int jet = o ? o->jet : (si ? si->jet : -1);
        if (jet >= 0) add_row(out, &n, max, "JETS", jet ? "jet model enabled" : "none prescribed", "illustrative", NULL, 0);
    }
    add_enriched(out, &n, max, e, "OBSERVED EMISSION", method_chars);
    add_enriched(out, &n, max, e, "EMISSION EPOCH", method_chars);
    add_enriched(out, &n, max, e, "LUMINOSITY", method_chars);
    add_enriched(out, &n, max, e, "DISCOVERY", method_chars);
    return n;
}

void bhf_row_text(const bhf_row *r, char *out, size_t n)
{
    if (r->method[0]) snprintf(out, n, "%s [%s] - %s", r->value, r->tag, r->method);
    else snprintf(out, n, "%s [%s]", r->value, r->tag);
}

/* ------------------------------------------------------------------ */
/* data screen blocks                                                  */
/* ------------------------------------------------------------------ */

int bhf_data_blocks(bhf_sched *s, const bhf_pool *p, bhf_aspect aspect, bhf_phase phase, double t, bhf_block *out, int max)
{
    bhf_budget bud = bhf_budget_for(BHF_DUAL_DATA, aspect);
    int n = 0;
    if (t < 0) t = 0;

    /* what you are looking at */
    if (n < max && bud.look_chars > 0) {
        int idx = bhf_pick_slot(s, p, BHF_K_LOOK, (long)(t / bud.look_s), phase, bud.look_chars);
        if (idx >= 0) {
            copy_str(out[n].head, sizeof out[n].head, "WHAT YOU ARE LOOKING AT");
            copy_str(out[n].text, sizeof out[n].text, p->items[idx].text);
            n++;
        }
    }
    /* science note: consecutive sentences up to the budget, a new page every note_s */
    if (n < max && bud.note_chars > 0) {
        int k = (int)BHF_K_NOTE;
        long slot = (long)(t / bud.note_s);
        if (s->slot[k] != slot || s->max_chars[k] != bud.note_chars) {
            char page[BHF_BLOCK_MAX];
            page[0] = 0;
            int count = 0;
            for (;;) {
                int idx = -1;
                /* peek the next unread sentence without marking it */
                for (int j = 0; j < p->n && idx < 0; j++) {
                    int i = (s->cursor[k] + j) % p->n;
                    if (p->items[i].kind == k && !is_used(s, k, i)) idx = i;
                }
                if (idx < 0) {
                    if (count) break;
                    /* every sentence read: start again from the first */
                    for (int i = 0; i < p->n; i++) if (p->items[i].kind == k) clear_used(s, k, i);
                    s->cursor[k] = 0;
                    for (int i = 0; i < p->n && idx < 0; i++) if (p->items[i].kind == k) idx = i;
                    if (idx < 0) break;
                }
                size_t have = strlen(page), l = strlen(p->items[idx].text);
                if (count && have + 1 + l > (size_t)bud.note_chars) break;
                if (count) { page[have++] = ' '; page[have] = 0; }
                copy_clip(page + have, sizeof page - have, p->items[idx].text, bud.note_chars - (int)have);
                set_used(s, k, idx);
                s->cursor[k] = (idx + 1) % p->n;
                s->cur[k] = idx;
                count++;
                if (strlen(page) + 40 > (size_t)bud.note_chars) break;
            }
            s->slot[k] = slot;
            s->max_chars[k] = bud.note_chars;
            copy_str(s->page[k], sizeof s->page[k], page);
        }
        if (s->page[k][0]) {
            copy_str(out[n].head, sizeof out[n].head, "SCIENCE NOTE");
            copy_str(out[n].text, sizeof out[n].text, s->page[k]);
            n++;
        }
    }
    /* the fourth line alternates: did you know, then references (two per page) */
    int refs_exist = 0;
    for (int i = 0; i < p->n; i++) if (p->items[i].kind == BHF_K_REF) { refs_exist = 1; break; }
    long turn = bud.dyk_s > 0 ? (long)(t / bud.dyk_s) : 0;
    if (n < max && refs_exist && (turn & 1) && bud.ref_chars > 0) {
        int k = (int)BHF_K_REF;
        long slot = turn / 2;
        if (s->slot[k] != slot || s->max_chars[k] != bud.ref_chars) {
            char page[BHF_BLOCK_MAX];
            page[0] = 0;
            int first = -1;
            for (int c = 0; c < 2; c++) {
                int idx = bhf_pick(s, p, BHF_K_REF, BHF_PH_NONE, bud.ref_chars);
                if (idx < 0 || idx == first) break;   /* one reference: show it once */
                size_t have = strlen(page);
                if (c && have + 3 + strlen(p->items[idx].text) >= sizeof page) break;
                if (c) { memcpy(page + have, "  ", 3); have += 2; }
                copy_str(page + have, sizeof page - have, p->items[idx].text);
                if (c == 0) first = idx;
            }
            s->slot[k] = slot;
            s->max_chars[k] = bud.ref_chars;
            copy_str(s->page[k], sizeof s->page[k], page);
        }
        if (s->page[k][0]) {
            copy_str(out[n].head, sizeof out[n].head, "REFERENCES");
            copy_str(out[n].text, sizeof out[n].text, s->page[k]);
            n++;
        }
    } else if (n < max && bud.dyk_chars > 0) {
        int idx = bhf_pick_slot(s, p, BHF_K_DYK, turn, phase, bud.dyk_chars);
        if (idx >= 0) {
            copy_str(out[n].head, sizeof out[n].head, "DID YOU KNOW");
            copy_str(out[n].text, sizeof out[n].text, p->items[idx].text);
            n++;
        }
    }
    return n;
}

#pragma once
/* CSS and minimal JavaScript engine for Xenium OS Browser */
void serial_puts(const char *s);
static char *css_strchr(const char *s, int c) { while (*s) { if (*s == c) return (char *)s; s++; } return 0; }
static char *css_strrchr(const char *s, int c) { const char *r = 0; while (*s) { if (*s == c) r = s; s++; } return (char *)r; }

#define PAGE_CAP 32768
#define MAX_CSS_RULES 64
#define MAX_JS_VARS 64
#define MAX_JS_FUNCS 32
#define MAX_ONCLICK 32

static char page_buf[PAGE_CAP];
static size_t page_len;
static int page_js_ran;

static char onclicks[MAX_ONCLICK][160];
static int n_onclick;

/* ── CSS Engine ──────────────────────────────────────────────────────────── */
struct css_style {
    uint32_t color; int has_color;
    uint32_t bg;    int has_bg;
    int font;       int has_font;
    int bold;       int has_bold;
    int align;      int has_align; /* 0=left, 1=center, 2=right */
    int mt, mb, ml, pt, pb, pl;
    uint32_t border_col; int has_border;
};

static struct {
    char sel[32];
    struct css_style st;
} css_rules[MAX_CSS_RULES];
static int n_css_rules;

static int css_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int css_atoi(const char *s) {
    int neg = 0, v = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

static int css_stricmp(const char *a, const char *b) {
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int css_parse_color(const char *v, uint32_t *out) {
    while (*v == ' ' || *v == '\t') v++;
    if (*v == '#') {
        v++;
        int len = 0; while (css_hex(v[len]) >= 0) len++;
        if (len == 6) {
            int r = (css_hex(v[0]) << 4) | css_hex(v[1]);
            int g = (css_hex(v[2]) << 4) | css_hex(v[3]);
            int b = (css_hex(v[4]) << 4) | css_hex(v[5]);
            *out = RGB(r, g, b); return 1;
        } else if (len == 3) {
            int r = css_hex(v[0]) * 17, g = css_hex(v[1]) * 17, b = css_hex(v[2]) * 17;
            *out = RGB(r, g, b); return 1;
        }
        return 0;
    }
    if (!strncmp(v, "rgb(", 4)) {
        v += 4;
        int r = css_atoi(v); while (*v && *v != ',') v++; if (*v == ',') v++;
        int g = css_atoi(v); while (*v && *v != ',') v++; if (*v == ',') v++;
        int b = css_atoi(v);
        *out = RGB(r & 255, g & 255, b & 255); return 1;
    }
    static const struct { const char *n; uint8_t r, g, b; } cols[] = {
        {"black",0,0,0}, {"white",255,255,255}, {"red",220,38,38}, {"green",22,163,74},
        {"blue",37,99,235}, {"gray",107,114,128}, {"grey",107,114,128}, {"yellow",234,179,8},
        {"orange",234,88,12}, {"purple",147,51,234}, {"cyan",8,145,178}, {"pink",219,39,119},
        {"navy",30,58,138}, {"teal",13,148,136}, {"silver",192,192,192}, {"maroon",128,0,0},
        {"lime",0,255,0}, {"aqua",0,255,255}, {"fuchsia",255,0,255}
    };
    for (size_t i = 0; i < sizeof(cols)/sizeof(cols[0]); i++) {
        if (!css_stricmp(v, cols[i].n)) { *out = RGB(cols[i].r, cols[i].g, cols[i].b); return 1; }
    }
    return 0;
}

static void css_trim(char *s) {
    size_t l = strlen(s);
    while (l > 0 && (s[l-1] == ' ' || s[l-1] == '\t' || s[l-1] == '\r' || s[l-1] == '\n')) s[--l] = 0;
    size_t i = 0;
    while (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n') i++;
    if (i > 0) memmove(s, s + i, l - i + 1);
}

static void css_parse_decl(const char *decl, struct css_style *st) {
    char buf[512];
    size_t dl = strlen(decl); if (dl >= sizeof(buf)) dl = sizeof(buf) - 1;
    memcpy(buf, decl, dl); buf[dl] = 0;
    char *p = buf;
    while (*p) {
        char *semi = css_strchr(p, ';');
        if (semi) *semi = 0;
        char *col = css_strchr(p, ':');
        if (col) {
            *col = 0;
            char *k = p, *v = col + 1;
            css_trim(k); css_trim(v);
            if (!css_stricmp(k, "color")) {
                uint32_t c; if (css_parse_color(v, &c)) { st->color = c; st->has_color = 1; }
            } else if (!css_stricmp(k, "background-color") || !css_stricmp(k, "background")) {
                uint32_t c; if (css_parse_color(v, &c)) { st->bg = c; st->has_bg = 1; }
            } else if (!css_stricmp(k, "font-size")) {
                int sz = css_atoi(v);
                st->has_font = 1;
                st->font = sz >= 22 ? FONT_TITLE : (sz >= 17 ? FONT_BOLD : FONT_REGULAR);
            } else if (!css_stricmp(k, "font-weight")) {
                st->has_bold = 1;
                st->bold = (!css_stricmp(v, "bold") || css_atoi(v) >= 600) ? 1 : 0;
            } else if (!css_stricmp(k, "text-align")) {
                st->has_align = 1;
                if (!css_stricmp(v, "center")) st->align = 1;
                else if (!css_stricmp(v, "right")) st->align = 2;
                else st->align = 0;
            } else if (!css_stricmp(k, "margin")) {
                int m = css_atoi(v); st->mt = st->mb = st->ml = m;
            } else if (!css_stricmp(k, "margin-top")) st->mt = css_atoi(v);
            else if (!css_stricmp(k, "margin-bottom")) st->mb = css_atoi(v);
            else if (!css_stricmp(k, "margin-left")) st->ml = css_atoi(v);
            else if (!css_stricmp(k, "padding")) {
                int pd = css_atoi(v); st->pt = st->pb = st->pl = pd;
            } else if (!css_stricmp(k, "padding-top")) st->pt = css_atoi(v);
            else if (!css_stricmp(k, "padding-bottom")) st->pb = css_atoi(v);
            else if (!css_stricmp(k, "padding-left")) st->pl = css_atoi(v);
            else if (!css_stricmp(k, "border") || !css_stricmp(k, "border-color")) {
                const char *sp = css_strrchr(v, ' ');
                uint32_t c = RGB(180, 184, 194);
                if (sp) css_parse_color(sp + 1, &c); else css_parse_color(v, &c);
                st->border_col = c; st->has_border = 1;
            }
        }
        if (!semi) break;
        p = semi + 1;
    }
}

static void css_parse_sheet(const char *css, size_t len) {
    size_t i = 0;
    while (i < len && n_css_rules < MAX_CSS_RULES) {
        while (i < len && (css[i] == ' ' || css[i] == '\t' || css[i] == '\r' || css[i] == '\n')) i++;
        if (i + 1 < len && css[i] == '/' && css[i+1] == '*') {
            i += 2; while (i + 1 < len && !(css[i] == '*' && css[i+1] == '/')) i++; i += 2; continue;
        }
        size_t s0 = i;
        while (i < len && css[i] != '{') i++;
        if (i >= len) break;
        char sel[32]; size_t sl = i - s0; if (sl > 31) sl = 31;
        memcpy(sel, css + s0, sl); sel[sl] = 0; css_trim(sel);
        i++; /* skip '{' */
        size_t b0 = i;
        while (i < len && css[i] != '}') i++;
        char body[512]; size_t bl = i - b0; if (bl > 511) bl = 511;
        memcpy(body, css + b0, bl); body[bl] = 0;
        if (i < len) i++; /* skip '}' */
        if (sel[0]) {
            memset(&css_rules[n_css_rules], 0, sizeof(css_rules[0]));
            memcpy(css_rules[n_css_rules].sel, sel, 32);
            css_parse_decl(body, &css_rules[n_css_rules].st);
            n_css_rules++;
        }
    }
}

static void css_merge(struct css_style *dst, const struct css_style *src) {
    if (src->has_color) { dst->color = src->color; dst->has_color = 1; }
    if (src->has_bg)    { dst->bg = src->bg; dst->has_bg = 1; }
    if (src->has_font)  { dst->font = src->font; dst->has_font = 1; }
    if (src->has_bold)  { dst->bold = src->bold; dst->has_bold = 1; }
    if (src->has_align) { dst->align = src->align; dst->has_align = 1; }
    if (src->mt) dst->mt = src->mt;
    if (src->mb) dst->mb = src->mb;
    if (src->ml) dst->ml = src->ml;
    if (src->pt) dst->pt = src->pt;
    if (src->pb) dst->pb = src->pb;
    if (src->pl) dst->pl = src->pl;
    if (src->has_border) { dst->border_col = src->border_col; dst->has_border = 1; }
}

static void css_apply(const char *tag, const char *id, const char *cls, const char *inl, struct css_style *out) {
    for (int i = 0; i < n_css_rules; i++) {
        const char *s = css_rules[i].sel;
        if (s[0] == '#' && id[0] && !strcmp(s + 1, id)) css_merge(out, &css_rules[i].st);
        else if (s[0] == '.' && cls[0] && !strcmp(s + 1, cls)) css_merge(out, &css_rules[i].st);
        else if (!css_stricmp(s, tag)) css_merge(out, &css_rules[i].st);
    }
    if (inl && inl[0]) css_parse_decl(inl, out);
}

/* ── DOM Helpers on page_buf ─────────────────────────────────────────────── */
static int dom_find_id(const char *id, size_t *ts, size_t *te, size_t *cs) {
    char pat1[64], pat2[64];
    size_t il = strlen(id); if (il > 50) return 0;
    memcpy(pat1, "id=\"", 4); memcpy(pat1 + 4, id, il); pat1[4 + il] = '"'; pat1[5 + il] = 0;
    memcpy(pat2, "id='", 4);  memcpy(pat2 + 4, id, il); pat2[4 + il] = '\''; pat2[5 + il] = 0;
    for (size_t i = 0; i < page_len; i++) {
        if (page_buf[i] != '<') continue;
        size_t j = i + 1;
        while (j < page_len && page_buf[j] != '>') j++;
        if (j >= page_len) break;
        char tag[256]; size_t tl = j - i - 1; if (tl > 255) tl = 255;
        memcpy(tag, page_buf + i + 1, tl); tag[tl] = 0;
        if (strstr(tag, pat1) || strstr(tag, pat2)) {
            *ts = i; *te = j + 1;
            int depth = 1; size_t k = j + 1;
            while (k < page_len && depth > 0) {
                if (page_buf[k] == '<') {
                    if (k + 1 < page_len && page_buf[k + 1] == '/') depth--;
                    else depth++;
                    if (depth == 0) { *cs = k; return 1; }
                    while (k < page_len && page_buf[k] != '>') k++;
                }
                k++;
            }
            *cs = page_len;
            return 1;
        }
        i = j;
    }
    return 0;
}

static void dom_set_inner_html(const char *id, const char *html) {
    size_t ts, te, cs;
    if (!dom_find_id(id, &ts, &te, &cs)) return;
    size_t hl = strlen(html);
    size_t old_len = cs - te;
    if (page_len - old_len + hl >= PAGE_CAP - 1) return;
    memmove(page_buf + te + hl, page_buf + cs, page_len - cs + 1);
    memcpy(page_buf + te, html, hl);
    page_len = page_len - old_len + hl;
}

static void dom_get_inner_html(const char *id, char *out, size_t cap) {
    size_t ts, te, cs;
    if (!dom_find_id(id, &ts, &te, &cs)) { out[0] = 0; return; }
    size_t l = cs - te; if (l >= cap) l = cap - 1;
    memcpy(out, page_buf + te, l); out[l] = 0;
}

static void dom_set_style(const char *id, const char *prop, const char *val) {
    size_t ts, te, cs;
    if (!dom_find_id(id, &ts, &te, &cs)) return;
    char css_prop[48]; size_t pi = 0;
    for (size_t i = 0; prop[i] && pi < 46; i++) {
        if (prop[i] >= 'A' && prop[i] <= 'Z') {
            css_prop[pi++] = '-'; css_prop[pi++] = prop[i] + 32;
        } else css_prop[pi++] = prop[i];
    }
    css_prop[pi] = 0;
    char add[128]; size_t pl = strlen(css_prop), vl = strlen(val);
    if (pl + vl + 4 >= sizeof(add)) return;
    memcpy(add, css_prop, pl); add[pl] = ':';
    memcpy(add + pl + 1, val, vl); add[pl + 1 + vl] = ';'; add[pl + 2 + vl] = 0;
    size_t al = strlen(add);

    /* Look for existing style="..." inside [ts, te) */
    for (size_t i = ts; i + 7 < te; i++) {
        if (!strncmp(page_buf + i, "style=\"", 7)) {
            size_t ins = i + 7;
            if (page_len + al >= PAGE_CAP - 1) return;
            memmove(page_buf + ins + al, page_buf + ins, page_len - ins + 1);
            memcpy(page_buf + ins, add, al);
            page_len += al;
            return;
        }
    }
    /* Insert style="..." before '>' at te - 1 */
    size_t ins = te - 1;
    size_t full_len = 8 + al + 1;
    if (page_len + full_len >= PAGE_CAP - 1) return;
    memmove(page_buf + ins + full_len, page_buf + ins, page_len - ins + 1);
    memcpy(page_buf + ins, " style=\"", 8);
    memcpy(page_buf + ins + 8, add, al);
    page_buf[ins + 8 + al] = '"';
    page_len += full_len;
}

/* ── Minimal JS Engine ───────────────────────────────────────────────────── */
enum { JS_UNDEF = 0, JS_NUM, JS_STR, JS_BOOL, JS_ELEM };
struct js_val { int type; long num; char str[256]; };
static struct { char name[32]; struct js_val val; } js_vars[MAX_JS_VARS];
static int n_js_vars;
static struct { char name[32]; char params[4][32]; int nparams; const char *body; size_t blen; } js_funcs[MAX_JS_FUNCS];
static int n_js_funcs;

static const char *js_p, *js_end;
static int js_returning;
static struct js_val js_ret_val;

static void js_skip(void) {
    while (js_p < js_end) {
        if (*js_p == ' ' || *js_p == '\t' || *js_p == '\r' || *js_p == '\n') js_p++;
        else if (js_p + 1 < js_end && js_p[0] == '/' && js_p[1] == '/') {
            js_p += 2; while (js_p < js_end && *js_p != '\n') js_p++;
        } else if (js_p + 1 < js_end && js_p[0] == '/' && js_p[1] == '*') {
            js_p += 2; while (js_p + 1 < js_end && !(js_p[0] == '*' && js_p[1] == '/')) js_p++;
            js_p += 2;
        } else break;
    }
}

static int js_is_id(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '$';
}

static int js_peek_kw(const char *kw) {
    js_skip();
    size_t l = strlen(kw);
    return (size_t)(js_end - js_p) >= l && !strncmp(js_p, kw, l) && !js_is_id(js_p[l]);
}

static struct js_val *js_get_var(const char *name, int create) {
    for (int i = 0; i < n_js_vars; i++)
        if (!strcmp(js_vars[i].name, name)) return &js_vars[i].val;
    if (create && n_js_vars < MAX_JS_VARS) {
        memset(&js_vars[n_js_vars], 0, sizeof(js_vars[0]));
        size_t l = strlen(name); if (l > 31) l = 31;
        memcpy(js_vars[n_js_vars].name, name, l);
        return &js_vars[n_js_vars++].val;
    }
    return 0;
}

static void js_to_str(const struct js_val *v, char *out, size_t cap) {
    if (v->type == JS_STR || v->type == JS_ELEM) {
        size_t l = strlen(v->str); if (l >= cap) l = cap - 1;
        memcpy(out, v->str, l); out[l] = 0;
    } else if (v->type == JS_NUM) {
        char tmp[32]; int n = 0; long x = v->num;
        if (x < 0) { tmp[n++] = '-'; x = -x; }
        if (x == 0) tmp[n++] = '0';
        char rev[32]; int rn = 0;
        while (x > 0) { rev[rn++] = '0' + (x % 10); x /= 10; }
        while (rn > 0) tmp[n++] = rev[--rn];
        tmp[n] = 0;
        size_t l = (size_t)n; if (l >= cap) l = cap - 1;
        memcpy(out, tmp, l); out[l] = 0;
    } else if (v->type == JS_BOOL) {
        const char *s = v->num ? "true" : "false";
        size_t l = strlen(s); if (l >= cap) l = cap - 1;
        memcpy(out, s, l); out[l] = 0;
    } else {
        out[0] = 0;
    }
}

static struct js_val js_expr(void);
static void js_stmt(void);

static struct js_val js_primary(void) {
    js_skip();
    struct js_val v = { JS_UNDEF, 0, {0} };
    if (js_p >= js_end) return v;
    if (*js_p == '(') {
        js_p++; v = js_expr(); js_skip(); if (js_p < js_end && *js_p == ')') js_p++;
        return v;
    }
    if (*js_p == '"' || *js_p == '\'') {
        char q = *js_p++; v.type = JS_STR; int i = 0;
        while (js_p < js_end && *js_p != q && i < 254) {
            if (*js_p == '\\' && js_p + 1 < js_end) js_p++;
            v.str[i++] = *js_p++;
        }
        v.str[i] = 0; if (js_p < js_end && *js_p == q) js_p++;
        return v;
    }
    if (*js_p >= '0' && *js_p <= '9') {
        v.type = JS_NUM;
        while (js_p < js_end && *js_p >= '0' && *js_p <= '9') v.num = v.num * 10 + (*js_p++ - '0');
        return v;
    }
    if (js_is_id(*js_p)) {
        char id[32]; int i = 0;
        while (js_p < js_end && js_is_id(*js_p) && i < 31) id[i++] = *js_p++;
        id[i] = 0;
        if (!strcmp(id, "true")) { v.type = JS_BOOL; v.num = 1; return v; }
        if (!strcmp(id, "false")) { v.type = JS_BOOL; v.num = 0; return v; }
        if (!strcmp(id, "null") || !strcmp(id, "undefined")) return v;

        /* Check member access / call */
        js_skip();
        if (js_p < js_end && *js_p == '.') {
            js_p++; js_skip();
            char m1[32]; int m1i = 0;
            while (js_p < js_end && js_is_id(*js_p) && m1i < 31) m1[m1i++] = *js_p++;
            m1[m1i] = 0;
            js_skip();
            if (!strcmp(id, "console") && !strcmp(m1, "log") && js_p < js_end && *js_p == '(') {
                js_p++;
                while (js_p < js_end && *js_p != ')') {
                    struct js_val arg = js_expr();
                    char s[256]; js_to_str(&arg, s, sizeof(s));
                    serial_puts("[js] "); serial_puts(s); serial_puts("\n");
                    js_skip(); if (js_p < js_end && *js_p == ',') js_p++;
                }
                if (js_p < js_end && *js_p == ')') js_p++;
                return v;
            }
            if (!strcmp(id, "document") && !strcmp(m1, "getElementById") && js_p < js_end && *js_p == '(') {
                js_p++; struct js_val arg = js_expr(); js_skip();
                if (js_p < js_end && *js_p == ')') js_p++;
                v.type = JS_ELEM; js_to_str(&arg, v.str, sizeof(v.str));
                return v;
            }
            struct js_val *vr = js_get_var(id, 0);
            if (vr && vr->type == JS_ELEM) {
                if (!strcmp(m1, "innerHTML")) {
                    if (js_p < js_end && *js_p == '=' && (js_p + 1 >= js_end || js_p[1] != '=')) {
                        js_p++; struct js_val rhs = js_expr();
                        char s[256]; js_to_str(&rhs, s, sizeof(s));
                        dom_set_inner_html(vr->str, s);
                        return rhs;
                    }
                    v.type = JS_STR; dom_get_inner_html(vr->str, v.str, sizeof(v.str));
                    return v;
                }
                if (!strcmp(m1, "style") && js_p < js_end && *js_p == '.') {
                    js_p++; js_skip();
                    char m2[32]; int m2i = 0;
                    while (js_p < js_end && js_is_id(*js_p) && m2i < 31) m2[m2i++] = *js_p++;
                    m2[m2i] = 0; js_skip();
                    if (js_p < js_end && *js_p == '=') {
                        js_p++; struct js_val rhs = js_expr();
                        char s[256]; js_to_str(&rhs, s, sizeof(s));
                        dom_set_style(vr->str, m2, s);
                        return rhs;
                    }
                }
            }
            return v;
        }
        if (js_p < js_end && *js_p == '(') {
            js_p++;
            struct js_val args[4]; int na = 0;
            js_skip();
            while (js_p < js_end && *js_p != ')') {
                if (na < 4) args[na++] = js_expr(); else js_expr();
                js_skip(); if (js_p < js_end && *js_p == ',') js_p++;
                js_skip();
            }
            if (js_p < js_end && *js_p == ')') js_p++;
            for (int f = 0; f < n_js_funcs; f++) {
                if (!strcmp(js_funcs[f].name, id)) {
                    const char *sp = js_p, *se = js_end;
                    int sret = js_returning; struct js_val srval = js_ret_val;
                    for (int a = 0; a < js_funcs[f].nparams && a < na; a++) {
                        struct js_val *pv = js_get_var(js_funcs[f].params[a], 1);
                        if (pv) *pv = args[a];
                    }
                    js_p = js_funcs[f].body; js_end = js_funcs[f].body + js_funcs[f].blen;
                    js_returning = 0; js_ret_val.type = JS_UNDEF;
                    while (js_p < js_end && !js_returning) js_stmt();
                    v = js_ret_val;
                    js_p = sp; js_end = se; js_returning = sret; js_ret_val = srval;
                    return v;
                }
            }
            return v;
        }
        if (js_p < js_end && *js_p == '=' && (js_p + 1 >= js_end || js_p[1] != '=')) {
            js_p++; struct js_val rhs = js_expr();
            struct js_val *vr = js_get_var(id, 1);
            if (vr) *vr = rhs;
            return rhs;
        }
        if (js_p + 1 < js_end && js_p[0] == '+' && js_p[1] == '+') {
            js_p += 2;
            struct js_val *vr = js_get_var(id, 0);
            if (vr && vr->type == JS_NUM) { v = *vr; vr->num++; return v; }
        }
        struct js_val *vr = js_get_var(id, 0);
        if (vr) return *vr;
    }
    return v;
}

static struct js_val js_unary(void) {
    js_skip();
    if (js_p < js_end && *js_p == '!') {
        js_p++; struct js_val v = js_unary();
        struct js_val r = { JS_BOOL, !v.num, {0} }; return r;
    }
    if (js_p < js_end && *js_p == '-') {
        js_p++; struct js_val v = js_unary();
        struct js_val r = { JS_NUM, -v.num, {0} }; return r;
    }
    return js_primary();
}

static struct js_val js_mul(void) {
    struct js_val l = js_unary();
    while (1) {
        js_skip();
        if (js_p < js_end && (*js_p == '*' || *js_p == '/')) {
            char op = *js_p++; struct js_val r = js_unary();
            if (op == '*') l.num *= r.num; else if (r.num) l.num /= r.num;
            l.type = JS_NUM;
        } else break;
    }
    return l;
}

static struct js_val js_add(void) {
    struct js_val l = js_mul();
    while (1) {
        js_skip();
        if (js_p < js_end && (*js_p == '+' || *js_p == '-') && (js_p + 1 >= js_end || js_p[1] != *js_p)) {
            char op = *js_p++; struct js_val r = js_mul();
            if (op == '+' && (l.type == JS_STR || r.type == JS_STR)) {
                char a[256], b[256]; js_to_str(&l, a, sizeof(a)); js_to_str(&r, b, sizeof(b));
                size_t la = strlen(a), lb = strlen(b);
                if (la + lb >= sizeof(l.str)) lb = sizeof(l.str) - 1 - la;
                memcpy(l.str, a, la); memcpy(l.str + la, b, lb); l.str[la + lb] = 0;
                l.type = JS_STR;
            } else {
                l.num = (op == '+') ? l.num + r.num : l.num - r.num;
                l.type = JS_NUM;
            }
        } else break;
    }
    return l;
}

static struct js_val js_cmp(void) {
    struct js_val l = js_add();
    js_skip();
    if (js_p + 1 < js_end && ((js_p[0] == '=' && js_p[1] == '=') || (js_p[0] == '!' && js_p[1] == '='))) {
        int eq = (js_p[0] == '='); js_p += 2; if (js_p < js_end && *js_p == '=') js_p++;
        struct js_val r = js_add();
        int res = (l.type == JS_STR || r.type == JS_STR) ? !strcmp(l.str, r.str) : (l.num == r.num);
        l.type = JS_BOOL; l.num = eq ? res : !res;
    } else if (js_p < js_end && (*js_p == '<' || *js_p == '>')) {
        char op = *js_p++; int eq = 0; if (js_p < js_end && *js_p == '=') { eq = 1; js_p++; }
        struct js_val r = js_add();
        l.type = JS_BOOL;
        if (op == '<') l.num = eq ? (l.num <= r.num) : (l.num < r.num);
        else l.num = eq ? (l.num >= r.num) : (l.num > r.num);
    }
    return l;
}

static struct js_val js_expr(void) { return js_cmp(); }

static void js_skip_block(void) {
    js_skip();
    if (js_p < js_end && *js_p == '{') {
        int d = 1; js_p++;
        while (js_p < js_end && d > 0) {
            if (*js_p == '{') d++; else if (*js_p == '}') d--;
            js_p++;
        }
    } else {
        while (js_p < js_end && *js_p != ';') js_p++;
        if (js_p < js_end) js_p++;
    }
}

static void js_stmt(void) {
    js_skip();
    if (js_p >= js_end || js_returning) return;
    if (*js_p == '{') {
        js_p++;
        while (js_p < js_end && !js_returning) {
            js_skip(); if (js_p < js_end && *js_p == '}') { js_p++; break; }
            js_stmt();
        }
        return;
    }
    if (js_peek_kw("var") || js_peek_kw("let") || js_peek_kw("const")) {
        while (js_p < js_end && js_is_id(*js_p)) js_p++;
        js_expr(); js_skip(); if (js_p < js_end && *js_p == ';') js_p++;
        return;
    }
    if (js_peek_kw("return")) {
        js_p += 6; js_skip();
        if (js_p < js_end && *js_p != ';') js_ret_val = js_expr();
        js_returning = 1; js_skip(); if (js_p < js_end && *js_p == ';') js_p++;
        return;
    }
    if (js_peek_kw("function")) {
        js_p += 8; js_skip();
        if (n_js_funcs < MAX_JS_FUNCS) {
            int f = n_js_funcs++; memset(&js_funcs[f], 0, sizeof(js_funcs[0]));
            int i = 0; while (js_p < js_end && js_is_id(*js_p) && i < 31) js_funcs[f].name[i++] = *js_p++;
            js_skip(); if (js_p < js_end && *js_p == '(') js_p++;
            while (js_p < js_end && *js_p != ')') {
                js_skip();
                if (js_funcs[f].nparams < 4) {
                    int pi = 0;
                    while (js_p < js_end && js_is_id(*js_p) && pi < 31) js_funcs[f].params[js_funcs[f].nparams][pi++] = *js_p++;
                    js_funcs[f].nparams++;
                }
                js_skip(); if (js_p < js_end && *js_p == ',') js_p++;
            }
            if (js_p < js_end && *js_p == ')') js_p++;
            js_skip();
            if (js_p < js_end && *js_p == '{') {
                js_p++; js_funcs[f].body = js_p;
                int d = 1;
                while (js_p < js_end && d > 0) {
                    if (*js_p == '{') d++; else if (*js_p == '}') d--;
                    if (d > 0) js_p++;
                }
                js_funcs[f].blen = (size_t)(js_p - js_funcs[f].body);
                if (js_p < js_end && *js_p == '}') js_p++;
            }
        }
        return;
    }
    if (js_peek_kw("if")) {
        js_p += 2; js_skip(); if (js_p < js_end && *js_p == '(') js_p++;
        struct js_val cond = js_expr(); js_skip(); if (js_p < js_end && *js_p == ')') js_p++;
        if (cond.num) js_stmt(); else js_skip_block();
        if (js_peek_kw("else")) { js_p += 4; if (!cond.num) js_stmt(); else js_skip_block(); }
        return;
    }
    if (js_peek_kw("while")) {
        js_p += 5; js_skip(); if (js_p < js_end && *js_p == '(') js_p++;
        const char *cp = js_p; int guard = 0;
        while (guard++ < 1000 && !js_returning) {
            js_p = cp;
            struct js_val cond = js_expr(); js_skip(); if (js_p < js_end && *js_p == ')') js_p++;
            if (!cond.num) { js_skip_block(); break; }
            js_stmt();
        }
        return;
    }
    if (js_peek_kw("for")) {
        js_p += 3; js_skip(); if (js_p < js_end && *js_p == '(') js_p++;
        js_stmt(); /* init */
        const char *cp = js_p;
        while (js_p < js_end && *js_p != ';') js_p++;
        if (js_p < js_end) js_p++;
        const char *inc = js_p;
        while (js_p < js_end && *js_p != ')') js_p++;
        if (js_p < js_end) js_p++;
        const char *body = js_p;
        int guard = 0;
        while (guard++ < 1000 && !js_returning) {
            js_p = cp; struct js_val cond = js_expr();
            if (!cond.num) { js_p = body; js_skip_block(); break; }
            js_p = body; js_stmt();
            js_p = inc; js_expr();
        }
        return;
    }
    js_expr(); js_skip(); if (js_p < js_end && *js_p == ';') js_p++;
}

static void js_exec(const char *code, size_t len) {
    js_p = code; js_end = code + len; js_returning = 0;
    while (js_p < js_end && !js_returning) js_stmt();
}

static void js_reset(void) {
    n_js_vars = 0; n_js_funcs = 0; n_css_rules = 0; n_onclick = 0;
}

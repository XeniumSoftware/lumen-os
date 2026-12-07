#include "browser.h"
#include "gfx.h"
#include "lib.h"
#include "vfs.h"
#include "net.h"
#include "browser_css_js.h"
#include "wm.h"

#ifdef __x86_64__
#define ARCHSTR "64-bit"
#else
#define ARCHSTR "32-bit"
#endif

#define TB 30
#define BAR 44
#define URLN 128
#define HN 16
#define MAXH 96
#define MAXL 32
#define BLUE RGB(0, 90, 220)
#define INK  RGB(28, 28, 32)

static const char home_page[] =
 "<h1>Xenium OS Browser</h1>"
 "<p>Welcome. This is the web browser for Lumen OS.</p>"
 "<h2>Start here</h2>"
 "<ul><li><a href=\"xenium://about\">About Xenium</a></li>"
 "<li><a href=\"file:///home/user/site/index.html\">Local demo site</a></li>"
 "<li><a href=\"file:///etc/motd\">/etc/motd</a></li></ul>"
 "<p>Type a file path (like /home/user/readme.txt) or a xenium:// address in the bar above and press Enter. "
 "Use the up and down arrow keys to scroll.</p>";
static const char about_page[] =
 "<h1>About Xenium</h1>"
 "<p>Xenium OS Browser, build for Lumen OS " ARCHSTR ".</p>"
 "<hr><h2>Supported</h2>"
 "<ul><li>xenium:// pages and local files</li><li>Headings, paragraphs, lists, links, rules</li>"
 "<li>Back, forward, reload, scrolling</li></ul>"
 "<h2>Not yet</h2>"
 "<ul><li>http and https (http:// and https:// load (https is encrypted but the certificate is not checked))</li><li>Images, CSS, JavaScript</li></ul>"
 "<p><a href=\"xenium://home\">Back to start page</a></p>";
static const char err_net[] =
 "<h1>Can't reach that address</h1><p>That does not look like a web address. Try http://host/path, a file path, or xenium://home.</p>"
 "<p><a href=\"xenium://home\">Go to start page</a></p>";
static const char err_404[] =
 "<h1>Page not found</h1><p>Nothing exists at that address.</p><p><a href=\"xenium://home\">Go to start page</a></p>";

static char url[URLN], hist[HN][URLN], ed[URLN];
static int selall, hn, hp, edn, editing, scroll, total, viewh;
static struct { int x, y, w, h, l, oc; } hits[MAXH];
static int nh, nl;
static char links[MAXL][96];

/* ---------- navigation ---------- */
static int has(const char *s, const char *sub) { return strstr(s, sub) != 0; }
static void cpy(char *d, const char *s, size_t cap) { size_t l = strlen(s); if (l >= cap) l = cap - 1; memcpy(d, s, l); d[l] = 0; }

static void normalise(const char *in, char *out) {
    char t[URLN]; cpy(t, in, sizeof t);
    char *p = t; while (*p == ' ') p++;
    size_t l = strlen(p); while (l && p[l - 1] == ' ') p[--l] = 0;
    if (!strncmp(p, "xenium://", 9) || !strncmp(p, "file://", 7)) cpy(out, p, URLN);
    else if (!strncmp(p, "xenium:", 7)) { cpy(out, "xenium://", URLN); cpy(out + 9, p + 7, URLN - 9); }
    else if (p[0] == '/') { cpy(out, "file://", URLN); cpy(out + 7, p, URLN - 7); }
    else if (has(p, "://")) cpy(out, p, URLN);
    else if (vfs_lookup(vfs_lookup(vfs_root(), "/home/user"), p)) { cpy(out, "file:///home/user/", URLN); cpy(out + 18, p, URLN - 18); }
    else cpy(out, p[0] ? p : "xenium://home", URLN);
}
static void resolve(const char *href, char *out) {
    if (has(href, "://")) cpy(out, href, URLN);
    else if (href[0] == '/') { cpy(out, "file://", URLN); cpy(out + 7, href, URLN - 7); }
    else if (!strncmp(url, "http://", 7)) {
        char t[URLN]; cpy(t, url, URLN);
        if (href[0] == '/') { char *p = t + 7; while (*p && *p != '/') p++; *p = 0; }
        else { size_t l = strlen(t); char *q = t + 7; while (*q && *q != '/') q++; if (!*q) { t[l] = '/'; t[l + 1] = 0; l++; } l = strlen(t); while (l > 7 && t[l - 1] != '/') l--; t[l] = 0; }
        size_t l = strlen(t), r = strlen(href); if (l + r >= URLN) r = URLN - l - 1;
        memcpy(t + l, href, r); t[l + r] = 0; cpy(out, t, URLN);
    }
    else if (!strncmp(url, "file://", 7)) {
        size_t l = strlen(url); while (l > 7 && url[l - 1] != '/') l--;
        char t[URLN]; if (l >= URLN - 1) l = URLN - 2;
        memcpy(t, url, l); t[l] = 0;
        size_t r = strlen(href); if (l + r >= URLN) r = URLN - l - 1;
        memcpy(t + l, href, r); t[l + r] = 0; cpy(out, t, URLN);
    } else cpy(out, href, URLN);
}
/* ---- http:// pages: fetched in the background; the page shows "Loading" until the reply arrives ---- */
static enum { NP_NONE, NP_LOADING, NP_OK, NP_ERR } np_state;
static char np_url[URLN], np_err[120], np_page[700];
static uint8_t *np_body; static size_t np_len; static unsigned np_gen;
static void np_done(void *ctx, int status, const uint8_t *body, size_t len, const char *err) {
    if ((unsigned)(uintptr_t)ctx != np_gen) return;                    /* the user already went somewhere else */
    kfree(np_body); np_body = 0; np_len = 0;
    if (!status) { np_state = NP_ERR; cpy(np_err, err ? err : "failed", sizeof np_err); }
    else {
        if (len > 400000) len = 400000;
        np_body = kmalloc(len + 1);
        if (np_body) { memcpy(np_body, body, len); np_body[len] = 0; np_len = len; np_state = NP_OK; }
        else { np_state = NP_ERR; cpy(np_err, "out of memory", sizeof np_err); }
        if (status >= 400 && !len) { np_state = NP_ERR; cpy(np_err, "the server returned an error", sizeof np_err); }
    }
    wm_invalidate_app(2);
}
static void np_start(void) {
    np_gen++; np_state = NP_LOADING; cpy(np_url, url, URLN);
    http_get(url, np_done, (void *)(uintptr_t)np_gen);
}
static void go(const char *u, int push) {
    normalise(u, url);
    if (push) {
        if (hp < hn - 1) hn = hp + 1;
        if (hn == HN) { for (int i = 1; i < HN; i++) memcpy(hist[i - 1], hist[i], URLN); hn--; }
        cpy(hist[hn++], url, URLN); hp = hn - 1;
    }
    scroll = 0; editing = 0; page_js_ran = 0; cpy(ed, url, URLN); edn = strlen(ed);
    if (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8)) np_start(); else np_gen++;
}
void browser_init(void) { hn = hp = 0; go("xenium://home", 1); }

static const char *fetch(size_t *len, int *html) {
    const char *s; *html = 1;
    if (!strcmp(url, "xenium://home")) s = home_page;
    else if (!strcmp(url, "xenium://about")) s = about_page;
    else if (!strncmp(url, "file://", 7)) {
        struct vnode *f = vfs_lookup(vfs_root(), url + 7);
        if (!f || f->type != VF) { s = err_404; }
        else {
            *len = f->size; const char *d = f->data ? f->data : "";
            size_t i = 0; while (i < f->size && (d[i] == ' ' || d[i] == '\n')) i++;
            *html = (i < f->size && d[i] == '<');
            return d;
        }
    } else if (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8)) {
        if (np_state == NP_OK && np_body && !strcmp(np_url, url)) {
            *len = np_len; size_t i = 0; while (i < np_len && (np_body[i] == ' ' || np_body[i] == '\n' || np_body[i] == '\r')) i++;
            *html = (i < np_len && np_body[i] == '<');
            return (const char *)np_body;
        }
        if (np_state == NP_LOADING) strcpy(np_page, "<h1>Loading...</h1><p>Waiting for the server.</p>");
        else { strcpy(np_page, "<h1>Can't load this page</h1><p>"); strcpy(np_page + strlen(np_page), np_err); strcpy(np_page + strlen(np_page), "</p><p><a href=\"xenium://home\">Go to start page</a></p>"); }
        s = np_page;
    } else if (has(url, "://") || has(url, ".")) s = err_net;
    else s = err_404;
    *len = strlen(s);
    if (*html && s != np_page) {
        if (!page_js_ran) {
            page_len = *len < PAGE_CAP - 1 ? *len : PAGE_CAP - 1;
            memcpy(page_buf, s, page_len); page_buf[page_len] = 0;
            js_reset();
            /* Run <script> blocks once on load */
            for (size_t i = 0; i + 8 < page_len; i++) {
                if (!strncmp(page_buf + i, "<script>", 8) || !strncmp(page_buf + i, "<script ", 8)) {
                    size_t j = i + 7; while (j < page_len && page_buf[j] != '>') j++;
                    if (j < page_len) j++;
                    size_t k = j; while (k + 9 <= page_len && strncmp(page_buf + k, "</script>", 9)) k++;
                    js_exec(page_buf + j, k - j);
                    i = k + 8;
                }
            }
            page_js_ran = 1;
        }
        *len = page_len;
        return page_buf;
    }
    return s;
}

/* ---------- layout / render ---------- */
static int lx0, ly0, lbot, lmaxw, lcx, lcy, lfont, lind, llink, loc, lcurh, lskip, ldraw;
static uint32_t lcol;
static struct css_style cur_st, st_stack[16];
static int st_sp;
static int lh(void) { return fonts[lfont].h + 8; }
static void newline(void) { if (lcx > 0) { lcy += lcurh; lcx = 0; } }
static int visible(int hh) { return ldraw && lcy >= ly0 && lcy + hh <= lbot; }
static void word(const char *w) {
    int ww = gfx_text_w(lfont, w), sp = gfx_text_w(lfont, " "), hh = lh();
    if (lcx > 0 && lcx + ww > lmaxw - lind) newline();
    int x = lx0 + lind + lcx;
    if (lcx == 0 && cur_st.has_align) {
        if (cur_st.align == 1) x = lx0 + (lmaxw - ww) / 2;
        else if (cur_st.align == 2) x = lx0 + lmaxw - ww;
    }
    if (visible(hh)) {
        if (cur_st.has_bg) gfx_rect(x - 2, lcy - 2, ww + 4, hh, cur_st.bg, 255);
        if (cur_st.has_border) {
            gfx_rect(x - 3, lcy - 3, ww + 6, 1, cur_st.border_col, 255);
            gfx_rect(x - 3, lcy + hh - 2, ww + 6, 1, cur_st.border_col, 255);
        }
        gfx_text(lfont, x, lcy, w, lcol, 255);
        if (llink >= 0 || loc >= 0) {
            if (llink >= 0) gfx_rect(x, lcy + hh - 6, ww, 1, lcol, 255);
            if (nh < MAXH) hits[nh++] = (typeof(hits[0])){ x, lcy, ww, hh, llink, loc };
        }
    }
    lcx += ww + sp; lcurh = hh;
}
static void tagname(const char *t, char *name, int *closing) {
    int i = 0; *closing = 0;
    if (*t == '/') { *closing = 1; t++; }
    while (*t && *t != ' ' && *t != '/' && *t != '>' && i < 11) { char c = *t++; name[i++] = (c >= 'A' && c <= 'Z') ? c + 32 : c; }
    name[i] = 0;
}
static char unicode_to_ascii(uint32_t cp) {
    if (cp >= 32 && cp < 127) return (char)cp;
    if (cp == 0xA0) return ' ';
    if (cp == 0x2013 || cp == 0x2014) return '-';
    if (cp == 0x2018 || cp == 0x2019) return '\'';
    if (cp == 0x201C || cp == 0x201D) return '"';
    if (cp == 0x2022) return '*';
    if (cp == 0x2026) return '.';
    if (cp == 0x20AC) return 'E';
    if (cp == 0xA9) return 'C';
    if (cp == 0xAE) return 'R';
    /* Latin-1 Supplement (0xC0..0xFF) */
    static const char l1[] =
        "AAAAAAACEEEEIIII"
        "DNOOOOOxOUUUUYTs"
        "aaaaaaaceeeeiiii"
        "dnooooo/ouuuuyty";
    if (cp >= 0xC0 && cp <= 0xFF) return l1[cp - 0xC0];
    /* Latin Extended-A (0x100..0x17F) */
    static const char lxa[] =
        "AaAaAaCcCcCcCcDd"
        "DdEeEeEeEeEeGgGg"
        "GgGgHhHhIiIiIiIi"
        "IiJjJjKkLlLlLlLl"
        "LlNnNnNnNnOoOoOo"
        "OoRrRrRrSsSsSsSs"
        "TtTtTtUuUuUuUuUu"
        "UuWwYyYZzZzZz";
    if (cp >= 0x100 && cp <= 0x17E) return lxa[cp - 0x100];
    return '?';
}

static int decode_entity(const char *s, size_t n, size_t *adv, uint32_t *cp) {
    if (n < 3 || s[0] != '&') return 0;
    size_t i = 1;
    while (i < n && i < 12 && s[i] != ';' && s[i] != ' ' && s[i] != '<') i++;
    if (i >= n || s[i] != ';') return 0;
    *adv = i + 1;
    if (s[1] == '#') {
        uint32_t v = 0;
        if (s[2] == 'x' || s[2] == 'X') {
            for (size_t k = 3; k < i; k++) {
                int h = css_hex(s[k]); if (h < 0) return 0;
                v = (v << 4) | (uint32_t)h;
            }
        } else {
            for (size_t k = 2; k < i; k++) {
                if (s[k] < '0' || s[k] > '9') return 0;
                v = v * 10 + (uint32_t)(s[k] - '0');
            }
        }
        *cp = v; return 1;
    }
    size_t len = i - 1;
    if (len == 3 && !strncmp(s + 1, "amp", 3)) { *cp = '&'; return 1; }
    if (len == 2 && !strncmp(s + 1, "lt", 2)) { *cp = '<'; return 1; }
    if (len == 2 && !strncmp(s + 1, "gt", 2)) { *cp = '>'; return 1; }
    if (len == 4 && !strncmp(s + 1, "quot", 4)) { *cp = '"'; return 1; }
    if (len == 4 && !strncmp(s + 1, "apos", 4)) { *cp = '\''; return 1; }
    if (len == 4 && !strncmp(s + 1, "nbsp", 4)) { *cp = ' '; return 1; }
    if (len == 5 && !strncmp(s + 1, "ndash", 5)) { *cp = 0x2013; return 1; }
    if (len == 5 && !strncmp(s + 1, "mdash", 5)) { *cp = 0x2014; return 1; }
    if (len == 5 && !strncmp(s + 1, "lsquo", 5)) { *cp = 0x2018; return 1; }
    if (len == 5 && !strncmp(s + 1, "rsquo", 5)) { *cp = 0x2019; return 1; }
    if (len == 5 && !strncmp(s + 1, "ldquo", 5)) { *cp = 0x201C; return 1; }
    if (len == 5 && !strncmp(s + 1, "rdquo", 5)) { *cp = 0x201D; return 1; }
    if (len == 6 && !strncmp(s + 1, "hellip", 6)) { *cp = 0x2026; return 1; }
    if (len == 4 && !strncmp(s + 1, "copy", 4)) { *cp = 0xA9; return 1; }
    if (len == 3 && !strncmp(s + 1, "reg", 3)) { *cp = 0xAE; return 1; }
    if (len == 4 && !strncmp(s + 1, "euro", 4)) { *cp = 0x20AC; return 1; }
    return 0;
}

static void attr_get(const char *tag, const char *attr, char *out, size_t cap) {
    out[0] = 0;
    char pat[32]; size_t al = strlen(attr); if (al > 28) return;
    memcpy(pat, attr, al); pat[al] = '='; pat[al + 1] = 0;
    const char *p = strstr(tag, pat);
    if (!p) return;
    p += al + 1;
    char q = (*p == '"' || *p == '\'') ? *p++ : 0;
    size_t i = 0;
    while (*p && (q ? *p != q : (*p != ' ' && *p != '>')) && i < cap - 1) out[i++] = *p++;
    out[i] = 0;
}
static void layout(const char *s, size_t n, int html) {
    char wb[64]; int wn = 0;
    memset(&cur_st, 0, sizeof(cur_st)); st_sp = 0; loc = -1; n_onclick = 0;
    #define FLUSH() do { if (wn) { wb[wn] = 0; if (!lskip) word(wb); wn = 0; } } while (0)
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (html && c == '<') {
            FLUSH();
            size_t j = i + 1; while (j < n && s[j] != '>') j++;
            char tag[256]; size_t tl = j - i - 1; if (tl > 255) tl = 255;
            memcpy(tag, s + i + 1, tl); tag[tl] = 0;
            char nm[12]; int cl; tagname(tag, nm, &cl);
            if (!strcmp(nm, "style") && !cl) {
                size_t k = j + 1;
                while (k + 8 <= n && strncmp(s + k, "</style>", 8)) k++;
                css_parse_sheet(s + j + 1, k - (j + 1));
                i = k + 7; continue;
            }
            if (!strcmp(nm, "title") || !strcmp(nm, "style") || !strcmp(nm, "script")) { lskip = !cl; i = j; continue; }
            if (!cl) {
                if (st_sp < 16) st_stack[st_sp++] = cur_st;
                char id[32], cls[32], inl[160], oc[160];
                attr_get(tag, "id", id, sizeof(id));
                attr_get(tag, "class", cls, sizeof(cls));
                attr_get(tag, "style", inl, sizeof(inl));
                attr_get(tag, "onclick", oc, sizeof(oc));
                css_apply(nm, id, cls, inl, &cur_st);
                if (cur_st.has_color) lcol = cur_st.color;
                if (cur_st.has_font) lfont = cur_st.font;
                if (cur_st.has_bold && cur_st.bold && lfont == FONT_REGULAR) lfont = FONT_BOLD;
                if (cur_st.mt + cur_st.pt > 0) { newline(); lcy += cur_st.mt + cur_st.pt; }
                if (cur_st.ml + cur_st.pl > 0) lind += cur_st.ml + cur_st.pl;
                if (oc[0] && n_onclick < MAX_ONCLICK) {
                    cpy(onclicks[n_onclick], oc, 160);
                    loc = n_onclick++;
                }
            }
            if (!strcmp(nm, "h1") || !strcmp(nm, "h2")) {
                newline(); if (lcy > ly0 - scroll) lcy += 8;
                if (!cl) { if (!cur_st.has_font) lfont = nm[1] == '1' ? FONT_TITLE : FONT_BOLD; }
                else { lfont = FONT_REGULAR; lcy += 6; }
            } else if (!strcmp(nm, "p") || !strcmp(nm, "div")) { newline(); if (!cl) lcy += 6; }
            else if (!strcmp(nm, "br")) newline();
            else if (!strcmp(nm, "ul") || !strcmp(nm, "ol")) { newline(); lind = cl ? 0 : 28; }
            else if (!strcmp(nm, "li") && !cl) { newline(); if (visible(lh())) gfx_circle(lx0 + 12, lcy + lh() / 2 - 2, 3, INK, 255); }
            else if (!strcmp(nm, "hr")) { newline(); if (visible(4)) gfx_rect(lx0, lcy + 4, lmaxw, 1, RGB(200, 202, 210), 255); lcy += 12; }
            else if (!strcmp(nm, "a")) {
                if (cl) { llink = -1; lcol = INK; }
                else {
                    char *h = strstr(tag, "href=\"");
                    if (h && nl < MAXL) {
                        h += 6; int k = 0; while (h[k] && h[k] != '"' && k < 95) { links[nl][k] = h[k]; k++; }
                        links[nl][k] = 0; llink = nl++; if (!cur_st.has_color) lcol = BLUE;
                    }
                }
            }
            if (cl) {
                if (cur_st.mb + cur_st.pb > 0) { newline(); lcy += cur_st.mb + cur_st.pb; }
                if (st_sp > 0) cur_st = st_stack[--st_sp];
                lcol = cur_st.has_color ? cur_st.color : (llink >= 0 ? BLUE : INK);
                lfont = cur_st.has_font ? cur_st.font : (cur_st.has_bold && cur_st.bold ? FONT_BOLD : FONT_REGULAR);
                lind = cur_st.ml + cur_st.pl;
                loc = -1;
            }
            i = j;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            FLUSH();
            if (!html && c == '\n') { if (lcx == 0) lcy += lh() / 2; newline(); }
        } else if ((unsigned char)c >= 32 && wn < 62) {
            if (html && c == '&') {
                size_t adv = 0; uint32_t cp = 0;
                if (decode_entity(s + i, n - i, &adv, &cp)) {
                    i += adv - 1;
                    if (cp == ' ' || cp == 0xA0) { FLUSH(); continue; }
                    c = unicode_to_ascii(cp);
                }
            } else if ((unsigned char)c >= 0x80) {
                unsigned char u0 = (unsigned char)c;
                uint32_t cp = '?';
                if ((u0 & 0xE0) == 0xC0 && i + 1 < n) {
                    cp = ((u0 & 0x1F) << 6) | ((unsigned char)s[i + 1] & 0x3F);
                    i += 1;
                } else if ((u0 & 0xF0) == 0xE0 && i + 2 < n) {
                    cp = ((u0 & 0x0F) << 12) | (((unsigned char)s[i + 1] & 0x3F) << 6) | ((unsigned char)s[i + 2] & 0x3F);
                    i += 2;
                } else if ((u0 & 0xF8) == 0xF0 && i + 3 < n) {
                    cp = ((u0 & 0x07) << 18) | (((unsigned char)s[i + 1] & 0x3F) << 12) | (((unsigned char)s[i + 2] & 0x3F) << 6) | ((unsigned char)s[i + 3] & 0x3F);
                    i += 3;
                }
                c = unicode_to_ascii(cp);
            }
            if ((unsigned char)c >= 32 && (unsigned char)c < 127) wb[wn++] = c;
        }
    }
    FLUSH();
    newline();
}

static void button(int cx, int cy, const char *g, int on) {
    gfx_circle(cx, cy, 13, on ? RGB(214, 216, 224) : RGB(232, 233, 238), 255);
    gfx_text(FONT_BOLD, cx - gfx_text_w(FONT_BOLD, g) / 2, cy - 9, g, on ? RGB(50, 50, 58) : RGB(170, 172, 180), 255);
}

void browser_draw(int x, int y, int w, int h, int maxed) {
    (void)maxed;
    int by = y + TB + 1;
    gfx_rect(x, by, w, BAR, RGB(240, 240, 244), 255);
    gfx_rect(x, by + BAR, w, 1, 0x000000, 28);
    int cy = by + BAR / 2;
    button(x + 22, cy, "<", hp > 0); button(x + 54, cy, ">", hp < hn - 1); button(x + 86, cy, "R", 1);
    int fx = x + 112, fw = w - 128;
    gfx_rrect(fx, cy - 14, fw, 28, 14, editing ? RGB(10, 110, 255) : RGB(205, 207, 214), 255);
    gfx_rrect(fx + 1, cy - 13, fw - 2, 26, 13, 0xFFFFFF, 255);
    char buf[URLN + 2]; cpy(buf, editing ? ed : url, URLN);
    if (editing && !selall) { size_t l = strlen(buf); buf[l] = '_'; buf[l + 1] = 0; }
    char *t = buf; while (gfx_text_w(FONT_REGULAR, t) > fw - 28 && *t) t++;
    if (editing && selall) gfx_rect(fx + 12, cy - 10, gfx_text_w(FONT_REGULAR, t) + 4, 20, RGB(176, 208, 255), 255);
    gfx_text(FONT_REGULAR, fx + 14, cy - 9, t, INK, 255);

    size_t n; int html; const char *src = fetch(&n, &html);
    lx0 = x + 28; ly0 = by + BAR + 12; lbot = y + h - 6; lmaxw = w - 60;
    viewh = lbot - ly0;
    lcx = 0; lcy = ly0 - scroll; lfont = FONT_REGULAR; lind = 0; llink = -1; lcurh = lh(); lskip = 0; ldraw = 1; lcol = INK;
    nh = 0; nl = 0;
    layout(src, n, html);
    total = lcy - (ly0 - scroll);
    int maxs = total > viewh ? total - viewh : 0;
    if (scroll > maxs) scroll = maxs;
    if (total > viewh) {
        int th = viewh * viewh / total; if (th < 24) th = 24;
        int ty = ly0 + (maxs ? scroll * (viewh - th) / maxs : 0);
        gfx_rrect(x + w - 10, ty, 5, th, 2, RGB(150, 152, 162), 255);
    }
}

void browser_click(int mx, int my, int wx, int wy, int ww) {
    int by = wy + TB + 1, cy = by + BAR / 2;
    if (my >= by && my < by + BAR) {
        int dy = my - cy;
        for (int i = 0; i < 3; i++) {
            int dx = mx - (wx + 22 + 32 * i);
            if (dx * dx + dy * dy <= 169) {
                if (i == 0 && hp > 0) { hp--; go(hist[hp], 0); }
                else if (i == 1 && hp < hn - 1) { hp++; go(hist[hp], 0); }
                else if (i == 2) { char u[URLN]; cpy(u, url, URLN); go(u, 0); }
                return;
            }
        }
        if (mx >= wx + 112 && mx < wx + ww - 16) { if (!editing) { editing = 1; cpy(ed, url, URLN); edn = strlen(ed); selall = 1; } }
        else editing = 0;
        return;
    }
    editing = 0;
    for (int i = 0; i < nh; i++)
        if (mx >= hits[i].x && mx < hits[i].x + hits[i].w && my >= hits[i].y && my < hits[i].y + hits[i].h) {
            if (hits[i].oc >= 0) { js_exec(onclicks[hits[i].oc], strlen(onclicks[hits[i].oc])); return; }
            if (hits[i].l >= 0) { char u[URLN]; resolve(links[hits[i].l], u); go(u, 1); return; }
        }
}

void browser_key(char c) {
    int maxs = total > viewh ? total - viewh : 0;
    if (c == 0x1C) { scroll -= 48; if (scroll < 0) scroll = 0; return; }
    if (c == 0x1D) { scroll += 48; if (scroll > maxs) scroll = maxs; return; }
    if (!editing) {
        if (c == 0x1E && hp > 0) { hp--; go(hist[hp], 0); return; }
        if (c == 0x1F && hp < hn - 1) { hp++; go(hist[hp], 0); return; }
        if (c >= 32 && c < 127) { editing = 1; edn = 0; ed[0] = 0; selall = 0; }
        else return;
    }
    if (selall && c != '\n') { edn = 0; ed[0] = 0; selall = 0; if (c == '\b') return; }
    if (c == '\n') { char u[URLN]; cpy(u, ed, URLN); go(u, 1); }
    else if (c == '\b') { if (edn > 0) ed[--edn] = 0; }
    else if (c >= 32 && c < 127 && edn < URLN - 2) { ed[edn++] = c; ed[edn] = 0; }
}

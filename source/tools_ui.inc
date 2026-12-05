/* =========================================================== Tools: disc copy, saves, space, search
 * (included by main.c — uses its drawing helpers and state) */

enum { TS_HUB, TS_DISC, TS_SAVES, TS_SPACE, TS_SEARCH, TS_DL, TS_UPD, TS_NET, TS_RP, TS_SYS, TS_SYSINFO };
#define TL_N 10
#define TL_COLS 5
static int tl_scr, tl_sel, ops_ret_tools;
static float tl_anim;

/* writable destination drives (HDD + USB) */
static int tl_dests[MAX_VOL], tl_ndest;
static void tl_scan_dests(void)
{
    tl_ndest = 0;
    for (int i = 0; i < vol_count; i++) if (vols[i].writable && (vols[i].kind == 0 || vols[i].kind == 1)) tl_dests[tl_ndest++] = i;
}

static texture_t load_png_vfs(const char *path)
{
    vfs_file_t *f = vfs_open_read(path);
    if (!f) return NULL;
    uint64_t sz = vfs_size(f);
    texture_t t = NULL;
    if (sz > 8 && sz < 4 * 1024 * 1024) {
        uint8_t *b = malloc((size_t)sz);
        if (b && vfs_read(f, b, (uint32_t)sz) == (int64_t)sz) t = gfx_load_png_buffer(b, (uint32_t)sz);
        free(b);
    }
    vfs_close(f);
    return t;
}

static void tl_title(const char *t, const char *sub)
{
    L_text(28, 22, t, 24, 1, C_TEXT, ALIGN_LEFT);
    if (sub) L_text_fit(SCR_W - 28, 30, 520, sub, 12, 0, C_DIM, ALIGN_RIGHT);
}

static void tl_spinner(float cx, float cy)
{
    float tt = gfx_frame() / 60.0f;
    for (int i = 0; i < 8; i++) { float an = tt * 5 + i * 0.785f; gfx_circle(cx + cosf(an) * 12, cy + sinf(an) * 12, 2.4f, WITH_ALPHA(C_TEXT, 40 + i * 26)); }
}

/* ---------------------------------------------------------------- hub (4 x 2 tiles) */
static const int tl_items[TL_N][2] = { { S_T_DISC, S_T_DISC_D }, { S_T_SAVES, S_T_SAVES_D }, { S_T_SPACE, S_T_SPACE_D }, { S_T_SEARCH, S_T_SEARCH_D },
                                       { S_T_DL, S_T_DL_D }, { S_T_UPD, S_T_UPD_D }, { S_T_NET, S_T_NET_D }, { S_T_RP, S_T_RP_D }, { S_T_SYS, S_T_SYS_D }, { S_T_SI, S_T_SI_D } };
static const uint32_t tl_cols[TL_N][2] = {
    { RGBA8(64, 120, 255, 255), RGBA8(150, 70, 255, 255) }, { RGBA8(40, 200, 150, 255), RGBA8(40, 120, 200, 255) },
    { RGBA8(255, 160, 60, 255), RGBA8(224, 70, 110, 255) }, { RGBA8(180, 90, 255, 255), RGBA8(70, 120, 255, 255) },
    { RGBA8(30, 190, 220, 255), RGBA8(60, 100, 230, 255) }, { RGBA8(240, 90, 160, 255), RGBA8(130, 60, 230, 255) },
    { RGBA8(90, 200, 90, 255), RGBA8(30, 140, 160, 255) }, { RGBA8(70, 90, 240, 255), RGBA8(30, 200, 255, 255) }, { RGBA8(120, 130, 150, 255), RGBA8(60, 70, 90, 255) }, { RGBA8(60, 200, 160, 255), RGBA8(30, 150, 170, 255) } };

static void draw_tools_hub(void)
{
    tl_title(T(S_TOOLS), NULL);
    const float m = 26, gap = 12, cw = (SCR_W - 2 * m - (TL_COLS - 1) * gap) / TL_COLS, ch = 168, gy = 80;
    for (int i = 0; i < TL_N; i++) {
        float x = m + (i % TL_COLS) * (cw + gap), y = gy + (i / TL_COLS) * (ch + gap) + (1 - tl_anim) * 24;
        int on = i == tl_sel;
        uint32_t ca = tl_cols[i][0], cb = tl_cols[i][1];
        if (on) gfx_glow(MXP(x + cw / 2), y + ch / 2, cw * 0.7f, WITH_ALPHA(ca, 90));
        if (on) L_rrect_grad(x, y, cw, ch, 18, WITH_ALPHA(ca, 235), WITH_ALPHA(cb, 235));
        else L_rrect(x, y, cw, ch, 18, C_PANEL);
        L_border(x, y, cw, ch, 18, on ? 2 : 1, on ? RGBA8(255, 255, 255, 170 + (int)(sinf(gfx_frame() * 0.1f) * 60)) : C_EDGE);
        float ix = MXP(x + 36), iy = y + 38;
        gfx_circle(ix, iy, 20, on ? RGBA8(255, 255, 255, 60) : WITH_ALPHA(ca, 70));
        gfx_circle(ix, iy, 12, on ? RGBA8(255, 255, 255, 90) : WITH_ALPHA(ca, 120));
        gfx_circle(ix, iy, 4, on ? C_TEXT : ca);
        L_text_fit(x + 16, y + 74, cw - 28, T(tl_items[i][0]), 15, 1, C_TEXT, ALIGN_LEFT);
        /* two-line description */
        char d[200]; snprintf(d, sizeof(d), "%s", T(tl_items[i][1]));
        L_text_fit(x + 16, y + 102, cw - 28, d, 10, 0, on ? C_TEXT : C_DIM, ALIGN_LEFT);
    }
    if (dl_active()) {
        char m2[96]; snprintf(m2, sizeof(m2), "%s", T(S_DL_RUNNING));
        L_text(SCR_W - 28, 30, m2, 11, 1, RGBA8(120, 220, 255, 255), ALIGN_RIGHT);
    }
}

/* ---------------------------------------------------------------- disc copy */
static disc_info_t dc_info;
static volatile int dc_state;      /* 0 probing, 1 found, 2 none */
static sys_ppu_thread_t dc_thr; static int dc_thr_on;
static int dc_fmt, dc_dest, dc_row;

static void dc_thread(void *a) { (void)a; dc_state = disc_probe(&dc_info) == 0 ? 1 : 2; sysThreadExit(0); }

static void dc_start_probe(void)
{
    if (dc_thr_on) { u64 rv; sysThreadJoin(dc_thr, &rv); dc_thr_on = 0; }
    dc_state = 0; dc_row = 0; dc_fmt = 0;
    if (sysThreadCreate(&dc_thr, dc_thread, NULL, 1100, 0x20000, THREAD_JOINABLE, "discprobe") == 0) dc_thr_on = 1;
    else dc_state = 2;
}

static const char *dc_subdir(void)
{
    switch (dc_info.type) {
        case DISC_PS3: return dc_fmt ? "GAMES" : "PS3ISO";
        case DISC_PS2: return "PS2ISO";
        case DISC_PS1: return "PSXISO";
    }
    return "ISO";
}

static void draw_tools_disc(void)
{
    tl_title(T(S_T_DISC), T(S_T_DISC_D));
    float x = 120, y = 92, w = SCR_W - 240, h = 330;
    L_rrect(x, y, w, h, 20, C_PANEL);
    L_border(x, y, w, h, 20, 1, C_EDGE);
    if (dc_state == 0) { tl_spinner(SCR_W / 2, y + 120); gfx_text(SCR_W / 2, y + 160, T(S_DISC_READING), 14, 0, C_DIM, ALIGN_CENTER); return; }
    if (dc_state == 2) {
        draw_result_icon(SCR_W / 2, y + 110, 0, RGBA8(255, 180, 60, 255));
        gfx_text(SCR_W / 2, y + 160, T(S_DISC_NONE), 15, 1, C_TEXT, ALIGN_CENTER);
        return;
    }
    /* disc card */
    uint32_t pc = dc_info.type == DISC_PS3 ? RGBA8(64, 120, 255, 255) : dc_info.type == DISC_PS2 ? RGBA8(60, 90, 220, 255) :
                  dc_info.type == DISC_PS1 ? RGBA8(150, 150, 170, 255) : RGBA8(120, 120, 140, 255);
    float dcx = MXP(x + 80), dcy = y + 80;
    gfx_glow(dcx, dcy, 70, WITH_ALPHA(pc, 90));
    gfx_circle(dcx, dcy, 48, RGBA8(210, 214, 235, 255));
    gfx_circle(dcx, dcy, 44, WITH_ALPHA(pc, 230));
    gfx_circle(dcx, dcy, 14, RGBA8(230, 232, 245, 255));
    gfx_circle(dcx, dcy, 6, RGBA8(20, 20, 40, 255));
    L_text_fit(x + 150, y + 36, w - 180, dc_info.title, 20, 1, C_TEXT, ALIGN_LEFT);
    char nfo[200], sz[32];
    fmt_size(dc_info.bytes, sz, sizeof(sz));
    snprintf(nfo, sizeof(nfo), "%s %s   \xC2\xB7   %s %s   \xC2\xB7   %s", T(S_DISC_TYPE), disc_type_name(dc_info.type),
             T(S_DISC_ID), dc_info.id[0] ? dc_info.id : "-", sz);
    L_text_fit(x + 150, y + 70, w - 180, nfo, 12, 0, C_DIM, ALIGN_LEFT);
    if (dc_info.type == DISC_PS2) L_text_fit(x + 150, y + 92, w - 180, T(S_DISC_PS2NOTE), 11, 0, RGBA8(255, 190, 120, 255), ALIGN_LEFT);

    /* options */
    const char *fmt = dc_info.is_cd ? T(S_FMT_BIN) : (dc_info.type == DISC_PS3 && dc_fmt) ? T(S_FMT_FOLDER) : T(S_FMT_ISO);
    char dest[300] = "-";
    if (tl_ndest) {
        volume_t *v = &vols[tl_dests[dc_dest % tl_ndest]];
        snprintf(dest, sizeof(dest), "%s  \xC2\xB7  %s%s%s", v->label, v->root, v->root[strlen(v->root) - 1] == '/' ? "" : "/", dc_subdir());
    } else snprintf(dest, sizeof(dest), "%s", T(S_NO_USB));
    const char *lab[3] = { T(S_DISC_FMT), T(S_DISC_DEST), NULL };
    const char *val[3] = { fmt, dest, NULL };
    for (int r = 0; r < 3; r++) {
        float ry = y + 150 + r * 52;
        int on = r == dc_row;
        if (r == 2) {
            float bw = 240, bx = SCR_W / 2 - bw / 2;
            if (on) gfx_rrect_grad(bx, ry + 4, bw, 40, 20, C_ACC1, C_ACC2); else gfx_rrect(bx, ry + 4, bw, 40, 20, RGBA8(255, 255, 255, 20));
            gfx_text(SCR_W / 2, ry + 15, T(S_DISC_START), 15, 1, C_TEXT, ALIGN_CENTER);
            continue;
        }
        if (on) L_rrect(x + 20, ry, w - 40, 44, 14, WITH_ALPHA(C_ACC1, 120));
        L_text(x + 40, ry + 14, lab[r], 13, 1, on ? C_TEXT : C_DIM, ALIGN_LEFT);
        int can = r == 0 ? (dc_info.type == DISC_PS3) : tl_ndest > 1;
        char v[340]; snprintf(v, sizeof(v), can ? "\xE2\x97\x80  %s  \xE2\x96\xB6" : "%s", val[r]);
        L_text_fit(x + w - 40, ry + 14, w - 220, v, 13, 0, C_TEXT, ALIGN_RIGHT);
    }
}

static void tl_start_disc(void)
{
    if (!tl_ndest) { show_toast(T(S_NO_USB)); return; }
    volume_t *v = &vols[tl_dests[dc_dest % tl_ndest]];
    if (dc_info.type == DISC_PS3 && !dc_fmt && vfs_backend(v->root) != VFS_NATIVE) { show_toast(T(S_DISC_NATIVE)); return; }
    char d[1024];
    path_join(d, sizeof(d), v->root, dc_subdir());
    vfs_mkdir(d);
    ops_ret_tools = 1;
    if (ops_start_disc(dc_info.type == DISC_PS3 && dc_fmt, d)) open_modal(UI_PROGRESS_OPS);
    else ops_ret_tools = 0;
}

static void handle_tools_disc(void)
{
    uint32_t L = RTL() ? B_RIGHT : B_LEFT, R = RTL() ? B_LEFT : B_RIGHT;
    if (in_pressed & B_CANCEL) { tl_scr = TS_HUB; return; }
    if (in_pressed & B_SELECT) { dc_start_probe(); return; }
    if (dc_state != 1) { if (in_pressed & B_OK) dc_start_probe(); return; }
    if (in_active & B_UP) dc_row = (dc_row + 2) % 3;
    if (in_active & B_DOWN) dc_row = (dc_row + 1) % 3;
    int d = (in_pressed & R) ? 1 : (in_pressed & L) ? -1 : 0;
    if (d && dc_row == 0 && dc_info.type == DISC_PS3) dc_fmt = !dc_fmt;
    if (d && dc_row == 1 && tl_ndest) dc_dest = (dc_dest + d + tl_ndest) % tl_ndest;
    if (in_pressed & B_OK) {
        if (dc_row == 0 && dc_info.type == DISC_PS3) dc_fmt = !dc_fmt;
        else if (dc_row == 1 && tl_ndest) dc_dest = (dc_dest + 1) % tl_ndest;
        else if (dc_row == 2) tl_start_disc();
    }
}

/* ---------------------------------------------------------------- save data */
#define SV_MAX 512
typedef struct { char path[512]; char dir[64]; char title[128]; char sub[128]; char user[16]; int marked; } save_t;
static save_t *sv; static int sv_n, sv_sel, sv_top, sv_tab, sv_dest;
static char sv_user[16] = "00000001";
static texture_t sv_icon; static int sv_icon_for = -1;

static void sv_add(const char *dir, const char *name, const char *user)
{
    if (sv_n >= SV_MAX) return;
    save_t *s = &sv[sv_n];
    memset(s, 0, sizeof(*s));
    path_join(s->path, sizeof(s->path), dir, name);
    snprintf(s->dir, sizeof(s->dir), "%s", name);
    snprintf(s->user, sizeof(s->user), "%s", user ? user : "");
    char sfo[600]; path_join(sfo, sizeof(sfo), s->path, "PARAM.SFO");
    if (!vfs_exists(sfo)) return;
    snprintf(s->title, sizeof(s->title), "%s", name);
    int nf = sfo_load(sfo, sfo_fields, SFO_MAX_FIELDS);
    if (nf > 0) {
        for (int i = 0; i < nf; i++) {
            if (!strcmp(sfo_fields[i].key, "TITLE")) snprintf(s->title, sizeof(s->title), "%s", sfo_fields[i].value);
            if (!strcmp(sfo_fields[i].key, "SUB_TITLE")) snprintf(s->sub, sizeof(s->sub), "%s", sfo_fields[i].value);
        }
        for (char *p = s->title; *p; p++) if (*p == '\n') *p = ' ';
    }
    sv_n++;
}

static int sv_cmp(const void *a, const void *b) { return strcasecmp(((const save_t *)a)->title, ((const save_t *)b)->title); }

static void sv_scan(void)
{
    if (!sv) sv = calloc(SV_MAX, sizeof(save_t));
    if (!sv) return;
    sv_n = 0; sv_sel = 0; sv_top = 0;
    if (sv_icon) { gfx_free_texture(sv_icon); sv_icon = NULL; } sv_icon_for = -1;
    vfs_entry_t *e = malloc(sizeof(vfs_entry_t) * 1024);
    if (!e) return;
    if (sv_tab == 0) {
        vfs_entry_t *u = malloc(sizeof(vfs_entry_t) * 32);
        int nu = u ? vfs_list("/dev_hdd0/home", u, 32) : 0, best = -1;
        for (int k = 0; k < nu; k++) {
            if (!u[k].is_dir) continue;
            char d[256]; snprintf(d, sizeof(d), "/dev_hdd0/home/%s/savedata", u[k].name);
            int n = vfs_list(d, e, 1024), before = sv_n;
            for (int i = 0; i < n; i++) if (e[i].is_dir) sv_add(d, e[i].name, u[k].name);
            if (sv_n - before > best) { best = sv_n - before; snprintf(sv_user, sizeof(sv_user), "%s", u[k].name); }
        }
        free(u);
    } else {
        for (int k = 0; k < tl_ndest; k++) {
            volume_t *v = &vols[tl_dests[k]];
            if (v->kind != 1) continue;
            char d[256]; path_join(d, sizeof(d), v->root, "PS3/SAVEDATA");
            int n = vfs_list(d, e, 1024);
            for (int i = 0; i < n; i++) if (e[i].is_dir) sv_add(d, e[i].name, v->label);
        }
    }
    free(e);
    qsort(sv, sv_n, sizeof(save_t), sv_cmp);
}

static int sv_usb[MAX_VOL], sv_nusb;
static void sv_scan_usb(void) { sv_nusb = 0; for (int k = 0; k < tl_ndest; k++) if (vols[tl_dests[k]].kind == 1) sv_usb[sv_nusb++] = tl_dests[k]; }

static void draw_tools_saves(void)
{
    tl_title(T(S_T_SAVES), T(S_SAVES_NOTE));
    /* tabs */
    float tx = 28;
    for (int t = 0; t < 2; t++) {
        const char *nm = T(t ? S_SAVES_USB : S_SAVES_HDD);
        float w = gfx_text_width(nm, 13, 1) + 32;
        if (t == sv_tab) L_grad_pill(tx, 60, w, 28, 14, C_ACC1, C_ACC2); else L_rrect(tx, 60, w, 28, 14, RGBA8(255, 255, 255, 16));
        L_text(tx + w / 2, 66, nm, 13, 1, t == sv_tab ? C_TEXT : C_DIM, ALIGN_CENTER);
        tx += w + 8;
    }
    /* destination (backup tab) */
    if (sv_tab == 0) {
        char d[200];
        if (sv_nusb) { volume_t *v = &vols[sv_usb[sv_dest % sv_nusb]]; snprintf(d, sizeof(d), "%s: %s%s", T(S_BACKUP_TO), v->label, sv_nusb > 1 ? "   \xE2\x97\x80 \xE2\x96\xB6" : ""); }
        else snprintf(d, sizeof(d), "%s", T(S_NO_USB));
        L_text_fit(SCR_W - 28, 66, 420, d, 12, 1, sv_nusb ? C_TEXT : RGBA8(255, 180, 60, 255), ALIGN_RIGHT);
    }
    float x = 28, y = 100, w = SCR_W - 56, ih = 44;
    int rows = 7;
    if (!sv_n) { L_text_fit(SCR_W / 2, 240, SCR_W - 80, T(S_SAVES_NONE), 14, 0, C_DIM, ALIGN_CENTER); return; }
    if (sv_sel < sv_top) sv_top = sv_sel;
    if (sv_sel >= sv_top + rows) sv_top = sv_sel - rows + 1;
    float lw = w - 240;
    for (int i = sv_top; i < sv_n && i < sv_top + rows; i++) {
        float iy = y + (i - sv_top) * ih;
        int on = i == sv_sel;
        if (on) L_grad_pill(x, iy, lw, ih - 4, 12, WITH_ALPHA(C_ACC1, 200), WITH_ALPHA(C_ACC2, 200));
        else L_rrect(x, iy, lw, ih - 4, 12, RGBA8(255, 255, 255, 10));
        if (sv[i].marked) { L_rrect(x + 10, iy + 12, 16, 16, 5, C_OKC); L_text(x + 18, iy + 12, "\xE2\x9C\x93", 11, 1, C_TEXT, ALIGN_CENTER); }
        L_text_fit(x + 36, iy + 5, lw - 50, sv[i].title, 13, 1, C_TEXT, ALIGN_LEFT);
        char sub[260]; snprintf(sub, sizeof(sub), "%s  \xC2\xB7  %s", sv[i].dir, sv[i].sub[0] ? sv[i].sub : sv[i].user);
        L_text_fit(x + 36, iy + 22, lw - 50, sub, 10, 0, on ? C_TEXT : C_DIM, ALIGN_LEFT);
    }
    /* icon of the selected save */
    if (sv_icon_for != sv_sel) {
        if (sv_icon) { gfx_free_texture(sv_icon); sv_icon = NULL; }
        char ip[600]; path_join(ip, sizeof(ip), sv[sv_sel].path, "ICON0.PNG");
        sv_icon = load_png_vfs(ip);
        sv_icon_for = sv_sel;
    }
    float px = x + lw + 16, pw = w - lw - 16;
    L_rrect(px, y, pw, 290, 16, C_PANEL);
    if (sv_icon) gfx_texture(sv_icon, MX(px + 12, pw - 24), y + 14, pw - 24, (pw - 24) * 176.0f / 320.0f, 0xFFFFFFFF);
    L_text_fit(px + pw / 2, y + 150, pw - 20, sv[sv_sel].title, 12, 1, C_TEXT, ALIGN_CENTER);
    char cnt[64]; snprintf(cnt, sizeof(cnt), "%d / %d", sv_sel + 1, sv_n);
    L_text(px + pw / 2, y + 260, cnt, 11, 0, C_DIM, ALIGN_CENTER);
}

static void sv_run(void)
{
    static char srcs[OPS_MAX_SRC][1024];
    int n = 0, any = 0;
    for (int i = 0; i < sv_n; i++) if (sv[i].marked) any = 1;
    for (int i = 0; i < sv_n && n < OPS_MAX_SRC; i++) if (any ? sv[i].marked : i == sv_sel) snprintf(srcs[n++], 1024, "%s", sv[i].path);
    if (!n) return;
    char dst[600];
    if (sv_tab == 0) {
        if (!sv_nusb) { show_toast(T(S_NO_USB)); return; }
        volume_t *v = &vols[sv_usb[sv_dest % sv_nusb]];
        path_join(dst, sizeof(dst), v->root, "PS3"); vfs_mkdir(dst);
        path_join(dst, sizeof(dst), v->root, "PS3/SAVEDATA"); vfs_mkdir(dst);
    } else snprintf(dst, sizeof(dst), "/dev_hdd0/home/%s/savedata", sv_user);
    ops_ret_tools = 1;
    /* restore: staged + size-verified copy, the existing save is kept as a backup (avoids HEN freezes) */
    if (ops_start(sv_tab ? OP_SAVE_RESTORE : OP_COPY, srcs, n, dst)) open_modal(UI_PROGRESS_OPS); else ops_ret_tools = 0;
}

static void handle_tools_saves(void)
{
    uint32_t L = RTL() ? B_RIGHT : B_LEFT, R = RTL() ? B_LEFT : B_RIGHT;
    if (in_pressed & B_CANCEL) { tl_scr = TS_HUB; return; }
    if (in_pressed & (B_L1 | B_R1)) { sv_tab = !sv_tab; sv_scan(); return; }
    if (sv_tab == 0 && sv_nusb && (in_pressed & (L | R))) sv_dest = (sv_dest + ((in_pressed & R) ? 1 : sv_nusb - 1)) % sv_nusb;
    if (!sv_n) return;
    if (in_active & B_UP) sv_sel = sv_sel > 0 ? sv_sel - 1 : sv_n - 1;
    if (in_active & B_DOWN) sv_sel = sv_sel < sv_n - 1 ? sv_sel + 1 : 0;
    if (in_active & B_L2) { sv_sel -= 7; if (sv_sel < 0) sv_sel = 0; }
    if (in_active & B_R2) { sv_sel += 7; if (sv_sel >= sv_n) sv_sel = sv_n - 1; }
    if (in_pressed & B_SQU) { sv[sv_sel].marked = !sv[sv_sel].marked; if (sv_sel < sv_n - 1) sv_sel++; }
    if (in_pressed & B_SELECT) { int any = 0; for (int i = 0; i < sv_n; i++) any |= sv[i].marked; for (int i = 0; i < sv_n; i++) sv[i].marked = !any; }
    if (in_pressed & B_OK) sv_run();
}

/* ---------------------------------------------------------------- storage analyzer */
static char sp_root[1024], sp_dir[1024];
static int sp_sel, sp_top;

static void draw_tools_space(void)
{
    char tot[32], head[1100];
    fmt_size(space_total(), tot, sizeof(tot));
    snprintf(head, sizeof(head), "%s   \xC2\xB7   %s %s", sp_dir, T(S_SPACE_TOTAL), tot);
    tl_title(T(S_T_SPACE), head);
    int n = space_count();
    int running = space_running();
    if (running) { tl_spinner(SCR_W - 40, 74); L_text(SCR_W - 60, 68, T(S_SPACE_SCAN), 11, 0, C_DIM, ALIGN_RIGHT); }
    if (!n) { if (!running) L_text(SCR_W / 2, 240, T(S_EMPTY), 14, 0, C_DIM, ALIGN_CENTER); return; }
    if (sp_sel >= n) sp_sel = n - 1;
    int rows = 9;
    if (sp_sel < sp_top) sp_top = sp_sel;
    if (sp_sel >= sp_top + rows) sp_top = sp_sel - rows + 1;
    uint64_t total = space_total(), mx = 1;
    for (int i = 0; i < n; i++) { space_item_t *it = space_item(i); if (it && it->size > mx) mx = it->size; }
    float x = 28, y = 96, w = SCR_W - 56, ih = 36;
    for (int i = sp_top; i < n && i < sp_top + rows; i++) {
        space_item_t *it = space_item(i);
        if (!it) continue;
        float iy = y + (i - sp_top) * ih;
        int on = i == sp_sel;
        if (on) L_rrect(x, iy, w, ih - 4, 10, WITH_ALPHA(C_ACC1, 120));
        float bw = (w - 420) * (float)((double)it->size / (double)mx);
        L_rrect(x + 300, iy + 9, w - 420, 14, 7, RGBA8(255, 255, 255, 14));
        if (bw > 2) L_rrect_grad(x + 300, iy + 9, bw, 14, 7, it->is_dir ? RGBA8(90, 150, 255, 255) : RGBA8(255, 160, 80, 255), it->is_dir ? RGBA8(150, 80, 255, 255) : RGBA8(230, 80, 110, 255));
        draw_file_icon(MX(x + 10, 20), iy + 6, 20, it->is_dir ? FT_DIR : file_type(it->name, 0), it->name);
        L_text_fit(x + 38, iy + 9, 250, it->name, 12, on, on ? C_TEXT : C_DIM, ALIGN_LEFT);
        char sz[32], pc[64]; fmt_size(it->size, sz, sizeof(sz));
        snprintf(pc, sizeof(pc), "%s  %d%%%s", sz, total ? (int)(it->size * 100 / total) : 0, it->done ? "" : " \xE2\x80\xA6");
        L_text(x + w - 12, iy + 9, pc, 12, 1, C_TEXT, ALIGN_RIGHT);
    }
}

static void sp_open(const char *dir) { snprintf(sp_dir, sizeof(sp_dir), "%s", dir); sp_sel = 0; sp_top = 0; space_start(sp_dir); }

static void handle_tools_space(void)
{
    if (in_pressed & B_CANCEL) {
        if (strcmp(sp_dir, sp_root)) { char p[1024]; snprintf(p, sizeof(p), "%s", sp_dir); char *s = strrchr(p, '/'); if (s && s > p) { *s = 0; if (strlen(p) < strlen(sp_root)) snprintf(p, sizeof(p), "%s", sp_root); sp_open(p); return; } }
        space_cancel(); tl_scr = TS_HUB; return;
    }
    int n = space_count();
    if (!n) return;
    if (in_active & B_UP) sp_sel = sp_sel > 0 ? sp_sel - 1 : n - 1;
    if (in_active & B_DOWN) sp_sel = sp_sel < n - 1 ? sp_sel + 1 : 0;
    space_item_t *it = space_item(sp_sel);
    if (!it) return;
    if ((in_pressed & B_OK) && it->is_dir && !space_running()) { char p[1024]; path_join(p, sizeof(p), sp_dir, it->name); sp_open(p); }
    if (in_pressed & B_TRI) { space_cancel(); ui = UI_BROWSE; focus_list = 1; open_dir(sp_dir, it->name); }
}

/* ---------------------------------------------------------------- search */
static char sr_q[256];
static int sr_sel, sr_top;

static void sr_begin(void)
{
    osk_purpose = 5;
    if (osk_open(T(S_SEARCH_Q), sr_q)) ui = UI_OSK;
}

static void sr_run(void)
{
    static char roots[16][64];
    int n = 0;
    for (int i = 0; i < vol_count && n < 16; i++) if (vols[i].kind == 0 || vols[i].kind == 1 || vols[i].kind == 3) snprintf(roots[n++], 64, "%s", vols[i].root);
    sr_sel = 0; sr_top = 0;
    search_start(roots, n, sr_q);
}

static void draw_tools_search(void)
{
    char sub[400];
    int n = search_count();
    snprintf(sub, sizeof(sub), "\"%s\"   \xC2\xB7   ", sr_q);
    size_t l = strlen(sub); snprintf(sub + l, sizeof(sub) - l, T(S_SEARCH_RES), n);
    tl_title(T(S_T_SEARCH), sub);
    if (search_running()) {
        tl_spinner(40, 76);
        char w[1100]; snprintf(w, sizeof(w), "%s: %s", T(S_SEARCHING), search_where());
        L_text_fit(64, 68, SCR_W - 100, w, 11, 0, C_DIM, ALIGN_LEFT);
    }
    if (!n) { if (!search_running()) L_text(SCR_W / 2, 240, T(S_NO_FILES), 14, 0, C_DIM, ALIGN_CENTER); return; }
    if (sr_sel >= n) sr_sel = n - 1;
    int rows = 9;
    if (sr_sel < sr_top) sr_top = sr_sel;
    if (sr_sel >= sr_top + rows) sr_top = sr_sel - rows + 1;
    float x = 28, y = 96, w = SCR_W - 56, ih = 36;
    for (int i = sr_top; i < n && i < sr_top + rows; i++) {
        float iy = y + (i - sr_top) * ih;
        int on = i == sr_sel;
        if (on) L_grad_pill(x, iy, w, ih - 4, 10, WITH_ALPHA(C_ACC1, 200), WITH_ALPHA(C_ACC2, 200));
        const char *p = search_path(i), *nm = strrchr(p, '/'); nm = nm ? nm + 1 : p;
        draw_file_icon(MX(x + 10, 20), iy + 6, 20, search_is_dir(i) ? FT_DIR : file_type(nm, 0), nm);
        L_text_fit(x + 38, iy + 3, w - 200, nm, 12, 1, C_TEXT, ALIGN_LEFT);
        char dir[1024]; snprintf(dir, sizeof(dir), "%s", p); char *s = strrchr(dir, '/'); if (s) *s = 0;
        L_text_fit(x + 38, iy + 18, w - 200, dir, 9, 0, on ? C_TEXT : C_DIM, ALIGN_LEFT);
        if (!search_is_dir(i)) { char sz[32]; fmt_size(search_size(i), sz, sizeof(sz)); L_text(x + w - 12, iy + 9, sz, 11, 0, C_TEXT, ALIGN_RIGHT); }
    }
}

static void handle_tools_search(void)
{
    if (in_pressed & B_CANCEL) { search_cancel(); tl_scr = TS_HUB; return; }
    if (in_pressed & B_SQU) { search_cancel(); sr_begin(); return; }
    int n = search_count();
    if (!n) return;
    if (in_active & B_UP) sr_sel = sr_sel > 0 ? sr_sel - 1 : n - 1;
    if (in_active & B_DOWN) sr_sel = sr_sel < n - 1 ? sr_sel + 1 : 0;
    if (in_active & B_L2) { sr_sel -= 9; if (sr_sel < 0) sr_sel = 0; }
    if (in_active & B_R2) { sr_sel += 9; if (sr_sel >= n) sr_sel = n - 1; }
    if (in_pressed & B_OK) {
        char p[1024]; snprintf(p, sizeof(p), "%s", search_path(sr_sel));
        char *s = strrchr(p, '/');
        if (!s) return;
        char name[256]; snprintf(name, sizeof(name), "%s", s + 1);
        if (s == p || s[-1] == ':') s[1] = 0; else *s = 0;
        search_cancel();
        for (int i = 0; i < vol_count; i++) if (!strncmp(p, vols[i].root, strlen(vols[i].root))) vol_sel = i;
        ui = UI_BROWSE; focus_list = 1;
        open_dir(p, name);
    }
}

/* ---------------------------------------------------------------- downloads */
static int dl_sel, dl_top;
static char dl_url_buf[512];

static void draw_tools_dl(void)
{
    tl_title(T(S_T_DL), T(S_DL_HINT));
    int n = dl_count();
    if (!n) { L_text_fit(SCR_W / 2, 220, SCR_W - 80, T(S_DL_EMPTY), 14, 0, C_DIM, ALIGN_CENTER); return; }
    if (dl_sel >= n) dl_sel = n - 1;
    int rows = 7;
    if (dl_sel < dl_top) dl_top = dl_sel;
    if (dl_sel >= dl_top + rows) dl_top = dl_sel - rows + 1;
    for (int i = dl_top; i < n && i < dl_top + rows; i++) {
        const dl_item_t *d = dl_get(i);
        float x = 28, y = 70 + (i - dl_top) * 52, w = SCR_W - 56;
        int on = i == dl_sel;
        if (on) L_grad_pill(x, y, w, 46, 12, WITH_ALPHA(C_ACC1, 200), WITH_ALPHA(C_ACC2, 200));
        else L_rrect(x, y, w, 46, 12, RGBA8(255, 255, 255, 10));
        L_text_fit(x + 16, y + 6, w - 230, d->name, 13, 1, C_TEXT, ALIGN_LEFT);
        static const int stn[] = { S_DL_QUEUED, S_DL_DOWNLOADING, S_DL_PAUSED, S_DL_DONE, S_DL_FAILED };
        char st[200], a1[32], a2[32], sp[32];
        fmt_size(d->done, a1, sizeof(a1)); fmt_size(d->total, a2, sizeof(a2)); fmt_size(d->speed, sp, sizeof(sp));
        if (d->state == DL_RUNNING) snprintf(st, sizeof(st), "%s  %s / %s  \xC2\xB7  %s/s", T(stn[d->state]), a1, d->total ? a2 : "?", sp);
        else if (d->state == DL_FAILED) snprintf(st, sizeof(st), "%s: %s", T(stn[d->state]), d->err);
        else snprintf(st, sizeof(st), "%s  %s%s%s", T(stn[d->state]), a1, d->total ? " / " : "", d->total ? a2 : "");
        L_text_fit(x + 16, y + 26, w - 230, st, 10, 0, on ? C_TEXT : C_DIM, ALIGN_LEFT);
        float pct = d->total ? (float)d->done / d->total : 0; if (pct > 1) pct = 1;
        L_rrect(x + w - 200, y + 19, 180, 8, 4, RGBA8(255, 255, 255, 25));
        if (pct * 180 > 8) L_rrect(x + w - 200, y + 19, pct * 180, 8, 4, d->state == DL_DONE ? C_OKC : RGBA8(120, 200, 255, 255));
    }
}

static void handle_tools_dl(void)
{
    if (in_pressed & B_CANCEL) { tl_scr = TS_HUB; return; }
    if (in_pressed & B_SQU) { osk_purpose = 14; if (osk_open(T(S_DL_URL), "https://")) ui = UI_OSK; return; }
    int n = dl_count();
    if (!n) return;
    if (in_active & B_UP) dl_sel = (dl_sel + n - 1) % n;
    if (in_active & B_DOWN) dl_sel = (dl_sel + 1) % n;
    const dl_item_t *d = dl_get(dl_sel);
    if (in_pressed & B_TRI) { dl_remove(dl_sel); return; }
    if (in_pressed & B_OK) {
        if (d->state == DL_RUNNING || d->state == DL_QUEUED) dl_pause(dl_sel);
        else if (d->state == DL_PAUSED || d->state == DL_FAILED) dl_resume(dl_sel);
        else if (d->state == DL_DONE) {
            size_t l = strlen(d->path);
            if (l > 4 && !strcasecmp(d->path + l - 4, ".pkg")) install_single(d->path);
            else { char dir[1024], child[256]; snprintf(dir, sizeof(dir), "%s", d->path); if (path_parent(dir, child, sizeof(child))) { ui = UI_BROWSE; open_path_anywhere(dir, child); } }
        }
    }
}

/* ---------------------------------------------------------------- official game updates */
typedef struct { char id[12]; char title[96]; char ver[12]; } upgame_t;
static upgame_t *ug; static int ug_n, ug_sel, ug_top, up_view, up_sel;

static int is_title_id(const char *s)
{
    if (strlen(s) != 9) return 0;
    for (int i = 0; i < 4; i++) if (s[i] < 'A' || s[i] > 'Z') return 0;
    for (int i = 4; i < 9; i++) if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}

static void up_scan(void)
{
    up_view = 0; ug_sel = ug_top = 0; ug_n = 0;
    if (!ug) ug = calloc(400, sizeof(upgame_t));
    if (!ug) return;
    vfs_entry_t *e = malloc(sizeof(vfs_entry_t) * 1024);
    if (!e) return;
    int n = vfs_list("/dev_hdd0/game", e, 1024);
    for (int i = 0; i < n && ug_n < 400; i++) {
        if (!e[i].is_dir || !is_title_id(e[i].name)) continue;
        char sfo[300]; snprintf(sfo, sizeof(sfo), "/dev_hdd0/game/%s/PARAM.SFO", e[i].name);
        int nf = sfo_load(sfo, sfo_fields, SFO_MAX_FIELDS);
        if (nf <= 0) continue;
        char cat[8] = "", title[96] = "", ver[12] = "";
        for (int k = 0; k < nf; k++) {
            if (!strcmp(sfo_fields[k].key, "CATEGORY")) snprintf(cat, sizeof(cat), "%s", sfo_fields[k].value);
            if (!strcmp(sfo_fields[k].key, "TITLE")) snprintf(title, sizeof(title), "%s", sfo_fields[k].value);
            if (!strcmp(sfo_fields[k].key, "APP_VER")) snprintf(ver, sizeof(ver), "%s", sfo_fields[k].value);
        }
        if (strcmp(cat, "HG") && strcmp(cat, "GD") && strcmp(cat, "DG")) continue;
        upgame_t *g = &ug[ug_n++];
        snprintf(g->id, sizeof(g->id), "%s", e[i].name);
        snprintf(g->title, sizeof(g->title), "%s", title);
        for (char *p = g->title; *p; p++) if (*p == '\n') *p = ' ';
        snprintf(g->ver, sizeof(g->ver), "%s", ver);
    }
    free(e);
}

static const char *up_installed_ver(const char *id)
{
    for (int i = 0; i < ug_n; i++) if (!strcmp(ug[i].id, id)) return ug[i].ver;
    return "";
}
static char up_id[12];

static void draw_tools_upd(void)
{
    if (!up_view) {
        tl_title(T(S_T_UPD), T(S_UPD_HINT));
        if (!ug_n) { L_text_fit(SCR_W / 2, 220, SCR_W - 80, T(S_UPD_NOGAMES), 14, 0, C_DIM, ALIGN_CENTER); return; }
        int rows = 8;
        if (ug_sel < ug_top) ug_top = ug_sel;
        if (ug_sel >= ug_top + rows) ug_top = ug_sel - rows + 1;
        for (int i = ug_top; i < ug_n && i < ug_top + rows; i++) {
            float y = 70 + (i - ug_top) * 44;
            int on = i == ug_sel;
            if (on) L_grad_pill(28, y, SCR_W - 56, 40, 12, WITH_ALPHA(C_ACC1, 200), WITH_ALPHA(C_ACC2, 200));
            else L_rrect(28, y, SCR_W - 56, 40, 12, RGBA8(255, 255, 255, 10));
            L_text_fit(44, y + 5, SCR_W - 260, ug[i].title[0] ? ug[i].title : ug[i].id, 13, 1, C_TEXT, ALIGN_LEFT);
            L_text(44, y + 22, ug[i].id, 10, 0, on ? C_TEXT : C_DIM, ALIGN_LEFT);
            char v[40]; snprintf(v, sizeof(v), "v%s", ug[i].ver[0] ? ug[i].ver : "?");
            L_text(SCR_W - 44, y + 12, v, 12, 1, C_TEXT, ALIGN_RIGHT);
        }
        return;
    }
    char sub[200]; snprintf(sub, sizeof(sub), "%s  \xC2\xB7  %s %s", up_id, T(S_UPD_INSTALLED), up_installed_ver(up_id)[0] ? up_installed_ver(up_id) : "-");
    tl_title(upd_title()[0] ? upd_title() : T(S_T_UPD), sub);
    int st = upd_state();
    if (st == UPD_BUSY) { tl_spinner(SCR_W / 2, 200); return; }
    if (st == UPD_NONE) { L_text_fit(SCR_W / 2, 220, SCR_W - 80, T(S_UPD_NONE), 14, 1, C_TEXT, ALIGN_CENTER); return; }
    if (st == UPD_ERROR) { L_text_fit(SCR_W / 2, 210, SCR_W - 80, T(S_UPD_ERR), 14, 1, C_TEXT, ALIGN_CENTER); L_text_fit(SCR_W / 2, 236, SCR_W - 80, upd_error(), 11, 0, C_DIM, ALIGN_CENTER); return; }
    int n = upd_count();
    if (up_sel >= n) up_sel = n - 1;
    float total = 0;
    for (int i = 0; i < n && i < 8; i++) {
        const upd_pkg_t *u = upd_get(i);
        float y = 70 + i * 44;
        int on = i == up_sel;
        if (on) L_grad_pill(28, y, SCR_W - 56, 40, 12, WITH_ALPHA(C_ACC1, 200), WITH_ALPHA(C_ACC2, 200));
        else L_rrect(28, y, SCR_W - 56, 40, 12, RGBA8(255, 255, 255, 10));
        char t[64], sz[32]; snprintf(t, sizeof(t), "%s %s", T(S_VERSION), u->ver); fmt_size(u->size, sz, sizeof(sz));
        L_text(44, y + 5, t, 14, 1, C_TEXT, ALIGN_LEFT);
        char r[96]; snprintf(r, sizeof(r), "%s  \xC2\xB7  FW %s", sz, u->sysver);
        L_text(44, y + 23, r, 10, 0, on ? C_TEXT : C_DIM, ALIGN_LEFT);
        total += u->size;
        if (strcmp(u->ver, up_installed_ver(up_id)) <= 0 && up_installed_ver(up_id)[0]) L_text(SCR_W - 44, y + 12, T(S_UPD_HAVE), 11, 1, C_OKC, ALIGN_RIGHT);
    }
    (void)total;
}

static void handle_tools_upd(void)
{
    if (up_view) {
        if (in_pressed & B_CANCEL) { up_view = 0; return; }
        int n = upd_state() == UPD_DONE ? upd_count() : 0;
        if (!n) return;
        if (in_active & B_UP) up_sel = (up_sel + n - 1) % n;
        if (in_active & B_DOWN) up_sel = (up_sel + 1) % n;
        if (in_pressed & B_OK) {
            const upd_pkg_t *u = upd_get(up_sel);
            if (dl_add(u->url, PACKAGES_DIR) >= 0) show_toast(T(S_DL_ADDED)); else show_toast(T(S_DL_FULL));
        }
        return;
    }
    if (in_pressed & B_CANCEL) { tl_scr = TS_HUB; return; }
    if (in_pressed & B_SQU) { osk_purpose = 15; if (osk_open(T(S_UPD_BYID), "BLUS")) ui = UI_OSK; return; }
    if (!ug_n) return;
    if (in_active & B_UP) ug_sel = (ug_sel + ug_n - 1) % ug_n;
    if (in_active & B_DOWN) ug_sel = (ug_sel + 1) % ug_n;
    if (in_pressed & B_OK) { snprintf(up_id, sizeof(up_id), "%s", ug[ug_sel].id); up_sel = 0; up_view = 1; upd_check(up_id); }
}

static void up_check_id(const char *id)
{
    char t[16]; int o = 0;
    for (const char *p = id; *p && o < 9; p++) { char c = *p; if (c >= 'a' && c <= 'z') c -= 32; if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) t[o++] = c; }
    t[o] = 0;
    if (!is_title_id(t)) { show_toast(T(S_UPD_BADID)); return; }
    snprintf(up_id, sizeof(up_id), "%s", t); up_sel = 0; up_view = 1; upd_check(up_id);
}

/* ---------------------------------------------------------------- network shares (SMB) */
static int nt_sel, nt_step;
static smb_share_t nt_new;

static void draw_tools_net(void)
{
    tl_title(T(S_T_NET), smb_available() ? T(S_NET_HINT) : T(S_NET_UNAVAILABLE));
    int n = smb_share_count();
    if (!n) { L_text_fit(SCR_W / 2, 220, SCR_W - 80, T(S_NET_EMPTY), 14, 0, C_DIM, ALIGN_CENTER); return; }
    if (nt_sel >= n) nt_sel = n - 1;
    for (int i = 0; i < n; i++) {
        const smb_share_t *sh = smb_share(i);
        float y = 70 + i * 48;
        int on = i == nt_sel;
        if (on) L_grad_pill(28, y, SCR_W - 56, 44, 12, WITH_ALPHA(C_ACC1, 200), WITH_ALPHA(C_ACC2, 200));
        else L_rrect(28, y, SCR_W - 56, 44, 12, RGBA8(255, 255, 255, 10));
        L_text_fit(44, y + 6, SCR_W - 120, sh->label[0] ? sh->label : sh->share, 14, 1, C_TEXT, ALIGN_LEFT);
        char p[200];
        if (!strcasecmp(sh->share, "ps3netsrv")) snprintf(p, sizeof(p), "ps3netsrv   \xC2\xB7   %s", sh->server);
        else snprintf(p, sizeof(p), "smb://%s/%s   \xC2\xB7   %s", sh->server, sh->share, sh->user[0] ? sh->user : "guest");
        L_text_fit(44, y + 25, SCR_W - 120, p, 10, 0, on ? C_TEXT : C_DIM, ALIGN_LEFT);
    }
}

static void nt_next_step(const char *val)
{
    /* add-share wizard: server -> share -> user -> password */
    switch (nt_step) {
    case 0: snprintf(nt_new.server, sizeof(nt_new.server), "%s", val); break;
    case 1:
        if (!val[0]) {                 /* no share name: a PC running ps3netsrv (port 38008 unless given) */
            snprintf(nt_new.share, sizeof(nt_new.share), "ps3netsrv");
            snprintf(nt_new.label, sizeof(nt_new.label), "PC %s", nt_new.server);
            nt_step = 3;               /* no user / password */
            break;
        }
        snprintf(nt_new.share, sizeof(nt_new.share), "%s", val); snprintf(nt_new.label, sizeof(nt_new.label), "%s", val); break;
    case 2: snprintf(nt_new.user, sizeof(nt_new.user), "%s", val); break;
    case 3: snprintf(nt_new.pass, sizeof(nt_new.pass), "%s", val); break;
    }
    nt_step++;
    if (nt_step < 4) {
        static const int q[4] = { S_NET_SERVER, S_NET_SHARE, S_NET_USER, S_NET_PASS };
        osk_purpose = 16;
        if (osk_open(T(q[nt_step]), "")) ui = UI_OSK;
        return;
    }
    if (!nt_new.server[0] || !nt_new.share[0]) { show_toast(T(S_NET_BAD)); return; }
    smb_share_add(&nt_new);
    smb_shares_save(SMB_FILE);
    show_toast(T(S_NET_ADDED));
    ui = UI_SCANNING;                 /* rescan: the share appears in the drive list */
}

static void handle_tools_net(void)
{
    if (in_pressed & B_CANCEL) { tl_scr = TS_HUB; return; }
    if (in_pressed & B_SQU) {
        memset(&nt_new, 0, sizeof(nt_new)); nt_step = 0;
        osk_purpose = 16;
        if (osk_open(T(S_NET_SERVER), "192.168.1.")) ui = UI_OSK;
        return;
    }
    int n = smb_share_count();
    if (!n) return;
    if (in_active & B_UP) nt_sel = (nt_sel + n - 1) % n;
    if (in_active & B_DOWN) nt_sel = (nt_sel + 1) % n;
    if (in_pressed & B_TRI) { smb_share_remove(nt_sel); smb_shares_save(SMB_FILE); smb_disconnect_all(); ui = UI_SCANNING; return; }
    if (in_pressed & B_OK) {
        const smb_share_t *sh = smb_share(nt_sel);
        int pn = !strcasecmp(sh->share, "ps3netsrv");
        if (!pn && !smb_available()) { show_toast(T(S_NET_UNAVAILABLE)); return; }
        char root[200];
        if (pn) snprintf(root, sizeof(root), "ps3net://%s/", sh->server);
        else snprintf(root, sizeof(root), "smb://%s/%s/", sh->server, sh->share);
        int d = 0; uint64_t sz;
        if (vfs_stat(root, &d, &sz) != 0) { char m[220]; snprintf(m, sizeof(m), "%s: %s", T(S_NET_FAIL), pn ? netfs_last_error() : smb_last_error()); show_toast(m); return; }
        ui = UI_BROWSE;
        open_path_anywhere(root, NULL);
    }
}


/* ---------------------------------------------------------------- Remote Play registration */
#define RP_JSON APP_DIR "/ps3rp.json"
#define RP_BACKUP "/dev_hdd0/CRUYFFORD_BACKUPS"
static rp_entry_t rp_regs[8], rp_saved;
static int rp_nreg, rp_have, rp_inreg, rp_pending, rp_confirm;
static char rp_err[200];

static void rp_refresh(void)
{
    rp_confirm = 0; rp_err[0] = 0;
    rp_nreg = rp_list(rp_regs, 8, rp_err, sizeof(rp_err));
    rp_have = rp_load_saved(RP_JSON, &rp_saved) == 0;
    rp_inreg = 0;
    if (rp_have) for (int i = 0; i < rp_nreg; i++) if (!strcasecmp(rp_regs[i].id, rp_saved.id) && !strcasecmp(rp_regs[i].key, rp_saved.key)) rp_inreg = 1;
    if (!hub_running()) hub_start();      /* the phone fetches the keys over the phone link */
}

static void rp_do_register(const char *nick)
{
    rp_entry_t e; char err[200];
    if (rp_register(nick, RP_BACKUP, &e, err, sizeof(err))) { snprintf(rp_err, sizeof(rp_err), "%s", err); show_toast(T(S_RP_FAIL)); return; }
    char j[400]; int n = rp_json(&e, j, sizeof(j));
    vfs_file_t *f = vfs_open_write(RP_JSON);
    if (f) { vfs_write(f, j, n); vfs_close(f); }
    rp_pending = 1;
    rp_refresh();
    show_toast(T(S_RP_DONE));
}

static void draw_tools_rp(void)
{
    tl_title(T(S_T_RP), T(S_RP_HINT));
    float y = 76;
    if (rp_nreg < 0) {
        L_text_fit(SCR_W / 2, y + 60, SCR_W - 80, T(S_RP_NOREG), 14, 1, RGBA8(255, 120, 120, 255), ALIGN_CENTER);
        L_text_fit(SCR_W / 2, y + 90, SCR_W - 80, rp_err, 11, 0, C_DIM, ALIGN_CENTER);
        return;
    }
    /* status */
    const char *st; uint32_t sc;
    if (rp_have && rp_inreg && rp_pending) { st = T(S_RP_ST_RESTART); sc = RGBA8(255, 200, 90, 255); }
    else if (rp_have && rp_inreg) { st = T(S_RP_ST_READY); sc = RGBA8(110, 230, 140, 255); }
    else if (rp_have) { st = T(S_RP_ST_GONE); sc = RGBA8(255, 120, 120, 255); }
    else { st = T(S_RP_ST_NONE); sc = C_DIM; }
    L_rrect(28, y, SCR_W - 56, 40, 12, RGBA8(255, 255, 255, 12));
    L_text_fit(44, y + 10, SCR_W - 90, st, 14, 1, sc, ALIGN_LEFT);
    y += 52;
    if (rp_confirm) {
        L_grad_pill(28, y, SCR_W - 56, 70, 14, WITH_ALPHA(C_ACC1, 200), WITH_ALPHA(C_ACC2, 200));
        L_text_fit(SCR_W / 2, y + 12, SCR_W - 90, T(S_RP_WARN1), 13, 1, C_TEXT, ALIGN_CENTER);
        L_text_fit(SCR_W / 2, y + 38, SCR_W - 90, T(S_RP_WARN2), 11, 0, C_TEXT, ALIGN_CENTER);
        y += 82;
    }
    if (rp_have) {
        static const int lab[4] = { S_RP_NAME, S_RP_ID, S_RP_KEY, S_RP_MAC };
        const char *val[4] = { rp_saved.nick, rp_saved.id, rp_saved.key, rp_saved.mac };
        for (int i = 0; i < 4; i++) {
            L_text_fit(44, y, 150, T(lab[i]), 12, 0, C_DIM, ALIGN_LEFT);
            L_text_fit(200, y - 2, SCR_W - 240, val[i], 15, 1, C_TEXT, ALIGN_LEFT);
            y += 26;
        }
        y += 8;
        char m[200];
        if (hub_running()) snprintf(m, sizeof(m), "%s", T(S_RP_PHONE)); else snprintf(m, sizeof(m), "%s", T(S_RP_PHONE_OFF));
        L_text_fit(44, y, SCR_W - 88, m, 12, 0, RGBA8(120, 220, 255, 255), ALIGN_LEFT);
        y += 24;
    } else if (!rp_confirm) {
        L_text_fit(44, y, SCR_W - 88, T(S_RP_INTRO), 12, 0, C_DIM, ALIGN_LEFT);
        y += 26;
    }
    char sl[160]; snprintf(sl, sizeof(sl), T(S_RP_SLOTS), rp_nreg);
    L_text_fit(44, y, SCR_W - 88, sl, 11, 0, C_DIM, ALIGN_LEFT);
    if (rp_err[0]) L_text_fit(44, y + 20, SCR_W - 88, rp_err, 11, 0, RGBA8(255, 120, 120, 255), ALIGN_LEFT);
}

static void handle_tools_rp(void)
{
    if (in_pressed & B_CANCEL) { if (rp_confirm) rp_confirm = 0; else tl_scr = TS_HUB; return; }
    if (rp_nreg < 0) return;
    if ((in_pressed & B_TRI) && rp_pending) { reboot_req = 1; quit_req = 1; return; }
    if (in_pressed & B_SELECT) {          /* diagnostics: Remote Play part of the registry as text */
        const char *dp = vfs_exists("/dev_usb000") ? "/dev_usb000/premo_dump.txt" : "/dev_hdd0/premo_dump.txt";
        if (rp_dump(dp) == 0) { snprintf(rp_err, sizeof(rp_err), "Saved %s", dp); show_toast(rp_err); }
        else show_toast(T(S_RP_FAIL));
        return;
    }
    int want = (in_pressed & B_OK) ? (!rp_have || rp_confirm) : (in_pressed & B_SQU) && rp_have && !rp_confirm;
    if (!want) return;
    if (!rp_confirm) { rp_confirm = 1; return; }
    rp_confirm = 0;
    osk_purpose = 17;
    if (osk_open(T(S_RP_NICK), "iPhone")) ui = UI_OSK;
}


/* ---------------------------------------------------------------- System */
#define LOCK_FILE APP_DIR "/lock.txt"
#define VMC_DIR "/dev_hdd0/savedata/vmc"
enum { SY_BLIND, SY_PERMS, SY_CACHE, SY_LAST, SY_VMC, SY_THEMES, SY_MOVIAN, SY_LOCK, SY_RESTART, SY_N };
static int sy_sel, sy_blind, sy_busy, sy_pin_mode;   /* pin mode: 1 set new, 2 unlock */
static char sy_last[1400], sy_lock_pin[16], sy_msg[160];
static sys_ppu_thread_t sy_thr;

static int blind_mount(int on)
{
    if (!on) { lv2syscall3(838, (uint64_t)"/dev_blind", 0, 1); return_to_user_prog(int); }
    lv2syscall8(837, (uint64_t)"CELL_FS_IOS:BUILTIN_FLSH1", (uint64_t)"CELL_FS_FAT", (uint64_t)"/dev_blind", 0, 0, 0, 0, 0);
    return_to_user_prog(int);
}

static void sy_load_lock(void)
{
    sy_lock_pin[0] = 0; fm_locked = 0;
    vfs_file_t *f = vfs_open_read(LOCK_FILE);
    if (!f) return;
    char b[32] = ""; int64_t r = vfs_read(f, b, sizeof(b) - 1); vfs_close(f);
    if (r > 0) { b[r] = 0; b[strcspn(b, "\r\n")] = 0; snprintf(sy_lock_pin, sizeof(sy_lock_pin), "%s", b); fm_locked = sy_lock_pin[0] != 0; }
}

static void sy_refresh(void)
{
    sy_blind = vfs_exists("/dev_blind");
    sy_last[0] = 0;
    vfs_file_t *f = vfs_open_read(LAST_GAME_FILE);
    if (f) {
        char b[3000] = ""; int64_t r = vfs_read(f, b, sizeof(b) - 1); vfs_close(f);
        if (r > 0) { b[r] = 0; char *l2 = strchr(b, '\n'); if (l2) { l2++; l2[strcspn(l2, "\n")] = 0; snprintf(sy_last, sizeof(sy_last), "%s", l2); } }
    }
    sy_load_lock();
}

/* chmod 0777 on folders, 0666 on files - fixes games that stop launching after a copy */
static int sy_fixed;
static void sy_chmod_tree(const char *p, int depth)
{
    if (depth > 12) return;
    sysFsChmod(p, 0777); sy_fixed++;
    vfs_entry_t *e = malloc(sizeof(vfs_entry_t) * 512);
    if (!e) return;
    int n = vfs_list(p, e, 512);
    for (int i = 0; i < n; i++) {
        if (!strcmp(e[i].name, ".") || !strcmp(e[i].name, "..")) continue;
        char c[1024]; snprintf(c, sizeof(c), "%s/%s", p, e[i].name);
        if (e[i].is_dir) sy_chmod_tree(c, depth + 1); else { sysFsChmod(c, 0666); sy_fixed++; }
    }
    free(e);
}
static void sy_rm_tree(const char *p, int keep_root)
{
    vfs_entry_t *e = malloc(sizeof(vfs_entry_t) * 512);
    if (!e) return;
    int n = vfs_list(p, e, 512);
    for (int i = 0; i < n; i++) {
        if (!strcmp(e[i].name, ".") || !strcmp(e[i].name, "..")) continue;
        char c[1024]; snprintf(c, sizeof(c), "%s/%s", p, e[i].name);
        if (e[i].is_dir) sy_rm_tree(c, 0); else { vfs_unlink(c); sy_fixed++; }
    }
    free(e);
    if (!keep_root) vfs_rmdir(p);
}
static void sy_worker(void *a)
{
    int job = (int)(intptr_t)a;
    sy_fixed = 0;
    if (job == SY_PERMS) {
        static const char *roots[] = { "/dev_hdd0/game", "/dev_hdd0/GAMES", "/dev_hdd0/PS3ISO", "/dev_hdd0/PS2ISO", "/dev_hdd0/PSXISO", "/dev_hdd0/packages" };
        for (unsigned i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) if (vfs_exists(roots[i])) sy_chmod_tree(roots[i], 0);
        snprintf(sy_msg, sizeof(sy_msg), T(S_SY_PERMS_DONE), sy_fixed);
    } else if (job == SY_CACHE) {
        sy_rm_tree("/dev_hdd1", 1);
        snprintf(sy_msg, sizeof(sy_msg), T(S_SY_CACHE_DONE), sy_fixed);
    }
    sy_busy = 0;
    sysThreadExit(0);
}
static void sy_start(int job)
{
    if (sy_busy) return;
    sy_busy = 1; sy_msg[0] = 0;
    if (sysThreadCreate(&sy_thr, sy_worker, (void *)(intptr_t)job, 1200, 0x10000, 0, "sysjob")) sy_busy = 0;
}

static void sy_pin_entered(const char *pin)
{
    if (sy_pin_mode == 1) {          /* set a new PIN: lock */
        if (!pin[0]) return;
        vfs_file_t *f = vfs_open_write(LOCK_FILE);
        if (f) { vfs_write(f, pin, strlen(pin)); vfs_close(f); }
        sy_load_lock();
        show_toast(T(S_SY_LOCKED));
    } else {                         /* unlock */
        if (strcmp(pin, sy_lock_pin)) { show_toast(T(S_SY_BADPIN)); return; }
        vfs_unlink(LOCK_FILE);
        sy_load_lock();
        show_toast(T(S_SY_UNLOCKED));
    }
}

static void draw_tools_sys(void)
{
    tl_title(T(S_T_SYS), T(S_T_SYS_D));
    static const int lab[SY_N] = { S_SY_BLIND, S_SY_PERMS, S_SY_CACHE, S_SY_LAST, S_SY_VMC, S_SY_THEMES, S_SY_MOVIAN, S_SY_LOCK, S_SY_RESTART };
    float y = 74, rh = 38;
    for (int i = 0; i < SY_N; i++) {
        int on = i == sy_sel;
        if (on) L_rrect_grad(28, y, SCR_W - 56, rh - 4, 10, WITH_ALPHA(C_ACC1, 200), WITH_ALPHA(C_ACC2, 200));
        else L_rrect(28, y, SCR_W - 56, rh - 4, 10, RGBA8(255, 255, 255, 10));
        L_text_fit(46, y + 8, 360, T(lab[i]), 13, 1, C_TEXT, ALIGN_LEFT);
        char st[200] = "";
        switch (i) {
        case SY_BLIND: snprintf(st, sizeof(st), "%s", T(sy_blind ? S_SY_ON : S_SY_OFF)); break;
        case SY_LAST: snprintf(st, sizeof(st), "%s", sy_last[0] ? (strrchr(sy_last, '/') ? strrchr(sy_last, '/') + 1 : sy_last) : "-"); break;
        case SY_LOCK: snprintf(st, sizeof(st), "%s", T(fm_locked ? S_SY_ON : S_SY_OFF)); break;
        case SY_VMC: snprintf(st, sizeof(st), "%s", VMC_DIR); break;
        case SY_THEMES: snprintf(st, sizeof(st), "%s", THEME_DIR); break;
        case SY_PERMS: case SY_CACHE: if (sy_busy) snprintf(st, sizeof(st), "%s", T(S_SY_WORKING)); break;
        }
        L_text_fit(SCR_W - 46, y + 9, SCR_W - 460, st, 11, 0, on ? C_TEXT : C_DIM, ALIGN_RIGHT);
        y += rh;
    }
    if (sy_msg[0]) L_text_fit(SCR_W / 2, y + 6, SCR_W - 80, sy_msg, 12, 1, RGBA8(110, 230, 140, 255), ALIGN_CENTER);
}

static void handle_tools_sys(void)
{
    if (in_pressed & B_CANCEL) { tl_scr = TS_HUB; return; }
    if (in_active & B_UP) sy_sel = (sy_sel + SY_N - 1) % SY_N;
    if (in_active & B_DOWN) sy_sel = (sy_sel + 1) % SY_N;
    if (!(in_pressed & B_OK)) return;
    switch (sy_sel) {
    case SY_BLIND: {
        int r = blind_mount(!sy_blind);
        sy_refresh();
        show_toast(r == 0 ? T(sy_blind ? S_SY_BLIND_ON : S_SY_BLIND_OFF) : T(S_SY_FAILED));
        if (r == 0) ui = UI_SCANNING;      /* drive list picks /dev_blind up */
        break; }
    case SY_PERMS: case SY_CACHE: sy_start(sy_sel); break;
    case SY_LAST: {
        vfs_file_t *f = vfs_open_read(LAST_GAME_FILE);
        if (!f) { show_toast(T(S_SY_NOLAST)); break; }
        char b[3000] = ""; int64_t r = vfs_read(f, b, sizeof(b) - 1); vfs_close(f);
        if (r <= 0) break;
        b[r] = 0;
        char *ln[4] = { b, NULL, NULL, NULL };
        for (int k = 1; k < 4; k++) { char *nl = strchr(ln[k - 1], '\n'); if (!nl) break; *nl = 0; ln[k] = nl + 1; }
        if (!ln[3]) break;
        ln[3][strcspn(ln[3], "\n")] = 0;
        launch_sys = atoi(ln[0]);
        snprintf(launch_src, sizeof(launch_src), "%s", ln[1]);
        snprintf(launch_core, sizeof(launch_core), "%s", ln[2]);
        snprintf(launch_core_name, sizeof(launch_core_name), "%s", ln[3]);
        if (!vfs_exists(launch_src)) { show_toast(T(S_SY_NOLAST)); break; }
        confirm_sel = 0;
        open_modal(UI_CONFIRM_LAUNCH);
        break; }
    case SY_VMC: vfs_mkdir("/dev_hdd0/savedata"); vfs_mkdir(VMC_DIR); ui = UI_BROWSE; open_path_anywhere(VMC_DIR, NULL); break;
    case SY_THEMES: vfs_mkdir(THEME_DIR); ui = UI_BROWSE; open_path_anywhere(THEME_DIR, NULL); break;
    case SY_MOVIAN:
        if (!find_movian()) { show_toast(T(S_SY_NOMOVIAN)); break; }
        snprintf(pending_self, sizeof(pending_self), "%s", movian_self); pending_arg[0] = 0;
        quit_req = 1;
        break;
    case SY_LOCK:
        sy_pin_mode = fm_locked ? 2 : 1;
        osk_purpose = 18;
        if (osk_open(T(fm_locked ? S_SY_PIN_ENTER : S_SY_PIN_NEW), "")) ui = UI_OSK;
        break;
    case SY_RESTART: reboot_req = 1; quit_req = 1; break;
    }
}


/* ---------------------------------------------------------------- System Info (read-only) */
static sysinfo_t si_data;
static int si_done;
static void si_refresh(void) { sysinfo_read(&si_data); si_done = 1; }

static void si_row(float *y, const char *label, const char *val)
{
    L_rrect(28, *y, SCR_W - 56, 34, 10, RGBA8(255, 255, 255, 10));
    L_text_fit(46, *y + 8, 300, label, 13, 1, C_DIM, ALIGN_LEFT);
    L_text_fit(SCR_W - 46, *y + 7, SCR_W - 380, val, 14, 1, C_TEXT, ALIGN_RIGHT);
    *y += 40;
}

static void draw_tools_sysinfo(void)
{
    tl_title(T(S_T_SI), T(S_T_SI_D));
    if (!si_done) return;
    float y = 78;
    char v[96];

    snprintf(v, sizeof(v), "%s", si_data.fw);
    si_row(&y, T(S_SI_FW), v);

    if (si_data.have_temp) {
        snprintf(v, sizeof(v), "%d\xC2\xB0""C", si_data.cpu_c); si_row(&y, T(S_SI_CPU), v);
        snprintf(v, sizeof(v), "%d\xC2\xB0""C", si_data.rsx_c); si_row(&y, T(S_SI_RSX), v);
    } else {
        si_row(&y, T(S_SI_CPU), "-"); si_row(&y, T(S_SI_RSX), "-");
    }

    if (si_data.have_mem) {
        snprintf(v, sizeof(v), "%u / %u MB", si_data.mem_avail >> 20, si_data.mem_total >> 20);
        si_row(&y, T(S_SI_MEM), v);
    } else si_row(&y, T(S_SI_MEM), "-");

    double gb = si_data.hdd_free / (1024.0 * 1024.0 * 1024.0);
    snprintf(v, sizeof(v), "%.1f GB", gb);
    si_row(&y, T(S_SI_HDD), v);

    si_row(&y, T(S_SI_WEBMAN), T(si_data.webman ? S_SI_YES : S_SI_NO));

    L_text_fit(SCR_W / 2, y + 10, SCR_W - 80, T(S_SI_NOTE), 10, 0, C_DIM, ALIGN_CENTER);
}

static void handle_tools_sysinfo(void)
{
    if (in_pressed & B_CANCEL) { tl_scr = TS_HUB; return; }
    if (in_pressed & B_TRI) si_refresh();
}

/* ---------------------------------------------------------------- dispatch */
static void tools_open(void) { tl_scr = TS_HUB; tl_anim = 0; tl_scan_dests(); ui = UI_TOOLS; }

static void draw_tools(void)
{
    tl_anim += (1.0f - tl_anim) * 0.2f;
    switch (tl_scr) {
        case TS_HUB: draw_tools_hub(); break;
        case TS_DISC: draw_tools_disc(); break;
        case TS_SAVES: draw_tools_saves(); break;
        case TS_SPACE: draw_tools_space(); break;
        case TS_SEARCH: draw_tools_search(); break;
        case TS_DL: draw_tools_dl(); break;
        case TS_UPD: draw_tools_upd(); break;
        case TS_NET: draw_tools_net(); break;
        case TS_RP: draw_tools_rp(); break;
        case TS_SYS: draw_tools_sys(); break;
        case TS_SYSINFO: draw_tools_sysinfo(); break;
    }
}

static void draw_tools_hints(void)
{
    hint_t h[6]; int n = 0;
    switch (tl_scr) {
        case TS_HUB: h[n++] = (hint_t){ ok_icon, S_ENTER }; break;
        case TS_DISC: if (dc_state == 1) h[n++] = (hint_t){ ok_icon, S_CHANGE }; h[n++] = (hint_t){ BTN_SELECT, S_REFRESH }; break;
        case TS_SAVES: h[n++] = (hint_t){ ok_icon, sv_tab ? S_RESTORE : S_BACKUP }; h[n++] = (hint_t){ BTN_SQUARE, S_MARK }; h[n++] = (hint_t){ BTN_L1, S_SWITCH }; break;
        case TS_SPACE: h[n++] = (hint_t){ ok_icon, S_OPEN }; h[n++] = (hint_t){ BTN_TRIANGLE, S_GO_TO }; break;
        case TS_SEARCH: h[n++] = (hint_t){ ok_icon, S_GO_TO }; h[n++] = (hint_t){ BTN_SQUARE, S_NEW_SEARCH }; break;
        case TS_DL: h[n++] = (hint_t){ ok_icon, S_DL_ACT }; h[n++] = (hint_t){ BTN_SQUARE, S_DL_ADD }; h[n++] = (hint_t){ BTN_TRIANGLE, S_DL_REMOVE }; break;
        case TS_UPD: if (up_view) { h[n++] = (hint_t){ ok_icon, S_DOWNLOAD }; } else { h[n++] = (hint_t){ ok_icon, S_UPD_CHECK }; h[n++] = (hint_t){ BTN_SQUARE, S_UPD_BYID }; } break;
        case TS_NET: h[n++] = (hint_t){ ok_icon, S_OPEN }; h[n++] = (hint_t){ BTN_SQUARE, S_NET_ADD }; h[n++] = (hint_t){ BTN_TRIANGLE, S_DELETE_ACT }; break;
        case TS_SYS: h[n++] = (hint_t){ ok_icon, S_SY_RUN }; break;
        case TS_SYSINFO: h[n++] = (hint_t){ BTN_TRIANGLE, S_SI_REFRESH }; break;
        case TS_RP: if (rp_confirm) h[n++] = (hint_t){ ok_icon, S_RP_CONFIRM }; else if (!rp_have) h[n++] = (hint_t){ ok_icon, S_RP_REGISTER }; else h[n++] = (hint_t){ BTN_SQUARE, S_RP_NEW }; if (rp_pending) h[n++] = (hint_t){ BTN_TRIANGLE, S_RP_RESTART }; h[n++] = (hint_t){ BTN_SELECT, S_RP_DUMP }; break;
    }
    h[n++] = (hint_t){ cancel_icon, S_BACK };
    draw_hints(h, n);
}

static void handle_tools(void)
{
    switch (tl_scr) {
    case TS_HUB: {
        uint32_t L = RTL() ? B_RIGHT : B_LEFT, R = RTL() ? B_LEFT : B_RIGHT;
        if (in_pressed & B_CANCEL) { ui = UI_BROWSE; return; }
        if ((in_active & R) && tl_sel % TL_COLS < TL_COLS - 1 && tl_sel + 1 < TL_N) tl_sel++;
        if ((in_active & L) && tl_sel % TL_COLS > 0) tl_sel--;
        if ((in_active & B_DOWN) && tl_sel < TL_COLS) { tl_sel += TL_COLS; if (tl_sel >= TL_N) tl_sel = TL_N - 1; }
        if ((in_active & B_UP) && tl_sel >= TL_COLS) tl_sel -= TL_COLS;
        if (in_pressed & B_OK) {
            tl_scan_dests();
            if (tl_sel == 0) { tl_scr = TS_DISC; dc_dest = 0; for (int k = 0; k < tl_ndest; k++) if (vols[tl_dests[k]].kind == 1) { dc_dest = k; break; } dc_start_probe(); }
            else if (tl_sel == 1) { tl_scr = TS_SAVES; sv_scan_usb(); sv_scan(); }
            else if (tl_sel == 2) { tl_scr = TS_SPACE; snprintf(sp_root, sizeof(sp_root), "%s", cwd[0] ? cwd : "/dev_hdd0"); sp_open(sp_root); }
            else if (tl_sel == 3) { tl_scr = TS_SEARCH; search_cancel(); sr_begin(); }
            else if (tl_sel == 4) { tl_scr = TS_DL; dl_sel = 0; }
            else if (tl_sel == 5) { tl_scr = TS_UPD; up_scan(); }
            else if (tl_sel == 6) { tl_scr = TS_NET; nt_sel = 0; }
            else if (tl_sel == 7) { tl_scr = TS_RP; rp_refresh(); }
            else if (tl_sel == 8) { tl_scr = TS_SYS; sy_sel = 0; sy_refresh(); }
            else { tl_scr = TS_SYSINFO; si_refresh(); }
        }
        break;
    }
    case TS_DISC: handle_tools_disc(); break;
    case TS_SAVES: handle_tools_saves(); break;
    case TS_SPACE: handle_tools_space(); break;
    case TS_SEARCH: handle_tools_search(); break;
    case TS_DL: handle_tools_dl(); break;
    case TS_UPD: handle_tools_upd(); break;
    case TS_NET: handle_tools_net(); break;
    case TS_RP: handle_tools_rp(); break;
    case TS_SYS: handle_tools_sys(); break;
    case TS_SYSINFO: handle_tools_sysinfo(); break;
    }
}

/* called when a tool's copy finishes */
static void tools_after_ops(void)
{
    if (tl_scr == TS_SAVES) sv_scan();
}

/* =========================================================== hex: .tbl tables (Arabization) */
#define TBL_MAX 8192
typedef struct { uint8_t b[4]; uint8_t n; char s[24]; } tbl_e;
static tbl_e *tbl; static int tbl_n;
static int tbl_first[257];          /* entries sorted by first byte, longest first */
static char tbl_name[256];
static int tbl_pick = -1;

static int tbl_cmp(const void *a, const void *b)
{
    const tbl_e *x = a, *y = b;
    if (x->b[0] != y->b[0]) return x->b[0] - y->b[0];
    return y->n - x->n;
}

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static int tbl_load(const char *path)
{
    vfs_file_t *f = vfs_open_read(path);
    if (!f) return 0;
    uint64_t sz = vfs_size(f);
    if (sz > 2 * 1024 * 1024) { vfs_close(f); return 0; }
    char *t = malloc((size_t)sz + 1);
    if (!t) { vfs_close(f); return 0; }
    int64_t r = vfs_read(f, t, (uint32_t)sz); vfs_close(f);
    t[r > 0 ? r : 0] = 0;
    if (!tbl) tbl = malloc(sizeof(tbl_e) * TBL_MAX);
    if (!tbl) { free(t); return 0; }
    tbl_n = 0;
    char *p = t;
    if ((uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBB && (uint8_t)p[2] == 0xBF) p += 3;
    while (*p && tbl_n < TBL_MAX) {
        char *eol = p; while (*eol && *eol != '\n') eol++;
        char save = *eol; *eol = 0;
        char *eq = strchr(p, '=');
        if (eq && hexv(p[0]) >= 0) {
            tbl_e *e = &tbl[tbl_n]; int nb = 0;
            for (char *h = p; h + 1 < eq && nb < 4; h += 2) { int a = hexv(h[0]), b = hexv(h[1]); if (a < 0 || b < 0) break; e->b[nb++] = a << 4 | b; }
            char *v = eq + 1; size_t vl = strlen(v);
            while (vl && (v[vl - 1] == '\r')) v[--vl] = 0;
            if (nb && vl && vl < sizeof(e->s)) { e->n = nb; memcpy(e->s, v, vl + 1); tbl_n++; }
        }
        *eol = save;
        p = *eol ? eol + 1 : eol;
    }
    free(t);
    qsort(tbl, tbl_n, sizeof(tbl_e), tbl_cmp);
    for (int i = 0, j = 0; i <= 256; i++) { while (j < tbl_n && tbl[j].b[0] < i) j++; tbl_first[i] = j; }
    const char *bn = strrchr(path, '/');
    snprintf(tbl_name, sizeof(tbl_name), "%s", bn ? bn + 1 : path);
    return tbl_n;
}

/* longest table entry matching at off; returns its length in bytes, 0 = none */
static int tbl_match(uint64_t off, const char **s)
{
    int b0 = hex_byte(off, NULL);
    if (b0 < 0) return 0;
    for (int i = tbl_first[b0]; i < tbl_first[b0 + 1]; i++) {
        int ok = 1;
        for (int k = 1; k < tbl[i].n && ok; k++) { int v = hex_byte(off + k, NULL); if (v != tbl[i].b[k]) ok = 0; }
        if (ok) { *s = tbl[i].s; return tbl[i].n; }
    }
    return 0;
}

static void tbl_row_text(uint64_t ro, char *out, int on)
{
    int o = 0;
    for (uint64_t c = 0; c < 16 && ro + c < hex_size && o < on - 30;) {
        const char *s; int n = tbl_n ? tbl_match(ro + c, &s) : 0;
        if (n) { int l = strlen(s); memcpy(out + o, s, l); o += l; c += n; }
        else { int v = hex_byte(ro + c, NULL); out[o++] = (!tbl_n && v >= 32 && v < 127) ? (char)v : '.'; c++; }
    }
    out[o] = 0;
}

/* text -> bytes using the table (greedy longest match); without a table, raw UTF-8 */
static int tbl_encode(const char *txt, uint8_t *out, int max, char *bad, int bn)
{
    int o = 0;
    if (!tbl_n) { int l = strlen(txt); if (l > max) l = max; memcpy(out, txt, l); return l; }
    const char *p = txt;
    while (*p && o < max) {
        int best = -1; size_t bl = 0;
        for (int i = 0; i < tbl_n; i++) { size_t l = strlen(tbl[i].s); if (l > bl && !strncmp(p, tbl[i].s, l)) { best = i; bl = l; } }
        if (best < 0) {
            int cl = ((uint8_t)*p >= 0xF0) ? 4 : ((uint8_t)*p >= 0xE0) ? 3 : ((uint8_t)*p >= 0xC0) ? 2 : 1;
            snprintf(bad, bn, "%.*s", cl, p);
            return -1;
        }
        for (int k = 0; k < tbl[best].n && o < max; k++) out[o++] = tbl[best].b[k];
        p += bl;
    }
    return o;
}

/* cycle through the .tbl files next to the open file (then "off") */
static void tbl_cycle(void)
{
    char dir[1400]; snprintf(dir, sizeof(dir), "%s", hex_path);
    char *s = strrchr(dir, '/'); if (s) *s = 0;
    vfs_entry_t *e = malloc(sizeof(vfs_entry_t) * 1024);
    if (!e) return;
    int n = vfs_list(dir, e, 1024), k = 0, cnt = 0;
    char names[64][256];
    for (int i = 0; i < n && cnt < 64; i++) if (!e[i].is_dir && !strcasecmp(ext_of(e[i].name), "tbl")) snprintf(names[cnt++], 256, "%s", e[i].name);
    free(e);
    if (!cnt) { show_toast(T(S_TBL_NONE)); return; }
    tbl_pick++;
    if (tbl_pick >= cnt) { tbl_pick = -1; tbl_n = 0; tbl_name[0] = 0; show_toast(T(S_TBL_OFF)); return; }
    k = tbl_pick;
    char p[1700]; path_join(p, sizeof(p), dir, names[k]);
    int r = tbl_load(p);
    char m[400]; snprintf(m, sizeof(m), T(S_TBL_LOADED), names[k], r);
    show_toast(m);
}

static void hex_find_text(const char *txt)
{
    uint8_t pat[256]; char bad[8];
    int pn = tbl_encode(txt, pat, sizeof(pat), bad, sizeof(bad));
    if (pn < 0) { char m[96]; snprintf(m, sizeof(m), T(S_TBL_BADCHAR), bad); show_toast(m); return; }
    if (pn <= 0) return;
    vfs_file_t *f = vfs_open_read(hex_path);
    if (!f) return;
    const uint32_t CH = 1024 * 1024;
    uint8_t *b = malloc(CH + 256);
    uint64_t pos = hex_cur + 1, limit = pos + 512ULL * 1024 * 1024;
    int found = 0;
    while (b && pos < hex_size && pos < limit && !found) {
        if (vfs_seek(f, pos)) break;
        int64_t r = vfs_read(f, b, CH + pn - 1);
        if (r < pn) break;
        for (int64_t i = 0; i + pn <= r; i++) {
            if (b[i] == pat[0] && !memcmp(b + i, pat, pn)) { hex_cur = pos + i; found = 1; break; }
        }
        pos += CH;
    }
    free(b);
    vfs_close(f);
    if (!found) show_toast(T(S_TBL_NOTFOUND));
}

static void hex_write_text(const char *txt)
{
    uint8_t v[256]; char bad[8];
    int n = tbl_encode(txt, v, sizeof(v), bad, sizeof(bad));
    if (n < 0) { char m[96]; snprintf(m, sizeof(m), T(S_TBL_BADCHAR), bad); show_toast(m); return; }
    int w = 0;
    for (int i = 0; i < n && hex_cur < hex_size; i++) {
        int e = hex_find_edit(hex_cur);
        if (e < 0 && hex_edits < HEX_MAX_EDITS) { e = hex_edits++; hex_edit_off[e] = hex_cur; }
        if (e < 0) break;
        hex_edit_val[e] = v[i]; w++;
        if (hex_cur + 1 < hex_size) hex_cur++; else break;
    }
    char m[96]; snprintf(m, sizeof(m), T(S_TBL_WROTE), w); show_toast(m);
}

#include "webui.h"
#include "menu.h"
#include "mods.h"
#include "ue5.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static volatile int g_web_running = 0;
static int          g_listen_fd   = -1;
static pthread_t    g_web_thread;
static int          g_web_port    = 6165;

static const char k_index_html[] =
"<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>RoN Tactical HUD " RON_MENU_VERSION " // PS5 14.42</title>"
"<style>"
":root{--bg:#070b12;--card:#0e1522;--line:#1d3a4f;--cyan:#19e0ff;--grn:#35ff8a;--amb:#ffb82e;--red:#ff4655;--txt:#eef4fa;--mut:#7f95ab}"
"*{box-sizing:border-box;font-family:system-ui,-apple-system,Segoe UI,sans-serif}"
"body{margin:0;background:radial-gradient(circle at top,#102033 0%,var(--bg) 55%);color:var(--txt);padding:14px;max-width:760px;margin:auto}"
".hdr{display:flex;justify-content:space-between;align-items:center;padding:14px 16px;background:var(--card);border:1px solid var(--line);border-top:3px solid var(--cyan);border-radius:10px;margin-bottom:10px}"
".hdr h1{margin:0;font-size:17px;letter-spacing:1.2px}.hdr small{color:var(--cyan);font-size:12px}"
".telem{display:flex;flex-wrap:wrap;gap:8px;margin-bottom:12px}"
".pill{background:var(--card);border:1px solid var(--line);border-radius:8px;padding:6px 10px;font-size:12px;color:var(--mut)}.pill b{color:var(--txt)}"
".tabs{display:grid;grid-template-columns:repeat(6,1fr);gap:6px;margin-bottom:12px}"
".tab{background:var(--card);border:1px solid var(--line);color:var(--mut);padding:9px 4px;border-radius:8px;font-size:11px;font-weight:700;cursor:pointer;text-align:center}"
".tab.on{color:var(--cyan);border-color:var(--cyan);background:#0c2333}"
".panel{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:10px;display:flex;flex-direction:column;gap:8px}"
".row{display:flex;justify-content:space-between;align-items:center;padding:10px 12px;background:#0a101b;border:1px solid #162638;border-radius:8px;gap:12px}"
".row label{font-size:14px;font-weight:600}"
".btn{background:#122031;color:var(--mut);border:1px solid var(--line);border-radius:7px;padding:7px 14px;font-weight:700;font-size:12px;cursor:pointer;min-width:78px}"
".btn.on{background:#0f4729;color:var(--grn);border-color:var(--grn)}"
".btn.act{background:#342307;color:var(--amb);border-color:var(--amb)}"
"input[type=range]{accent-color:var(--cyan);width:140px}select{background:#122031;color:var(--cyan);border:1px solid var(--line);border-radius:6px;padding:6px 10px;font-weight:700}"
".val{color:var(--cyan);font-weight:700;font-size:13px;min-width:52px;text-align:right;display:inline-block}"
"</style></head><body>"
"<div class='hdr'><div><h1>READY OR NOT // TACTICAL HUD " RON_MENU_VERSION "</h1><small>PS5 FW 14.42 &bull; Live Sync (:6165)</small></div>"
"<button class='btn act' onclick='setVal(\"menu_toggle\",1)'>TOGGLE HUD</button></div>"
"<div class='telem' id='telem'></div>"
"<div class='tabs' id='tabs'></div>"
"<div class='panel' id='panel'>Loading...</div>"
"<script>"
"const TABS=['PLAYER','WEAPONS','ESP','AIMBOT','ARMORY','WORLD'];"
"let curTab=0,S={};"
"async function setVal(k,v){await fetch('/api/set?k='+encodeURIComponent(k)+'&v='+encodeURIComponent(v));await refresh();}"
"function tg(lbl,k){const on=!!S[k];return `<div class='row'><label>${lbl}</label><button class='btn ${on?'on':''}' onclick='setVal(\"${k}\",${on?0:1})'>${on?'ON':'OFF'}</button></div>`;}"
"function sl(lbl,k,mn,mx,st,sfx){const v=S[k]??mn;return `<div class='row'><label>${lbl}</label><div><input type='range' min='${mn}' max='${mx}' step='${st}' value='${v}' onchange='setVal(\"${k}\",this.value)'><span class='val'>${v}${sfx}</span></div></div>`;}"
"function ch(lbl,k,opts){const v=S[k]??0;return `<div class='row'><label>${lbl}</label><select onchange='setVal(\"${k}\",this.value)'>${opts.map((o,i)=>`<option value='${i}' ${i==v?'selected':''}>${o}</option>`).join('')}</select></div>`;}"
"function ac(lbl,k,bl='RUN'){return `<div class='row'><label>${lbl}</label><button class='btn act' onclick='setVal(\"${k}\",1)'>${bl}</button></div>`;}"
"function render(){"
"document.getElementById('telem').innerHTML=`<div class='pill'>HUD: <b>${(S.hud_frames||0)>0?'LIVE ('+S.hud_frames+'f)':'STAGE '+(S.hook_stage||0)}</b></div><div class='pill'>PAD: <b>${S.pad_ok?'OK':'WAIT'}</b></div><div class='pill'>HP: <b>${S.live_hp||0}/${S.live_max_hp||100}</b></div><div class='pill'>HOSTILES: <b>${S.live_suspects_alive||0}</b></div><div class='pill'>WEAPON: <b>${S.live_weapon_name||'None'}</b></div>`;"
"document.getElementById('tabs').innerHTML=TABS.map((t,i)=>`<button class='tab ${i===curTab?'on':''}' onclick='curTab=${i};render()'>${t}</button>`).join('');"
"let h='';"
"if(curTab===0){h+=tg('God Mode (Invincible)','god_mode')+tg('Infinite Health & No Bleed','inf_health_no_bleed')+ac('Instant Full Limb Heal','heal_limbs','HEAL')+tg('No Injury / Carry Slowdown','no_injury_slowdown')+sl('Walk Speed','speed_mult',1,3,0.25,'x')+sl('Sprint Boost','sprint_mult',1,3,0.25,'x');}"
"else if(curTab===1){h+=tg('Infinite Ammo / No Reload','inf_ammo')+tg('Shoot-to-Incapacitate (No Kill)','non_lethal_bullets')+tg('No Recoil','no_recoil')+tg('No Spread','no_spread')+sl('Rapid Fire','fire_rate_mult',1,4,0.25,'x')+sl('Damage Multiplier','dmg_mult',1,100,1,'x')+tg('Infinite SWAT Gear','inf_swat_gear');}"
"else if(curTab===2){h+=tg('Master ESP Overlay','hud_overlay')+tg('2D Unit Boxes','show_boxes')+tg('Health Bars','show_health_bars')+tg('Hostile Snaplines','show_snaplines')+tg('Status & Distance Labels','show_names_dist')+tg('Show Suspects','show_suspects')+tg('Show Civilians','show_civilians')+tg('Show SWAT Team','show_swat')+tg('Hide Downed / Arrested','hide_downed')+tg('Evidence Wall Markers','evidence_markers')+tg('Objective Wall Markers','objective_markers');}"
"else if(curTab===3){h+=tg('Solo AI Target Assist','assist_enabled')+ch('Activation Trigger','assist_mode',['Hold L2','Hold R1','Always'])+ch('Target Bone','assist_bone',['Head','Chest'])+tg('Draw FOV Circle','assist_fov_circle')+sl('FOV Radius','assist_fov_px',60,400,20,'px')+sl('Aim Smoothness','assist_smooth',1,12,0.5,'')+tg('Ignore Surrendered','assist_ignore_surrendered');}"
"else if(curTab===4){h+=ac('Scan Level Weapons','scan_armory','SCAN');(S.armory||[]).forEach((w,i)=>{h+=`<div class='row'><label>${w}</label><button class='btn act' onclick='setVal(\"equip_armory\",${i})'>EQUIP</button></div>`;});if(!(S.armory||[]).length)h+='<div class=row><label style=color:var(--mut)>Tap SCAN while in a mission to list all loaded weapons.</label></div>';}"
"else{h+=sl('Slow-Mo / Time Dilation','time_dilation',0.15,2,0.05,'x')+sl('Field of View (FOV)','fov',60,130,5,' deg')+tg('Freeze AI Movement','freeze_ai')+tg('Invisible to AI','ai_blind')+ac('Force Surrender All Suspects','surrender_all','SURR')+ac('Incapacitate All Suspects','incapacitate_all','INCAP')+ac('Weaken All Hostiles','weaken_all')+ac('Open All Doors','open_doors')+ch('FPS Cap','fps_cap_idx',['Stock','40 FPS','60 FPS','120 FPS','Uncapped'])+tg('Disable VSync','vsync_off')+tg('No Motion Blur','no_motion_blur')+tg('No Depth of Field','no_dof')+tg('No Bloom / Lens Flare','no_bloom')+sl('Screen Percentage','screen_pct',50,100,5,'%')+ac('Activate CheatManager','enable_cheats');}"
"document.getElementById('panel').innerHTML=h;"
"}"
"async function refresh(){try{const r=await fetch('/api/state');S=await r.json();render();}catch(e){}}"
"refresh();setInterval(refresh,1500);"
"</script></body></html>";

static void json_escape(const char *src, char *dst, size_t dst_sz) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 2 < dst_sz; i++) {
        char c = src[i];
        if (c == '"' || c == '\\') { dst[j++] = '\\'; dst[j++] = c; }
        else if ((unsigned char)c >= 32 && (unsigned char)c < 127) { dst[j++] = c; }
    }
    dst[j] = '\0';
}

static void send_http(int fd, const char *ctype, const char *body, size_t body_len) {
    char hdr[256];
    int hlen = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n",
        ctype, body_len);
    if (hlen > 0) (void)send(fd, hdr, (size_t)hlen, 0);
    size_t sent = 0;
    while (sent < body_len) {
        ssize_t r = send(fd, body + sent, body_len - sent, 0);
        if (r <= 0) break;
        sent += (size_t)r;
    }
}

static float clamp_f(float v, float lo, float hi) {
    if (!(v >= lo && v <= hi)) return (v > hi) ? hi : lo;
    return v;
}

static int clamp_i(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void handle_api_set(const char *query) {
    char key[64] = {0}, val[64] = {0};
    const char *kp = strstr(query, "k=");
    const char *vp = strstr(query, "v=");
    if (!kp || !vp) return;
    kp += 2; vp += 2;

    size_t i = 0;
    while (kp[i] && kp[i] != '&' && kp[i] != ' ' && i < sizeof(key) - 1) { key[i] = kp[i]; i++; }
    i = 0;
    while (vp[i] && vp[i] != '&' && vp[i] != ' ' && i < sizeof(val) - 1) { val[i] = vp[i]; i++; }

    int iv = atoi(val);
    float fv = (float)atof(val);
    bool bv = (iv != 0);

    if (strcmp(key, "menu_toggle") == 0)         menu_set_open(!menu_is_open());
    else if (strcmp(key, "god_mode") == 0)       g_mods.god_mode = bv;
    else if (strcmp(key, "inf_health_no_bleed") == 0) g_mods.inf_health_no_bleed = bv;
    else if (strcmp(key, "no_injury_slowdown") == 0)  g_mods.no_injury_slowdown = bv;
    else if (strcmp(key, "speed_mult") == 0)     g_mods.speed_mult = clamp_f(fv, 1.0f, 3.0f);
    else if (strcmp(key, "sprint_mult") == 0)    g_mods.sprint_mult = clamp_f(fv, 1.0f, 3.0f);
    else if (strcmp(key, "inf_ammo") == 0)       g_mods.inf_ammo = bv;
    else if (strcmp(key, "non_lethal_bullets") == 0) g_mods.non_lethal_bullets = bv;
    else if (strcmp(key, "no_recoil") == 0)      g_mods.no_recoil = bv;
    else if (strcmp(key, "no_spread") == 0)      g_mods.no_spread = bv;
    else if (strcmp(key, "fire_rate_mult") == 0) g_mods.fire_rate_mult = clamp_f(fv, 1.0f, 4.0f);
    else if (strcmp(key, "dmg_mult") == 0)       g_mods.dmg_mult = clamp_f(fv, 1.0f, 100.0f);
    else if (strcmp(key, "inf_swat_gear") == 0)  g_mods.inf_swat_gear = bv;
    else if (strcmp(key, "hud_overlay") == 0)    g_mods.hud_overlay = bv;
    else if (strcmp(key, "show_boxes") == 0)     g_mods.show_boxes = bv;
    else if (strcmp(key, "show_health_bars") == 0) g_mods.show_health_bars = bv;
    else if (strcmp(key, "show_snaplines") == 0) g_mods.show_snaplines = bv;
    else if (strcmp(key, "show_names_dist") == 0) g_mods.show_names_dist = bv;
    else if (strcmp(key, "show_suspects") == 0)  g_mods.show_suspects = bv;
    else if (strcmp(key, "show_civilians") == 0) g_mods.show_civilians = bv;
    else if (strcmp(key, "show_swat") == 0)      g_mods.show_swat = bv;
    else if (strcmp(key, "hide_downed") == 0)    g_mods.hide_downed = bv;
    else if (strcmp(key, "evidence_markers") == 0)  g_mods.evidence_markers = bv;
    else if (strcmp(key, "objective_markers") == 0) g_mods.objective_markers = bv;
    else if (strcmp(key, "assist_enabled") == 0) g_mods.assist_enabled = bv;
    else if (strcmp(key, "assist_mode") == 0)    g_mods.assist_mode = clamp_i(iv, 0, 2);
    else if (strcmp(key, "assist_bone") == 0)    g_mods.assist_bone = clamp_i(iv, 0, 1);
    else if (strcmp(key, "assist_fov_circle") == 0) g_mods.assist_fov_circle = bv;
    else if (strcmp(key, "assist_fov_px") == 0)  g_mods.assist_fov_px = clamp_f(fv, 60.0f, 400.0f);
    else if (strcmp(key, "assist_smooth") == 0)  g_mods.assist_smooth = clamp_f(fv, 1.0f, 12.0f);
    else if (strcmp(key, "assist_ignore_surrendered") == 0) g_mods.assist_ignore_surrendered = bv;
    else if (strcmp(key, "time_dilation") == 0)  { g_mods.time_dilation = clamp_f(fv, 0.15f, 2.0f); g_mods.req_apply_time = 1; }
    else if (strcmp(key, "fov") == 0)            { g_mods.fov = clamp_f(fv, 60.0f, 130.0f); g_mods.req_apply_fov = 1; }
    else if (strcmp(key, "freeze_ai") == 0)      g_mods.freeze_ai = bv;
    else if (strcmp(key, "ai_blind") == 0)       g_mods.ai_blind = bv;
    else if (strcmp(key, "fps_cap_idx") == 0)    { g_mods.fps_cap_idx = clamp_i(iv, 0, 4); g_mods.req_apply_gfx = 1; }
    else if (strcmp(key, "vsync_off") == 0)      { g_mods.vsync_off = bv; g_mods.req_apply_gfx = 1; }
    else if (strcmp(key, "no_motion_blur") == 0) { g_mods.no_motion_blur = bv; g_mods.req_apply_gfx = 1; }
    else if (strcmp(key, "no_dof") == 0)         { g_mods.no_dof = bv; g_mods.req_apply_gfx = 1; }
    else if (strcmp(key, "no_bloom") == 0)       { g_mods.no_bloom = bv; g_mods.no_lens_flare = bv; g_mods.req_apply_gfx = 1; }
    else if (strcmp(key, "screen_pct") == 0)     { g_mods.screen_pct = clamp_i(iv, 50, 100); g_mods.req_apply_gfx = 1; }
    else if (strcmp(key, "heal_limbs") == 0)     g_mods.req_heal_limbs = 1;
    else if (strcmp(key, "weaken_all") == 0)     g_mods.req_weaken_all = 1;
    else if (strcmp(key, "surrender_all") == 0)  g_mods.req_surrender_all = 1;
    else if (strcmp(key, "incapacitate_all") == 0) g_mods.req_incapacitate_all = 1;
    else if (strcmp(key, "open_doors") == 0)     g_mods.req_open_doors = 1;
    else if (strcmp(key, "enable_cheats") == 0)  g_mods.req_enable_cheats = 1;
    else if (strcmp(key, "scan_armory") == 0)    g_mods.req_scan_armory = 1;
    else if (strcmp(key, "equip_armory") == 0)   g_mods.req_equip_armory_idx = iv;
}

static void handle_api_state(int fd) {
    char buf[4096];
    char wep_esc[96];
    json_escape(g_mods.live_weapon_name, wep_esc, sizeof(wep_esc));

    int n = snprintf(buf, sizeof(buf),
        "{\"hud_frames\":%u,\"hook_stage\":%u,\"pad_ok\":%d,\"pad_btns\":%u,"
        "\"god_mode\":%d,\"inf_health_no_bleed\":%d,\"no_injury_slowdown\":%d,"
        "\"speed_mult\":%.2f,\"sprint_mult\":%.2f,"
        "\"inf_ammo\":%d,\"non_lethal_bullets\":%d,\"no_recoil\":%d,\"no_spread\":%d,"
        "\"fire_rate_mult\":%.2f,\"dmg_mult\":%.1f,\"inf_swat_gear\":%d,"
        "\"hud_overlay\":%d,\"show_boxes\":%d,\"show_health_bars\":%d,"
        "\"show_snaplines\":%d,\"show_names_dist\":%d,\"show_suspects\":%d,"
        "\"show_civilians\":%d,\"show_swat\":%d,\"hide_downed\":%d,"
        "\"evidence_markers\":%d,\"objective_markers\":%d,"
        "\"assist_enabled\":%d,\"assist_mode\":%d,\"assist_bone\":%d,"
        "\"assist_fov_circle\":%d,\"assist_fov_px\":%.0f,\"assist_smooth\":%.1f,"
        "\"assist_ignore_surrendered\":%d,"
        "\"time_dilation\":%.2f,\"fov\":%.0f,\"freeze_ai\":%d,\"ai_blind\":%d,"
        "\"fps_cap_idx\":%d,\"vsync_off\":%d,\"no_motion_blur\":%d,"
        "\"no_dof\":%d,\"no_bloom\":%d,\"screen_pct\":%d,"
        "\"live_hp\":%d,\"live_max_hp\":%d,\"live_suspects_alive\":%d,"
        "\"live_civs_alive\":%d,\"live_weapon_name\":\"%s\",\"armory\":[",
        (unsigned)g_draw_frames, (unsigned)g_hook_stage, (int)g_pad_read_ok, (unsigned)g_pad_buttons,
        g_mods.god_mode, g_mods.inf_health_no_bleed, g_mods.no_injury_slowdown,
        g_mods.speed_mult, g_mods.sprint_mult,
        g_mods.inf_ammo, g_mods.non_lethal_bullets, g_mods.no_recoil, g_mods.no_spread,
        g_mods.fire_rate_mult, g_mods.dmg_mult, g_mods.inf_swat_gear,
        g_mods.hud_overlay, g_mods.show_boxes, g_mods.show_health_bars,
        g_mods.show_snaplines, g_mods.show_names_dist, g_mods.show_suspects,
        g_mods.show_civilians, g_mods.show_swat, g_mods.hide_downed,
        g_mods.evidence_markers, g_mods.objective_markers,
        g_mods.assist_enabled, g_mods.assist_mode, g_mods.assist_bone,
        g_mods.assist_fov_circle, g_mods.assist_fov_px, g_mods.assist_smooth,
        g_mods.assist_ignore_surrendered,
        g_mods.time_dilation, g_mods.fov, g_mods.freeze_ai, g_mods.ai_blind,
        g_mods.fps_cap_idx, g_mods.vsync_off, g_mods.no_motion_blur,
        g_mods.no_dof, g_mods.no_bloom, g_mods.screen_pct,
        g_mods.live_hp, g_mods.live_max_hp, g_mods.live_suspects_alive,
        g_mods.live_civs_alive, wep_esc);

    int cnt = g_mods.armory_count;
    if (cnt > MAX_ARMORY_WEAPONS) cnt = MAX_ARMORY_WEAPONS;
    for (int i = 0; i < cnt && n < (int)sizeof(buf) - 128; i++) {
        char nm[96];
        json_escape(g_mods.armory[i].name, nm, sizeof(nm));
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, "%s\"%s\"", i > 0 ? "," : "", nm);
    }
    if (n < (int)sizeof(buf) - 4) {
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, "]}");
    }
    send_http(fd, "application/json", buf, (size_t)n);
}

static void *web_thread_main(void *arg) {
    (void)arg;
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        ron_log("[WEBUI] socket() failed: %d", errno);
        return NULL;
    }
    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((uint16_t)g_web_port);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ron_log("[WEBUI] bind(:%d) failed: %d", g_web_port, errno);
        close(srv);
        return NULL;
    }
    if (listen(srv, 8) < 0) {
        ron_log("[WEBUI] listen() failed: %d", errno);
        close(srv);
        return NULL;
    }
    g_listen_fd = srv;
    ron_log("[WEBUI] Companion dashboard listening on port %d", g_web_port);

    while (g_web_running) {
        int cli = accept(srv, NULL, NULL);
        if (cli < 0) {
            if (!g_web_running) break;
            usleep(50000);
            continue;
        }
        struct timeval tv = { 2, 0 };
        setsockopt(cli, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(cli, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        char req[1024];
        ssize_t r = recv(cli, req, sizeof(req) - 1, 0);
        if (r > 0) {
            req[r] = '\0';
            if (strncmp(req, "GET /api/state", 14) == 0) {
                handle_api_state(cli);
            } else if (strncmp(req, "GET /api/set?", 13) == 0) {
                handle_api_set(req + 13);
                send_http(cli, "application/json", "{\"ok\":1}", 8);
            } else {
                send_http(cli, "text/html; charset=utf-8", k_index_html, sizeof(k_index_html) - 1);
            }
        }
        close(cli);
    }

    close(srv);
    g_listen_fd = -1;
    return NULL;
}

bool webui_start(int port) {
    if (g_web_running) return true;
    g_web_port    = port;
    g_web_running = 1;
    if (pthread_create(&g_web_thread, NULL, web_thread_main, NULL) != 0) {
        g_web_running = 0;
        return false;
    }
    return true;
}

void webui_stop(void) {
    g_web_running = 0;
    if (g_listen_fd >= 0) {
        shutdown(g_listen_fd, SHUT_RDWR);
        close(g_listen_fd);
        g_listen_fd = -1;
    }
}

/*
 * Port options menu adapter: delegates the SELECT+START menu, config
 * persistence, crash recovery, and overlays to shared menu-extras-vita
 * (vita_menu.h), while preserving all external symbols from port_menu.h.
 */
#include "port_menu.h"
#include "vita_menu.h"
#include "utils/glutil.h"
#include "utils/logger.h"

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>
#include <string.h>

#define SCR_W 960
#define SCR_H 544
#define CAM_LEVEL_DEFAULT 4

#define BTN_L (SCE_CTRL_LTRIGGER | SCE_CTRL_L1)
#define BTN_R (SCE_CTRL_RTRIGGER | SCE_CTRL_R1)

extern const unsigned char font8x8[256 * 8];
const struct {
    const unsigned char *glyphs;
} psvDebugScreenFont = { font8x8 };

static const vita_menu_action_t nova2_actions[A_COUNT] = {
    [A_FIRE]        = { "Fire",                    BTN_R,             A_FIRE },
    [A_JUMP]        = { "Jump",                    SCE_CTRL_CROSS,    A_JUMP },
    [A_INTERACT]    = { "Interact (doors/switch)", SCE_CTRL_UP,       A_INTERACT },
    [A_POWER]       = { "Use power",               BTN_L,             A_POWER },
    [A_POWER_PREV]  = { "Previous power",          SCE_CTRL_LEFT,     A_POWER_PREV },
    [A_POWER_NEXT]  = { "Next power",              SCE_CTRL_RIGHT,    A_POWER_NEXT },
    [A_RELOAD]      = { "Reload",                  SCE_CTRL_CIRCLE,   A_RELOAD },
    [A_WEAPON_NEXT] = { "Next weapon",             SCE_CTRL_TRIANGLE, A_WEAPON_NEXT },
    [A_WEAPON_PREV] = { "Previous weapon",         SCE_CTRL_DOWN,     A_WEAPON_PREV },
    [A_GRENADE]     = { "Grenade",                 SCE_CTRL_SQUARE,   A_GRENADE },
    [A_PAUSE]       = { "Pause",                   SCE_CTRL_START,    A_PAUSE },
    [A_ROCKET]      = { "Rockets (mech)",          BTN_L,             A_ROCKET },
};

uint32_t g_bind[A_COUNT];
int g_touch_hidden = 1;
int g_cam_level = CAM_LEVEL_DEFAULT;
int g_aspect_original = 0, g_filter_smooth = 1, g_fx_low = 1;
int g_eng_w = 960, g_eng_h = 544;

static void sync_common(const vita_menu_config_t *cfg) {
    for (int a = 0; a < A_COUNT; a++)
        g_bind[a] = cfg->bindings[a];
    g_touch_hidden = !cfg->vbuttons_visible;
    g_cam_level = (cfg->cam_sensitivity >= 1 && cfg->cam_sensitivity <= CAM_LEVEL_MAX)
                      ? cfg->cam_sensitivity
                      : CAM_LEVEL_DEFAULT;
    g_aspect_original = cfg->aspect_original;
    g_filter_smooth = !cfg->filter_nearest;
    g_fx_low = !cfg->fx_res_high;
}

static void sync_from_cfg(const vita_menu_config_t *cfg, void *ctx) {
    (void)ctx;
    sync_common(cfg);
    vglWaitVblankStart(cfg->vsync ? GL_TRUE : GL_FALSE);
}

void port_config_load(void) {
    vita_menu_desc_t desc = {
        .game_title = "N.O.V.A. 2",
        .data_slug = "nova2",
        .app_version = "01.10",
        .github_repo = "MetalSyntax/N.O.V.A-2-vita",
        .base_w = 800,
        .base_h = 480,
        .capabilities = VITA_CAP_VBUTTONS | VITA_CAP_CAM_SENS |
                        VITA_CAP_ASPECT | VITA_CAP_FILTER |
                        VITA_CAP_MSAA | VITA_CAP_SHADER |
                        VITA_CAP_FX_RES | VITA_CAP_VSYNC |
                        VITA_CAP_FPS_COUNTER | VITA_CAP_POWER_PROFILE |
                        VITA_CAP_GITHUB_UPDATE | VITA_CAP_GITHUB_ISSUE,
        .actions = nova2_actions,
        .num_actions = A_COUNT,
        .on_apply = sync_from_cfg,
        .user_ctx = NULL,
    };
    vita_menu_init(&desc);

    const vita_menu_config_t *cfg = vita_menu_get_config();
    sync_common(cfg);
    if (g_aspect_original) {
        g_eng_w = 800;
        g_eng_h = 480;
    }
    l_info("config: cam %d/%d, touch %s, vsync %d, msaa %d", g_cam_level,
           CAM_LEVEL_MAX, g_touch_hidden ? "hidden" : "shown", cfg->vsync,
           cfg->msaa);
}

// ---- camera sensitivity OSD (SELECT + D-pad up/down in game) ----

static GLint sv_fbo, sv_box[4];
static GLfloat sv_cc[4];
static GLboolean sv_sc;

static void gl2d_begin(void) {
    sv_sc = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &sv_fbo);
    glGetIntegerv(GL_SCISSOR_BOX, sv_box);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, sv_cc);
    if (sv_fbo)
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_SCISSOR_TEST);
}

static void gl2d_end(void) {
    glScissor(sv_box[0], sv_box[1], sv_box[2], sv_box[3]);
    glClearColor(sv_cc[0], sv_cc[1], sv_cc[2], sv_cc[3]);
    if (!sv_sc)
        glDisable(GL_SCISSOR_TEST);
    if (sv_fbo)
        glBindFramebuffer(GL_FRAMEBUFFER, sv_fbo);
}

static void fill(int x, int y, int w, int h, uint32_t rgb) {
    glScissor(x, SCR_H - y - h, w, h);
    glClearColor(((rgb >> 16) & 0xff) / 255.0f, ((rgb >> 8) & 0xff) / 255.0f,
                 (rgb & 0xff) / 255.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

static uint64_t cam_osd_until;

void cam_adjust(int d) {
    int v = g_cam_level + d;
    g_cam_level = v < 1 ? 1 : v > CAM_LEVEL_MAX ? CAM_LEVEL_MAX : v;
    cam_osd_until = sceKernelGetProcessTimeWide() + 1500000;
}

void cam_osd_draw(void) {
    if (!cam_osd_until || sceKernelGetProcessTimeWide() > cam_osd_until)
        return;
    const int bw = 22, bh = 14, gap = 4, tw = CAM_LEVEL_MAX * (bw + gap) - gap;
    int x0 = (SCR_W - tw) / 2;
    gl2d_begin();
    fill(x0 - 4, 16, tw + 8, bh + 8, 0x000000);
    for (int i = 0; i < CAM_LEVEL_MAX; i++)
        fill(x0 + i * (bw + gap), 20, bw, bh, i < g_cam_level ? 0x33ccff : 0x404040);
    gl2d_end();
}

// ---- menu delegation ----

static int m_need_release = 0;
static uint32_t m_prev = 0;

void menu_open(void) {
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(0, &pad, 1);
    m_prev = pad.buttons;
    m_need_release = 1;
    vita_menu_open();
}

int menu_active(void) {
    return vita_menu_active();
}

int menu_frame(void) {
    SceCtrlData pad;
    SceTouchData touch;
    memset(&pad, 0, sizeof(pad));
    memset(&touch, 0, sizeof(touch));
    sceCtrlPeekBufferPositive(0, &pad, 1);
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) < 1)
        touch.reportNum = 0;

    uint32_t held = pad.buttons;
    uint32_t pressed = held & ~m_prev;
    m_prev = held;

    if (m_need_release) {
        if (held) {
            held = 0;
            pressed = 0;
        } else {
            m_need_release = 0;
        }
    }

    vita_menu_update(held, pressed, &touch);
    return 1;
}

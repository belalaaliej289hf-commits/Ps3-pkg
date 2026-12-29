#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <malloc.h>
#include <math.h>

#include <io/pad.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include <rsx/rsx.h>
#include <rsx/gcm_sys.h>

#define MAX_BUFFERS 2
#define WIDTH 1280
#define HEIGHT 720
#define GROUND_Y 580

typedef struct {
    gcmContextData *context;
    u32 *buffer[MAX_BUFFERS];
    u32 offset[MAX_BUFFERS];
    u32 width;
    u32 height;
    u32 pitch;
    u32 currentBuffer;
} Screen;

typedef struct {
    float x, y;
    float vx, vy;
    int facing;      // 1 = right, -1 = left
    int hp;
    int weapon;      // 0 = Sword, 1 = Gun
    int attackTimer;
    int cooldown;
    u32 color;
} Player;

typedef struct {
    float x, y;
    float vx;
    int owner;
    int active;
} Bullet;

Screen scr;
Player p[2];
Bullet bullets[20];
int running = 1;

void sysutil_callback(u64 status, u64 param, void *userdata) {
    if (status == SYSUTIL_EXIT_GAME) {
        running = 0;
    }
}

void init_video() {
    void *host_addr = memalign(1024 * 1024, 64 * 1024 * 1024);
    scr.context = rsxInit(0x10000, 64 * 1024 * 1024, host_addr);

    videoState state;
    videoGetState(0, 0, &state);
    videoResolution res;
    videoGetResolution(state.displayMode.resolution, &res);

    scr.width = WIDTH;
    scr.height = HEIGHT;
    scr.pitch = scr.width * 4;

    videoConfiguration vconfig;
    memset(&vconfig, 0, sizeof(videoConfiguration));
    vconfig.resolution = VIDEO_RESOLUTION_720;
    vconfig.format = VIDEO_BUFFER_FORMAT_XRGB;
    vconfig.pitch = scr.pitch;
    videoConfigure(0, &vconfig, NULL, 0);
    videoGetState(0, 0, &state);

    gcmSetFlipMode(GCM_FLIP_VSYNC);

    for (int i = 0; i < MAX_BUFFERS; i++) {
        scr.buffer[i] = (u32 *)rsxMemalign(64, scr.height * scr.pitch);
        rsxAddressToOffset(scr.buffer[i], &scr.offset[i]);
        gcmSetDisplayBuffer(i, scr.offset[i], scr.pitch, scr.width, scr.height);
    }
    scr.currentBuffer = 0;
}

void flip_screen() {
    gcmSetFlip(scr.context, scr.currentBuffer);
    rsxFlushBuffer(scr.context);
    gcmSetWaitFlip(scr.context);
    scr.currentBuffer = (scr.currentBuffer + 1) % MAX_BUFFERS;
}

void clear_screen(u32 color) {
    u32 *buf = scr.buffer[scr.currentBuffer];
    int total = scr.width * scr.height;
    for (int i = 0; i < total; i++) {
        buf[i] = color;
    }
}

void draw_rect(int x, int y, int w, int h, u32 color) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)scr.width) w = scr.width - x;
    if (y + h > (int)scr.height) h = scr.height - y;
    if (w <= 0 || h <= 0) return;

    u32 *buf = scr.buffer[scr.currentBuffer];
    for (int j = y; j < y + h; j++) {
        u32 *row = buf + j * scr.width + x;
        for (int i = 0; i < w; i++) {
            row[i] = color;
        }
    }
}

void draw_line(int x0, int y0, int x1, int y1, int thickness, u32 color) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    while (1) {
        draw_rect(x0 - thickness / 2, y0 - thickness / 2, thickness, thickness, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void draw_stickman(Player *pl) {
    int cx = (int)pl->x;
    int cy = (int)pl->y;
    u32 c = pl->color;

    // الرأس
    draw_rect(cx - 14, cy - 110, 28, 28, c);
    draw_rect(cx - 10, cy - 106, 20, 20, 0x00151A28);

    // الجسم
    draw_line(cx, cy - 82, cx, cy - 35, 6, c);

    // الأرجل
    int walk = (pl->vx != 0) ? (int)(sinf(pl->x * 0.1f) * 15) : 12;
    draw_line(cx, cy - 35, cx - walk, cy, 6, c);
    draw_line(cx, cy - 35, cx + walk, cy, 6, c);

    // الأذرع والسلاح
    int handX = cx + (pl->facing * 28);
    int handY = cy - 62;
    draw_line(cx, cy - 72, handX, handY, 5, c);
    draw_line(cx, cy - 72, cx - (pl->facing * 15), cy - 55, 5, c);

    if (pl->weapon == 0) {
        // سيف
        if (pl->attackTimer > 0) {
            draw_line(handX, handY, handX + (pl->facing * 65), handY + 10, 7, 0x0000FFFF);
        } else {
            draw_line(handX, handY, handX + (pl->facing * 25), handY - 45, 5, 0x00CCCCCC);
        }
    } else {
        // مسدس
        draw_rect(handX - 4, handY - 6, pl->facing * 24, 10, 0x00AAAAAA);
        if (pl->attackTimer > 0) {
            draw_rect(handX + pl->facing * 24, handY - 8, pl->facing * 14, 14, 0x00FFAA00);
        }
    }
}

void reset_match() {
    p[0] = (Player){ 300, GROUND_Y, 0, 0, 1, 100, 0, 0, 0, 0x0033CCFF };
    p[1] = (Player){ 980, GROUND_Y, 0, 0, -1, 100, 0, 0, 0, 0x00FF4455 };
    for (int i = 0; i < 20; i++) bullets[i].active = 0;
}

void spawn_bullet(int owner, float x, float y, int dir) {
    for (int i = 0; i < 20; i++) {
        if (!bullets[i].active) {
            bullets[i].active = 1;
            bullets[i].owner = owner;
            bullets[i].x = x;
            bullets[i].y = y;
            bullets[i].vx = dir * 18.0f;
            break;
        }
    }
}

int main(int argc, char *argv[]) {
    sysUtilRegisterCallback(0, sysutil_callback, NULL);
    init_video();
    ioPadInit(7);
    reset_match();

    padInfo padinfo;
    padData paddata[2];
    u16 prev_btn[2] = {0, 0};

    while (running) {
        sysUtilCheckCallback();
        ioPadGetInfo(&padinfo);

        for (int i = 0; i < 2; i++) {
            int other = 1 - i;
            if (padinfo.status[i]) {
                ioPadGetData(i, &paddata[i]);
                u16 btn = (paddata[i].button[2] << 8) | paddata[i].button[3];
                u16 pressed = btn & ~prev_btn[i];
                prev_btn[i] = btn;

                // خروج من اللعبة: Start + Select
                if ((btn & (1 << 3)) && (btn & (1 << 0))) {
                    running = 0;
                }

                // الحركة يمين ويسار
                p[i].vx = 0;
                if (paddata[i].button[3] & (1 << 7) || paddata[i].ANA_L_H < 90) {
                    p[i].vx = -7.0f;
                    p[i].facing = -1;
                }
                if (paddata[i].button[3] & (1 << 5) || paddata[i].ANA_L_H > 165) {
                    p[i].vx = 7.0f;
                    p[i].facing = 1;
                }

                // القفز (زر X)
                if ((pressed & (1 << 14)) && p[i].y >= GROUND_Y) {
                    p[i].vy = -17.0f;
                }

                // تبديل السلاح (زر R1)
                if (pressed & (1 << 11)) {
                    p[i].weapon = 1 - p[i].weapon;
                }

                // الهجوم (زر مربع)
                if ((pressed & (1 << 15)) && p[i].cooldown <= 0) {
                    p[i].attackTimer = 10;
                    if (p[i].weapon == 0) {
                        p[i].cooldown = 20;
                        float dist = fabsf((p[i].x + p[i].facing * 45) - p[other].x);
                        if (dist < 55 && fabsf(p[i].y - p[other].y) < 90) {
                            p[other].hp -= 15;
                            p[other].vx = p[i].facing * 15.0f;
                        }
                    } else {
                        p[i].cooldown = 25;
                        spawn_bullet(i, p[i].x + p[i].facing * 45, p[i].y - 65, p[i].facing);
                    }
                }
            }

            // الفيزياء والجاذبية
            p[i].x += p[i].vx;
            p[i].y += p[i].vy;
            if (p[i].y < GROUND_Y) {
                p[i].vy += 0.85f;
            } else {
                p[i].y = GROUND_Y;
                p[i].vy = 0;
            }

            if (p[i].x < 50) p[i].x = 50;
            if (p[i].x > WIDTH - 50) p[i].x = WIDTH - 50;
            if (p[i].attackTimer > 0) p[i].attackTimer--;
            if (p[i].cooldown > 0) p[i].cooldown--;
        }

        // تحديث الرصاص
        for (int b = 0; b < 20; b++) {
            if (!bullets[b].active) continue;
            bullets[b].x += bullets[b].vx;
            int target = 1 - bullets[b].owner;
            if (fabsf(bullets[b].x - p[target].x) < 25 &&
                bullets[b].y > p[target].y - 110 && bullets[b].y < p[target].y) {
                p[target].hp -= 10;
                bullets[b].active = 0;
            }
            if (bullets[b].x < 0 || bullets[b].x > WIDTH) bullets[b].active = 0;
        }

        if (p[0].hp <= 0 || p[1].hp <= 0) {
            usleep(500000);
            reset_match();
        }

        // الرسم
        clear_screen(0x00151A28);
        draw_rect(0, GROUND_Y, WIDTH, HEIGHT - GROUND_Y, 0x002B3348);
        draw_rect(0, GROUND_Y, WIDTH, 6, 0x004E5D82);

        // أشرطة الصحة
        draw_rect(60, 40, 400, 26, 0x00333333);
        draw_rect(60, 40, p[0].hp * 4, 26, p[0].color);

        draw_rect(WIDTH - 460, 40, 400, 26, 0x00333333);
        draw_rect(WIDTH - 460 + (400 - p[1].hp * 4), 40, p[1].hp * 4, 26, p[1].color);

        draw_stickman(&p[0]);
        draw_stickman(&p[1]);

        for (int b = 0; b < 20; b++) {
            if (bullets[b].active) {
                draw_rect((int)bullets[b].x - 6, (int)bullets[b].y - 3, 12, 6, 0x00FFEE00);
            }
        }

        flip_screen();
    }

    ioPadEnd();
    return 0;
}

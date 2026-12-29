#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <math.h>
#include <sysutil/video.h>
#include <sysutil/sysutil.h>
#include <io/pad.h>
#include <rsx/rsx.h>

typedef struct { u32 *ptr; u32 offset; int w, h; } Buffer;
gcmContextData *ctx;
Buffer buf[2];
int curBuf = 0, running = 1, state = 0, menuSel = 0, numP = 2, mode = 0, mapId = 0, wave = 1;

typedef struct { float x, y, vx, vy; int hp, maxHp, dir, wep, cd, anim, act; u32 col; } Player;
typedef struct { float x, y; int hp, maxHp, boss, act; } Enemy;
typedef struct { float x, y, vx; int own, type, act; } Bullet;

Player P[4];
Enemy E[15];
Bullet B[40];

void sys_cb(u64 st, u64 p, void *u) { if (st == SYSUTIL_EXIT_GAME) running = 0; }

void initScreen() {
    void *host = memalign(1024*1024, 1024*1024*16);
    rsxInit(&ctx, 0x10000, 1024*1024*16, host);
    videoState st; videoGetState(0, 0, &st);
    videoResolution res; videoGetResolution(st.displayMode.resolution, &res);
    videoConfiguration vc = {0};
    vc.resolution = st.displayMode.resolution;
    vc.format = VIDEO_BUFFER_FORMAT_XRGB;
    vc.pitch = res.width * 4;
    videoConfigure(0, &vc, NULL, 0);
    for (int i = 0; i < 2; i++) {
        buf[i].w = res.width; buf[i].h = res.height;
        buf[i].ptr = (u32 *)rsxMemalign(64, res.width * res.height * 4);
        rsxAddressToOffset(buf[i].ptr, &buf[i].offset);
        gcmSetDisplayBuffer(i, buf[i].offset, res.width * 4, res.width, res.height);
    }
}

void rect(int x, int y, int w, int h, u32 c) {
    int bw = buf[curBuf].w, bh = buf[curBuf].h;
    if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
    if (x + w > bw) w = bw - x; if (y + h > bh) h = bh - y;
    for (int j = y; j < y + h; j++) {
        u32 *row = buf[curBuf].ptr + j * bw + x;
        for (int i = 0; i < w; i++) row[i] = c;
    }
}

void line(int x0, int y0, int x1, int y1, int t, u32 c) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    while (1) {
        rect(x0 - t/2, y0 - t/2, t, t, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void stickman(int x, int y, int d, int f, int w, int a, int s, u32 c) {
    rect(x - 10*s, y - 65*s, 20*s, 20*s, c);
    rect(x + (d > 0 ? 3*s : -7*s), y - 60*s, 4*s, 4*s, 0x00FFFFFF);
    line(x, y - 45*s, x, y - 15*s, 4*s, c);
    int sw = (f % 20 < 10) ? 10*s : -10*s;
    line(x, y - 15*s, x - sw, y + 10*s, 4*s, c);
    line(x, y - 15*s, x + sw, y + 10*s, 4*s, c);
    int hx = x + d * 18 * s, hy = y - 32 * s;
    line(x, y - 38*s, hx, hy, 4*s, c);
    if (w == 0) line(hx, hy, hx + d*(a > 0 ? 38*s : 15*s), hy + (a > 0 ? 5*s : -28*s), 4*s, 0x0000FFFF);
    else if (w == 1) rect(hx - (d < 0 ? 12*s : 0), hy - 4*s, 14*s, 7*s, 0x00AAAAAA);
    else rect(hx - (d < 0 ? 25*s : 5*s), hy - 8*s, 32*s, 10*s, 0x00228822);
}

void spawnWave() {
    for (int i = 0; i < 15; i++) E[i].act = 0;
    if (mode == 1) {
        E[0] = (Enemy){buf[0].w - 250, buf[0].h - 130, 500 * numP, 500 * numP, 1, 1};
    } else if (mode == 0) {
        int n = (3 + wave * 2 > 15) ? 15 : 3 + wave * 2;
        for (int i = 0; i < n; i++)
            E[i] = (Enemy){(i % 2 == 0) ? 50 - i*40 : buf[0].w - 50 + i*40, buf[0].h - 110, 60 + wave*15, 60 + wave*15, 0, 1};
    }
}

void resetMatch() {
    u32 cols[4] = {0x003399FF, 0x00FF3333, 0x0033FF33, 0x00FFFF33};
    for (int i = 0; i < 4; i++)
        P[i] = (Player){200 + i*120, buf[0].h - 110, 0, 0, 100, 100, 1, 0, 0, 0, (i < numP), cols[i]};
    for (int i = 0; i < 40; i++) B[i].act = 0;
    wave = 1; spawnWave();
}

void shoot(float x, float y, int d, int own, int t) {
    for (int i = 0; i < 40; i++) if (!B[i].act) {
        B[i] = (Bullet){x, y, d * (t == 2 ? 14.0f : 20.0f), own, t, 1}; break;
    }
}

int main() {
    sysUtilRegisterCallback(0, sys_cb, NULL);
    initScreen(); ioPadInit(7);
    padInfo pi; padData pd;
    int bw = buf[0].w, bh = buf[0].h, fy = bh - 100, deb = 0;

    while (running) {
        sysUtilCheckCallback(); ioPadGetInfo(&pi);
        if (deb > 0) deb--;

        if (state == 0) {
            rect(0, 0, bw, bh, 0x0010141F);
            rect(bw/2 - 300, 80, 600, 90, 0x00B01515);
            stickman(bw/2 - 220, 145, 1, 0, 0, 1, 1, 0x00FFFFFF);
            stickman(bw/2 + 220, 145, -1, 0, 2, 0, 1, 0x00FFFF00);
            u32 oc[4] = {0x00252D40, 0x00252D40, 0x00252D40, 0x0015803D}; oc[menuSel] = 0x00EAB308;

            rect(bw/2 - 250, 230, 500, 60, oc[0]);
            for (int p = 0; p < numP; p++) stickman(bw/2 - 150 + p*90, 275, 1, 0, 0, 0, 1, 0x00FFFFFF);

            rect(bw/2 - 250, 310, 500, 60, oc[1]);
            rect(bw/2 - 50, 325, 100, 30, mode == 0 ? 0x0022C55E : (mode == 1 ? 0x00EF4444 : 0x003B82F6));

            rect(bw/2 - 250, 390, 500, 60, oc[2]);
            u32 mp[3] = {0x001E293B, 0x007C2D12, 0x00064E3B};
            rect(bw/2 - 80, 405, 160, 30, mp[mapId]);

            rect(bw/2 - 200, 490, 400, 70, menuSel == 3 ? 0x0022C55E : 0x00166534);

            if (pi.status[0] && deb == 0) {
                ioPadGetData(0, &pd);
                if (pd.BTN_DOWN) { menuSel = (menuSel + 1) % 4; deb = 12; }
                if (pd.BTN_UP) { menuSel = (menuSel + 3) % 4; deb = 12; }
                if (pd.BTN_RIGHT || pd.BTN_CROSS) {
                    if (menuSel == 0) numP = (numP % 4) + 1;
                    if (menuSel == 1) mode = (mode + 1) % 3;
                    if (menuSel == 2) mapId = (mapId + 1) % 3;
                    if (menuSel == 3 && pd.BTN_CROSS) { resetMatch(); state = 1; }
                    deb = 12;
                }
            }
        } else {
            rect(0, 0, bw, bh, mapId == 0 ? 0x000F172A : (mapId == 1 ? 0x00451A03 : 0x00022C22));
            rect(bw - 220, 80, 90, 90, mapId == 1 ? 0x00F97316 : 0x00E2E8F0);
            rect(0, fy, bw, 100, mapId == 0 ? 0x00334155 : (mapId == 1 ? 0x009A3412 : 0x00065F46));

            int alive = 0;
            for (int i = 0; i < numP; i++) {
                if (!P[i].act || P[i].hp <= 0) continue;
                alive++;
                rect(30 + i*280, 25, 220, 22, 0x00333333);
                rect(30 + i*280, 25, (220 * P[i].hp) / P[i].maxHp, 22, P[i].col);
                if (P[i].cd > 0) P[i].cd--;
                if (P[i].anim > 0) P[i].anim--;

                if (pi.status[i]) {
                    ioPadGetData(i, &pd);
                    if (pd.BTN_START && pd.BTN_SELECT) state = 0;
                    P[i].vx = 0;
                    if (pd.BTN_LEFT || pd.ANA_L_H < 90) { P[i].vx = -7; P[i].dir = -1; }
                    if (pd.BTN_RIGHT || pd.ANA_L_H > 165) { P[i].vx = 7; P[i].dir = 1; }
                    if (pd.BTN_CROSS && P[i].y >= fy - 10) P[i].vy = -17;
                    if ((pd.BTN_TRIANGLE || pd.BTN_R1) && P[i].cd == 0) { P[i].wep = (P[i].wep + 1) % 3; P[i].cd = 15; }
                    if ((pd.BTN_SQUARE || pd.BTN_R2) && P[i].cd == 0) {
                        P[i].anim = 10;
                        if (P[i].wep == 0) {
                            P[i].cd = 15;
                            for (int e = 0; e < 15; e++) if (E[e].act && fabs(E[e].x - (P[i].x + P[i].dir*40)) < 65) E[e].hp -= 45;
                            if (mode == 2) for (int p = 0; p < numP; p++) if (p != i && P[p].hp > 0 && fabs(P[p].x - (P[i].x + P[i].dir*40)) < 55) P[p].hp -= 25;
                        } else {
                            P[i].cd = (P[i].wep == 2) ? 35 : 12;
                            shoot(P[i].x + P[i].dir*28, P[i].y - 35, P[i].dir, i, P[i].wep);
                        }
                    }
                }
                P[i].x += P[i].vx; P[i].y += P[i].vy; P[i].vy += 0.9f;
                if (P[i].y > fy - 10) { P[i].y = fy - 10; P[i].vy = 0; }
                if (P[i].x < 30) P[i].x = 30;
                if (P[i].x > bw - 30) P[i].x = bw - 30;
                stickman((int)P[i].x, (int)P[i].y, P[i].dir, (int)fabs(P[i].x), P[i].wep, P[i].anim, 1, P[i].col);
            }

            int actE = 0;
            for (int e = 0; e < 15; e++) {
                if (!E[e].act) continue;
                if (E[e].hp <= 0) { E[e].act = 0; continue; }
                actE++;
                int tgt = -1; float md = 99999;
                for (int p = 0; p < numP; p++) if (P[p].act && P[p].hp > 0) {
                    float d = fabs(P[p].x - E[e].x); if (d < md) { md = d; tgt = p; }
                }
                if (tgt != -1) {
                    int d = (P[tgt].x > E[e].x) ? 1 : -1;
                    E[e].x += d * (E[e].boss ? 2.2f : 3.2f);
                    if (md < (E[e].boss ? 75 : 40)) P[tgt].hp -= (E[e].boss ? 2 : 1);
                    int sc = E[e].boss ? 3 : 1;
                    stickman((int)E[e].x, (int)E[e].y - (E[e].boss ? 20 : 0), d, (int)fabs(E[e].x), 0, 1, sc, E[e].boss ? 0x00DC2626 : 0x0016A34A);
                    rect((int)E[e].x - 25*sc, (int)E[e].y - 80*sc, 50*sc, 8, 0x00222222);
                    rect((int)E[e].x - 25*sc, (int)E[e].y - 80*sc, (50*sc * E[e].hp) / E[e].maxHp, 8, 0x00EF4444);
                }
            }

            for (int b = 0; b < 40; b++) {
                if (!B[b].act) continue;
                B[b].x += B[b].vx;
                if (B[b].x < 0 || B[b].x > bw) { B[b].act = 0; continue; }
                int sz = (B[b].type == 2) ? 14 : 7;
                rect((int)B[b].x, (int)B[b].y, sz*2, sz, B[b].type == 2 ? 0x00F97316 : 0x00FFFF00);
                for (int e = 0; e < 15; e++) if (E[e].act && fabs(E[e].x - B[b].x) < (E[e].boss ? 60 : 30)) {
                    E[e].hp -= (B[b].type == 2 ? 120 : 30); B[b].act = 0; break;
                }
                if (mode == 2 && B[b].act) for (int p = 0; p < numP; p++) if (p != B[b].own && P[p].hp > 0 && fabs(P[p].x - B[b].x) < 25) {
                    P[p].hp -= (B[b].type == 2 ? 60 : 20); B[b].act = 0; break;
                }
            }
            if (mode != 2 && actE == 0) { wave++; spawnWave(); }
            if (alive == 0 || (mode == 2 && numP > 1 && alive <= 1)) state = 0;
        }
        gcmSetFlip(ctx, curBuf); rsxFlushBuffer(ctx); gcmSetWaitFlip(ctx); curBuf = !curBuf;
    }
    ioPadEnd();
    return 0;
}

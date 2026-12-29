#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <math.h>
#include <unistd.h>
#include <sysutil/video.h>
#include <sysutil/sysutil.h>
#include <io/pad.h>
#include <rsx/rsx.h>

#define MAX_PLAYERS 4
#define MAX_ENEMIES 15
#define MAX_BULLETS 40

typedef struct {
    u32 *ptr;
    u32 offset;
    int width;
    int height;
} Buffer;

gcmContextData *context;
Buffer buffers[2];
int currentBuffer = 0;

int gameState = 0; // 0 = Main Menu, 1 = Playing
int menuSelection = 0;
int numPlayers = 2;
int gameMode = 0; // 0: Zombies, 1: Boss Fight, 2: PvP Arena
int currentMap = 0; // 0: Night City, 1: Blood Desert, 2: Cyber Lab
int wave = 1;
int running = 1;

typedef struct {
    float x, y, vx, vy;
    int hp, maxHp;
    int facing;
    int weapon; // 0: Sword, 1: Pistol, 2: RPG
    int cooldown;
    int attackAnim;
    int active;
    u32 color;
} Player;

typedef struct {
    float x, y, vx;
    int hp, maxHp;
    int isBoss;
    int active;
} Enemy;

typedef struct {
    float x, y, vx;
    int owner;
    int type;
    int active;
} Projectile;

Player players[MAX_PLAYERS];
Enemy enemies[MAX_ENEMIES];
Projectile bullets[MAX_BULLETS];

void sysutil_callback(u64 status, u64 param, void *userdata) {
    if (status == SYSUTIL_EXIT_GAME) running = 0;
}

void initScreen() {
    void *host_addr = memalign(1024 * 1024, 1024 * 1024 * 16);
    context = rsxInit(0x10000, 1024 * 1024 * 16, host_addr);
    videoState state;
    videoGetState(0, 0, &state);
    videoResolution res;
    videoGetResolution(state.displayMode.resolution, &res);

    videoConfiguration vconfig;
    memset(&vconfig, 0, sizeof(videoConfiguration));
    vconfig.resolution = state.displayMode.resolution;
    vconfig.format = VIDEO_BUFFER_FORMAT_XRGB;
    vconfig.pitch = res.width * 4;
    videoConfigure(0, &vconfig, NULL, 0);

    for (int i = 0; i < 2; i++) {
        buffers[i].width = res.width;
        buffers[i].height = res.height;
        buffers[i].ptr = (u32 *)rsxMemalign(64, res.width * res.height * 4);
        rsxAddressToOffset(buffers[i].ptr, &buffers[i].offset);
        gcmSetDisplayBuffer(i, buffers[i].offset, res.width * 4, res.width, res.height);
    }
}

void flip() {
    gcmSetFlip(context, currentBuffer);
    rsxFlushBuffer(context);
    gcmSetWaitFlip(context);
    currentBuffer = !currentBuffer;
}

void drawRect(int x, int y, int w, int h, u32 color) {
    int bw = buffers[currentBuffer].width;
    int bh = buffers[currentBuffer].height;
    u32 *ptr = buffers[currentBuffer].ptr;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > bw) w = bw - x;
    if (y + h > bh) h = bh - y;
    if (w <= 0 || h <= 0) return;

    for (int j = y; j < y + h; j++) {
        u32 *row = ptr + j * bw + x;
        for (int i = 0; i < w; i++) row[i] = color;
    }
}

void drawLine(int x0, int y0, int x1, int y1, int thick, u32 color) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    while (1) {
        drawRect(x0 - thick/2, y0 - thick/2, thick, thick, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void drawStickman(int x, int y, int facing, int walkFrame, int weapon, int attackAnim, int scale, u32 color) {
    drawRect(x - 10*scale, y - 65*scale, 20*scale, 20*scale, color);
    drawRect(x + (facing > 0 ? 3*scale : -7*scale), y - 60*scale, 4*scale, 4*scale, 0x00FFFFFF);
    drawLine(x, y - 45*scale, x, y - 15*scale, 4*scale, color);

    int legSwing = (walkFrame % 20 < 10) ? 10*scale : -10*scale;
    drawLine(x, y - 15*scale, x - legSwing, y + 10*scale, 4*scale, color);
    drawLine(x, y - 15*scale, x + legSwing, y + 10*scale, 4*scale, color);

    int handX = x + facing * 18 * scale;
    int handY = y - 32 * scale;
    drawLine(x, y - 38*scale, handX, handY, 4*scale, color);

    if (weapon == 0) { // Laser Sword
        int tipX = handX + facing * (attackAnim > 0 ? 38*scale : 15*scale);
        int tipY = handY + (attackAnim > 0 ? 5*scale : -28*scale);
        drawLine(handX, handY, tipX, tipY, 4*scale, 0x0000FFFF);
    } else if (weapon == 1) { // Pistol
        drawRect(handX - (facing < 0 ? 12*scale : 0), handY - 4*scale, 14*scale, 7*scale, 0x00AAAAAA);
    } else if (weapon == 2) { // RPG
        drawRect(handX - (facing < 0 ? 25*scale : 5*scale), handY - 8*scale, 32*scale, 10*scale, 0x00228822);
    }
}

void spawnWave() {
    for (int i = 0; i < MAX_ENEMIES; i++) enemies[i].active = 0;
    if (gameMode == 1) { // Boss Fight
        enemies[0].active = 1;
        enemies[0].isBoss = 1;
        enemies[0].x = buffers[0].width - 250;
        enemies[0].y = buffers[0].height - 130;
        enemies[0].maxHp = 500 * numPlayers;
        enemies[0].hp = enemies[0].maxHp;
    } else if (gameMode == 0) { // Zombies
        int count = 3 + wave * 2;
        if (count > MAX_ENEMIES) count = MAX_ENEMIES;
        for (int i = 0; i < count; i++) {
            enemies[i].active = 1;
            enemies[i].isBoss = 0;
            enemies[i].x = (i % 2 == 0) ? 50 - i*40 : buffers[0].width - 50 + i*40;
            enemies[i].y = buffers[0].height - 110;
            enemies[i].maxHp = 60 + wave * 15;
            enemies[i].hp = enemies[i].maxHp;
        }
    }
}

void resetMatch() {
    u32 pColors[4] = {0x003399FF, 0x00FF3333, 0x0033FF33, 0x00FFFF33};
    for (int i = 0; i < MAX_PLAYERS; i++) {
        players[i].active = (i < numPlayers);
        players[i].x = 200 + i * 120;
        players[i].y = buffers[0].height - 110;
        players[i].vx = 0; players[i].vy = 0;
        players[i].maxHp = 100; players[i].hp = 100;
        players[i].facing = 1;
        players[i].weapon = 0;
        players[i].cooldown = 0;
        players[i].attackAnim = 0;
        players[i].color = pColors[i];
    }
    for (int i = 0; i < MAX_BULLETS; i++) bullets[i].active = 0;
    wave = 1;
    spawnWave();
}

void fireBullet(float x, float y, int facing, int owner, int type) {
    for (int i = 0; i < MAX_BULLETS; i++) {
        if (!bullets[i].active) {
            bullets[i].active = 1;
            bullets[i].x = x;
            bullets[i].y = y;
            bullets[i].vx = facing * (type == 2 ? 14.0f : 20.0f);
            bullets[i].owner = owner;
            bullets[i].type = type;
            break;
        }
    }
}

int main() {
    sysUtilRegisterCallback(0, sysutil_callback, NULL);
    initScreen();
    ioPadInit(7);
    padInfo padinfo;
    padData paddata;

    int bw = buffers[0].width;
    int bh = buffers[0].height;
    int floorY = bh - 100;
    int menuDebounce = 0;

    while (running) {
        sysUtilCheckCallback();
        ioPadGetInfo(&padinfo);
        if (menuDebounce > 0) menuDebounce--;

        if (gameState == 0) { // MAIN MENU
            drawRect(0, 0, bw, bh, 0x0010141F);
            drawRect(bw/2 - 300, 80, 600, 90, 0x00B01515);
            drawStickman(bw/2 - 220, 145, 1, 0, 0, 1, 1, 0x00FFFFFF);
            drawStickman(bw/2 + 220, 145, -1, 0, 2, 0, 1, 0x00FFFF00);

            u32 optColors[4] = {0x00252D40, 0x00252D40, 0x00252D40, 0x0015803D};
            optColors[menuSelection] = 0x00EAB308;

            // 1. Players Count (1 to 4)
            drawRect(bw/2 - 250, 230, 500, 60, optColors[0]);
            for (int p = 0; p < numPlayers; p++)
                drawStickman(bw/2 - 150 + p*90, 275, 1, 0, 0, 0, 1, 0x00FFFFFF);

            // 2. Game Mode (0: Zombies, 1: Boss, 2: PvP)
            drawRect(bw/2 - 250, 310, 500, 60, optColors[1]);
            if (gameMode == 0) drawRect(bw/2 - 40, 325, 80, 30, 0x0022C55E);
            if (gameMode == 1) drawRect(bw/2 - 60, 320, 120, 40, 0x00EF4444);
            if (gameMode == 2) drawRect(bw/2 - 40, 325, 80, 30, 0x003B82F6);

            // 3. Map Select (0, 1, 2)
            drawRect(bw/2 - 250, 390, 500, 60, optColors[2]);
            u32 mapPreview[3] = {0x001E293B, 0x007C2D12, 0x00064E3B};
            drawRect(bw/2 - 80, 405, 160, 30, mapPreview[currentMap]);

            // 4. START MATCH
            drawRect(bw/2 - 200, 490, 400, 70, menuSelection == 3 ? 0x0022C55E : 0x00166534);

            if (padinfo.status[0]) {
                ioPadGetData(0, &paddata);
                if (menuDebounce == 0) {
                    if (paddata.BTN_DOWN) { menuSelection = (menuSelection + 1) % 4; menuDebounce = 12; }
                    if (paddata.BTN_UP) { menuSelection = (menuSelection + 3) % 4; menuDebounce = 12; }
                    if (paddata.BTN_RIGHT || paddata.BTN_CROSS) {
                        if (menuSelection == 0) numPlayers = (numPlayers % 4) + 1;
                        if (menuSelection == 1) gameMode = (gameMode + 1) % 3;
                        if (menuSelection == 2) currentMap = (currentMap + 1) % 3;
                        if (menuSelection == 3 && paddata.BTN_CROSS) { resetMatch(); gameState = 1; }
                        menuDebounce = 12;
                    }
                }
            }
        }
        else if (gameState == 1) { // GAMEPLAY
            u32 skyCol = (currentMap == 0) ? 0x000F172A : (currentMap == 1 ? 0x00451A03 : 0x00022C22);
            u32 gndCol = (currentMap == 0) ? 0x00334155 : (currentMap == 1 ? 0x009A3412 : 0x00065F46);
            drawRect(0, 0, bw, bh, skyCol);
            drawRect(bw - 220, 80, 90, 90, currentMap == 1 ? 0x00F97316 : 0x00E2E8F0);
            drawRect(0, floorY, bw, 100, gndCol);

            int alivePlayers = 0;

            for (int i = 0; i < numPlayers; i++) {
                if (!players[i].active || players[i].hp <= 0) continue;
                alivePlayers++;

                drawRect(30 + i * 280, 25, 220, 22, 0x00333333);
                drawRect(30 + i * 280, 25, (220 * players[i].hp) / players[i].maxHp, 22, players[i].color);

                if (players[i].cooldown > 0) players[i].cooldown--;

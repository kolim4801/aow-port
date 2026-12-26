/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_setup.h"
#include "platform/aow_platform.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

enum Step { STEP_WELCOME, STEP_SOURCE, STEP_VERIFY, STEP_OPTIONS, STEP_COMPLETE };
enum Action { BACK, NEXT, SOURCE, CYCLE, DEST, MANIFEST, REGISTER, RUN, MUSIC,
              INSTALL, AI, VANILLA, CRT, MOD, MORE, LAUNCHER, GAME };
enum { W = 960, H = 640, NAVY = 0x142641, INK = 0x203550, GOLD = 0xe7bd70,
       PAPER = 0xf3e3bf, WHITE = 0xfff8e6, GREEN = 0x176043, RED = 0x982e2b };
typedef struct {
    SDL_Rect rect;
    enum Action action;
    char *field;
    bool *toggle;
} Control;
static struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_GameController *pad;
    enum Step step;
    Control controls[16];
    int count, focus, pressed;
    bool quit, smoke, registered, verified, music_job, mods_changed;
    char source[1024], dest[1024], manifest[1024], music[1024], detected[16][1024];
    char *user, *options_path, error[640], stage[64], detail[1024];
    size_t found, cycle, page;
    aow_options_t options;
    aow_setup_mod_list_t mods;
    aow_setup_result_t result, pending;
    aow_setup_request_t request;
    SDL_Thread *thread;
    SDL_mutex *lock;
    SDL_atomic_t done;
    double fraction;
} ui;

static void box(SDL_Rect rect, unsigned color)
{
    SDL_SetRenderDrawColor(ui.renderer, color >> 16, color >> 8, color, 255);
    SDL_RenderFillRect(ui.renderer, &rect);
}

static void text(int x, int y, int scale, unsigned color, const char *s)
{
    for (; *s && x + 8 * scale <= W - 44; ++s, x += 8 * scale) {
        const uint8_t *rows = aow_setup_font8x8_glyph((unsigned char)*s);
        for (int j = 0; j < 8; ++j)
            for (int i = 0; i < 8; ++i)
                if (rows[j] & (128 >> i))
                    box((SDL_Rect){x + i*scale, y + j*scale, scale, scale}, color);
    }
}

static void control(enum Action action, int x, int y, int width, const char *label,
                    char *field, bool *toggle)
{
    SDL_Rect r = {x,y,width,40};
    bool focus = ui.count == ui.focus;
    ui.controls[ui.count++] = (Control){r,action,field,toggle};
    box(r, focus ? GOLD : INK);
    box((SDL_Rect){x+3,y+3,width-6,34}, field ? WHITE : focus ? INK : NAVY);
    if (toggle) {
        box((SDL_Rect){x+12,y+10,20,20}, WHITE);
        if (*toggle) box((SDL_Rect){x+15,y+13,14,14}, GREEN);
        x += 32;
        width -= 32;
    }
    int limit = (width-24)/16;
    if (field) {
        text(x,y-20,2,INK,label);
        size_t n = strlen(field);
        if (focus) --limit;
        label = field + (n > (size_t)limit ? n-limit : 0);
        if (focus) box((SDL_Rect){x+12+16*(int)strlen(label),y+10,2,19}, INK);
    }
    char visible[64];
    snprintf(visible,sizeof visible,"%.*s",limit,label);
    text(x+12,y+12,2,field ? INK : focus ? GOLD : WHITE,visible);
}

static void button(enum Action a, int x, int y, int w, const char *s)
{
    control(a,x,y,w,s,NULL,NULL);
}

static void draw(void)
{
    static const char *titles[] = {"Welcome", "Game files", "Verification", "Options", "Setup complete"};
    char buf[128];
    ui.count = 0;
    box((SDL_Rect){0,0,W,H},NAVY);
    box((SDL_Rect){24,24,912,592},GOLD);
    box((SDL_Rect){28,28,904,584},PAPER);
    box((SDL_Rect){32,32,896,74},NAVY);
    text(56,56,3,WHITE,titles[ui.step]);
    snprintf(buf,sizeof buf,"AOW  /  %d OF 5",ui.step+1);
    text(664,59,2,GOLD,buf);
    for (int i=0; i<5; ++i) box((SDL_Rect){56+i*171,115,164,5},i<=(int)ui.step ? GREEN : GOLD);

    const char *next = "Continue";
    if (ui.step == STEP_WELCOME) {
        text(64,184,3,INK,"Age of Wonders");
        text(64,252,2,INK,"This clean-room port uses your own AoW1 files.");
        text(64,288,2,INK,"Choose a GOG v1.36 installer or game directory.");
        text(64,324,2,INK,"Setup checks each file against the manifest.");
        snprintf(buf,sizeof buf,"Auto-detected sources: %zu",ui.found);
        text(64,406,2,GREEN,buf);
        next = "Start";
    } else if (ui.step == STEP_SOURCE) {
        control(SOURCE,56,166,638,"Source EXE or directory",ui.source,NULL);
        button(CYCLE,706,166,198,"Cycle found");
        control(DEST,56,254,848,"Destination data directory",ui.dest,NULL);
        control(MANIFEST,56,342,848,"Manifest",ui.manifest,NULL);
        control(REGISTER,56,420,848,"Register in place (no copy)",NULL,&ui.registered);
        next = "Verify & Extract";
    } else if (ui.step == STEP_VERIFY) {
        SDL_LockMutex(ui.lock);
        text(56,174,2,INK,ui.stage);
        text(56,212,1,INK,ui.detail);
        box((SDL_Rect){56,256,848,26},INK);
        int fill = (int)(840 * ui.fraction);
        if (ui.thread && !fill)
            box((SDL_Rect){60+(int)(SDL_GetTicks()/5%720),260,120,18},GOLD);
        else box((SDL_Rect){60,260,fill,18},GREEN);
        SDL_UnlockMutex(ui.lock);
        if (!ui.thread) {
            button(RUN,56,400,240,ui.verified ? "Run again" : *ui.error ? "Retry" : "Start");
            next = ui.verified ? "Next" : NULL;
        }
    } else if (ui.step == STEP_OPTIONS) {
        control(MUSIC,56,156,552,"Optional AoW_Soundtrack.zip",ui.music,NULL);
        button(INSTALL,620,156,284,ui.result.soundtrack_installed ? "Installed" : "Verify & install");
        control(AI,56,212,264,"--smart-ai",NULL,&ui.options.gameplay.smart_ai);
        control(VANILLA,332,212,320,"--vanilla-rules",NULL,&ui.options.gameplay.vanilla_rules);
        control(CRT,664,212,240,"CRT shader",NULL,&ui.options.display.crt_shader);
        text(56,272,2,INK,ui.mods.count ? "Available mods" : "No mods detected");
        for (size_t i=ui.page; i<ui.mods.count && i<ui.page+4; ++i) {
            aow_setup_mod_entry_t *m = &ui.mods.items[i];
            control(MOD,56,304+46*(int)(i-ui.page),848,m->title ? m->title : m->dir_name,NULL,&m->enabled);
        }
        if (ui.mods.count>4) button(MORE,640,260,264,"More mods");
    } else {
        text(56,238,2,INK,"Data directory");
        text(56,268,1,INK,ui.registered ? ui.source : ui.dest);
        text(56,314,2,INK,"Receipt");
        text(56,344,1,INK,ui.result.receipt_path);
        text(56,390,2,INK,ui.result.soundtrack_installed ? "Soundtrack installed" : "Soundtrack skipped");
        button(LAUNCHER,56,450,400,"Launch Launcher");
        button(GAME,470,450,434,"Launch Game");
        next = "Finish";
    }
    if (ui.step == STEP_VERIFY || ui.step == STEP_COMPLETE) {
        int y = ui.step == STEP_VERIFY ? 312 : 156;
        snprintf(buf,sizeof buf,"%s %zu/%zu files",ui.verified ? "Verified" : "Matched",
                 ui.result.manifest_report.matched,ui.result.manifest_report.total);
        box((SDL_Rect){56,y,848,44},ui.verified ? GREEN : INK);
        text(72,y+14,2,WHITE,buf);
    }
    if (*ui.error) text(56,510,2,RED,ui.error);
    if (!ui.thread) {
        if (ui.step != STEP_COMPLETE) button(BACK,56,550,180,ui.step ? "Back" : "Quit");
        if (next) button(NEXT,564,550,340,next);
    }
    SDL_RenderPresent(ui.renderer);
}

static const char *data_dir(void) { return ui.registered ? ui.source : ui.dest; }

/* The main thread pumps events and paints even during silent hashing or extraction. */
static void progress(const char *stage, const char *detail, double fraction, void *arg)
{
    (void)arg;
    SDL_LockMutex(ui.lock);
    SDL_strlcpy(ui.stage,stage,sizeof ui.stage);
    SDL_strlcpy(ui.detail,detail ? detail : "",sizeof ui.detail);
    ui.fraction = SDL_clamp(fraction,0.0,1.0);
    SDL_UnlockMutex(ui.lock);
}

static int SDLCALL worker(void *arg)
{
    aow_setup_run(&ui.request,progress,arg,&ui.pending);
    SDL_AtomicSet(&ui.done,1);
    return 0;
}

static void go(enum Step step)
{
    ui.step = step;
    ui.focus = step == STEP_WELCOME ? 1 : 0;
    ui.pressed = -1;
    *ui.error = 0;
    if (step == STEP_SOURCE) {
        ui.verified = false;
        ui.result = (aow_setup_result_t){0};
    }
    if (step == STEP_VERIFY)
        progress(ui.verified ? "Verification complete" : "Ready to verify",ui.source,ui.verified,NULL);
    draw();
}

static void start(bool music)
{
    if (ui.smoke) return;
    if (music && !*ui.music) { strcpy(ui.error,"Enter a soundtrack path first."); return; }
    ui.music_job = music;
    if (!music) ui.verified = false;
    ui.request = (aow_setup_request_t){
        .source_path=music ? data_dir() : ui.source, .dest_dir=ui.dest,
        .manifest_path=ui.manifest, .user_dir=ui.user, .soundtrack_path=music ? ui.music : NULL,
        .register_only=music || ui.registered,
        .source_kind=music || ui.registered ? AOW_SETUP_SOURCE_EXISTING_DIR : AOW_SETUP_SOURCE_AUTO
    };
    go(STEP_VERIFY);
    progress(music ? "Checking soundtrack and game files" : "Checking game files",ui.request.source_path,0,NULL);
    SDL_AtomicSet(&ui.done,0);
    ui.thread = SDL_CreateThread(worker,"setup",NULL);
    if (!ui.thread) {
        if (music) go(STEP_OPTIONS);
        strcpy(ui.error,"Could not start setup worker.");
    }
}

static void finish_job(void)
{
    SDL_WaitThread(ui.thread,NULL);
    ui.thread = NULL;
    if (ui.music_job) go(STEP_OPTIONS);
    if (!ui.music_job || ui.pending.status == AOW_SETUP_OK) ui.result = ui.pending;
    ui.verified = ui.result.status == AOW_SETUP_OK;
    if (ui.pending.status != AOW_SETUP_OK) {
        snprintf(ui.error,sizeof ui.error,"%s%s%s",aow_setup_status_name(ui.pending.status),
                 *ui.pending.error_msg ? ": " : "",ui.pending.error_msg);
        progress("Verification failed",ui.pending.error_msg,0,NULL);
    } else {
        progress("Verification complete",data_dir(),1,NULL);
        if (!ui.music_job) ui.focus = 2;
    }
}

static void activate(Control c)
{
    *ui.error = 0;
    if (c.toggle) {
        *c.toggle = !*c.toggle;
        if (c.action == MOD) ui.mods_changed = true;
    } else if (c.action == BACK) {
        if (!ui.step || ui.step == STEP_COMPLETE) ui.quit = true;
        else go(ui.step-1);
    } else if (c.action == CYCLE) {
        if (ui.found) strcpy(ui.source,ui.detected[ui.cycle++ % ui.found]);
        else strcpy(ui.error,"No sources detected. Enter a path.");
    } else if (c.action == MORE) {
        ui.page = ui.page+4 < ui.mods.count ? ui.page+4 : 0;
        ui.focus = 5;
    } else if (c.action == RUN || c.action == INSTALL) {
        start(c.action == INSTALL);
    } else if (c.action == GAME || c.action == LAUNCHER) {
        const char *launcher[] = {"aow-launcher","--user-dir",ui.user,NULL};
        const char *game[] = {"aow-port","--data-dir",data_dir(),"--user-dir",ui.user,NULL};
        if (!ui.smoke && !aow_setup_spawn_process(c.action == GAME ? game : launcher,false,
                                                  NULL,ui.error,sizeof ui.error)) ui.quit = true;
    } else if (c.action == NEXT) {
        switch (ui.step) {
        case STEP_WELCOME: go(STEP_SOURCE); break;
        case STEP_SOURCE:
            if (!*ui.source || !*ui.manifest || (!ui.registered && !*ui.dest))
                strcpy(ui.error,"Fill in the required paths.");
            else if (ui.registered && aow_setup_inspect_path(ui.source) != SETUP_PATH_DIR)
                strcpy(ui.error,"Registration requires a directory.");
            else go(STEP_VERIFY);
            break;
        case STEP_VERIFY:
            if (ui.verified) go(STEP_OPTIONS);
            else start(false);
            break;
        case STEP_OPTIONS:
            if (!ui.smoke && ((ui.mods_changed && !aow_setup_apply_mods_to_options(&ui.mods,&ui.options)) ||
                              !aow_options_save(&ui.options,ui.options_path)))
                strcpy(ui.error,"Could not save options.toml.");
            else go(STEP_COMPLETE);
            break;
        case STEP_COMPLETE: ui.quit = true; break;
        }
    }
}

static void event(SDL_Event e)
{
    if (e.type == SDL_QUIT) ui.quit = true;
    if (e.type == SDL_CONTROLLERDEVICEADDED && !ui.pad)
        ui.pad = SDL_GameControllerOpen(e.cdevice.which);
    if (e.type == SDL_CONTROLLERDEVICEREMOVED && ui.pad &&
        SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(ui.pad)) == e.cdevice.which) {
        SDL_GameControllerClose(ui.pad);
        ui.pad = NULL;
    }
    if (ui.thread || !ui.count) return;
    Control c = ui.controls[ui.focus];
    SDL_Keycode key = e.type == SDL_KEYDOWN ? e.key.keysym.sym : SDLK_UNKNOWN;
    if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        switch (e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: case SDL_CONTROLLER_BUTTON_DPAD_LEFT: key = SDLK_UP; break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: key = SDLK_DOWN; break;
        case SDL_CONTROLLER_BUTTON_A: key = SDLK_RETURN; break;
        case SDL_CONTROLLER_BUTTON_B: key = SDLK_ESCAPE; break;
        case SDL_CONTROLLER_BUTTON_START: activate((Control){.action=NEXT}); return;
        }
    }
    bool touch = e.type == SDL_FINGERDOWN || e.type == SDL_FINGERUP;
    if (touch || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
        if (!touch && (e.button.which == SDL_TOUCH_MOUSEID || e.button.button != SDL_BUTTON_LEFT)) return;
        int w,h;
        SDL_GetWindowSize(ui.window,&w,&h);
        SDL_Point p = touch ? (SDL_Point){(int)(e.tfinger.x*w),(int)(e.tfinger.y*h)}
                            : (SDL_Point){e.button.x,e.button.y};
        int hit = -1;
        for (int i=0; i<ui.count; ++i)
            if (SDL_PointInRect(&p,&ui.controls[i].rect)) hit = i;
        if (e.type == SDL_FINGERDOWN || e.type == SDL_MOUSEBUTTONDOWN) {
            ui.pressed = hit;
            if (hit >= 0) ui.focus = hit;
        } else {
            if (hit >= 0 && hit == ui.pressed) activate(ui.controls[hit]);
            ui.pressed = -1;
        }
    } else if (key == SDLK_ESCAPE) activate((Control){.action=BACK});
    else if (key == SDLK_UP || key == SDLK_LEFT) ui.focus = (ui.focus+ui.count-1)%ui.count;
    else if (key == SDLK_DOWN || key == SDLK_RIGHT || key == SDLK_TAB) ui.focus = (ui.focus+1)%ui.count;
    else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || (key == SDLK_SPACE && !c.field)) {
        if (c.field) ui.focus = (ui.focus+1)%ui.count;
        else activate(c);
    } else if (c.field && key == SDLK_BACKSPACE && *c.field) {
        size_t n = strlen(c.field)-1;
        while (n && (c.field[n]&0xc0) == 0x80) --n;
        c.field[n] = 0;
    } else if (c.field && e.type == SDL_TEXTINPUT && strlen(c.field)+strlen(e.text.text)<1024)
        strcat(c.field,e.text.text);
}

static int smoke(void)
{
    event((SDL_Event){.button={.type=SDL_MOUSEBUTTONDOWN,.button=SDL_BUTTON_LEFT,.x=620,.y=570}});
    event((SDL_Event){.button={.type=SDL_MOUSEBUTTONUP,.button=SDL_BUTTON_LEFT,.x=620,.y=570}});
    if (ui.step != STEP_SOURCE) return 1;
    strcpy(ui.source,"fixture");
    event((SDL_Event){.text={.type=SDL_TEXTINPUT,.text="!"}});
    event((SDL_Event){.key={.type=SDL_KEYDOWN,.keysym.sym=SDLK_BACKSPACE}});
    event((SDL_Event){.tfinger={.type=SDL_FINGERDOWN,.x=.75f,.y=.90f}});
    event((SDL_Event){.tfinger={.type=SDL_FINGERUP,.x=.75f,.y=.90f}});
    if (ui.step != STEP_VERIFY || strcmp(ui.source,"fixture")) return 1;
    progress("Checking files","fixture",0.5,NULL);
    draw();
    ui.result.manifest_report.matched = ui.result.manifest_report.total = 1;
    ui.verified = true;
    progress("Verified","fixture",1,NULL);
    draw();
    SDL_Event next = {.cbutton={.type=SDL_CONTROLLERBUTTONDOWN,.button=SDL_CONTROLLER_BUTTON_START}};
    event(next);
    if (ui.step != STEP_OPTIONS) return 1;
    event(next);
    if (ui.step != STEP_COMPLETE) return 1;
    puts("aow-setup-gui: 5 screens, progress, keyboard, mouse, touch, controller OK");
    return 0;
}

int main(int argc, char **argv)
{
    const char *user = NULL;
    snprintf(ui.manifest, sizeof ui.manifest, "%s", aow_setup_default_manifest_path(argc > 0 ? argv[0] : NULL));
    for (int i=1; i<argc; ++i) {
        const char *arg = argv[i];
        if (!strcmp(arg,"--headless-smoke")) { ui.smoke = true; continue; }
        if (!strcmp(arg,"--help") || !strcmp(arg,"-h")) {
            puts("aow-setup-gui [--source PATH] [--dest DIR] [--manifest FILE] "
                 "[--soundtrack ZIP] [--user-dir DIR] [--headless-smoke]");
            return 0;
        }
        char *path = !strcmp(arg,"--source") ? ui.source : !strcmp(arg,"--dest") ? ui.dest :
                     !strcmp(arg,"--manifest") ? ui.manifest : !strcmp(arg,"--soundtrack") ? ui.music : NULL;
        if ((!path && strcmp(arg,"--user-dir")) || ++i >= argc || !*argv[i] ||
            !strncmp(argv[i],"--",2) || strlen(argv[i])>=1024) {
            fprintf(stderr,"Invalid option or path for %s\n",arg);
            return 2;
        }
        if (path) strcpy(path,argv[i]);
        else user = argv[i];
    }
    int rc = 1;
    ui.user = aow_user_data_dir(user);
    if (!ui.user) return 1;
    ui.options_path = aow_options_path(ui.user);
    char *dest = aow_setup_default_data_dir(ui.user);
    if (!*ui.dest && dest && strlen(dest)<sizeof ui.dest) strcpy(ui.dest,dest);
    aow_free(dest);
    aow_options_defaults(&ui.options);
    if (!ui.options_path || !*ui.dest) goto cleanup;
    if (!ui.smoke) {
        aow_options_load(&ui.options,ui.options_path);
        char *mods = aow_mods_dir(ui.user);
        aow_setup_discover_mods(mods,&ui.options,&ui.mods);
        aow_free(mods);
        ui.found = aow_setup_detect_sources(ui.detected,16);
        if (!*ui.source && ui.found) strcpy(ui.source,ui.detected[ui.cycle++]);
    }
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)) goto cleanup;
    ui.window = SDL_CreateWindow("Age of Wonders | Setup",SDL_WINDOWPOS_CENTERED,
                                 SDL_WINDOWPOS_CENTERED,W,H,ui.smoke ? SDL_WINDOW_HIDDEN : 0);
    if (!ui.window) goto cleanup;
    ui.renderer = SDL_CreateRenderer(ui.window,-1,0);
    if (!ui.renderer) ui.renderer = SDL_CreateRenderer(ui.window,-1,SDL_RENDERER_SOFTWARE);
    ui.lock = SDL_CreateMutex();
    if (!ui.renderer || !ui.lock) goto cleanup;
    SDL_StartTextInput();
    go(STEP_WELCOME);
    if (ui.smoke) rc = smoke();
    else {
        while (!ui.quit) {
            SDL_Event e;
            if (SDL_WaitEventTimeout(&e,ui.thread ? 33 : 250)) event(e);
            if (ui.thread && SDL_AtomicGet(&ui.done)) finish_job();
            draw();
        }
        rc = 0;
    }
    SDL_StopTextInput();
cleanup:
    if (rc) fprintf(stderr,"Setup failed: %s\n",SDL_GetError());
    if (ui.thread) SDL_WaitThread(ui.thread,NULL);
    if (ui.pad) SDL_GameControllerClose(ui.pad);
    if (ui.lock) SDL_DestroyMutex(ui.lock);
    SDL_DestroyRenderer(ui.renderer);
    SDL_DestroyWindow(ui.window);
    SDL_Quit();
    aow_setup_mod_list_free(&ui.mods);
    aow_options_free(&ui.options);
    aow_free(ui.options_path);
    aow_free(ui.user);
    return rc;
}

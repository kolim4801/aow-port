/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "aow_setup.h"
#include "platform/aow_platform.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

enum Action { GAME, EDITOR, SETUP, SAVE, QUIT, AI, VANILLA, CRT, SCALE,
              PREV, NEXT, TOGGLE, UP, DOWN, COUNT };
enum { WIDTH=1040, HEIGHT=640, NAVY=0x142641, BLUE=0x243e60, GOLD=0xe7bd70,
       PAPER=0xf3e3bf, WHITE=0xfff8e6, GREEN=0x166040, RED=0x932922 };
static struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_GameController *pad;
    SDL_Rect buttons[COUNT];
    int focus, pressed;
    bool verified, quit, error, smoke, print, discovery_failed;
    char *user, *path, saves[512], message[512];
    const char *setup;
    aow_launch_config_t launch;
    aow_setup_receipt_t receipt;
    aow_options_t options;
    aow_setup_mod_list_t mods;
    size_t selected;
} app;

static void box(SDL_Rect r, unsigned color)
{
    SDL_SetRenderDrawColor(app.renderer,color>>16,color>>8,color,255);
    SDL_RenderFillRect(app.renderer,&r);
}

static void text(int x, int y, int scale, unsigned color, const char *s)
{
    SDL_SetRenderDrawColor(app.renderer,color>>16,color>>8,color,255);
    for (; *s && x+8*scale <= WIDTH-24; ++s,x+=8*scale) {
        const uint8_t *rows = aow_setup_font8x8_glyph((unsigned char)*s);
        for (int j=0; j<8; ++j)
            for (int i=0; i<8; ++i)
                if (rows[j] & (128>>i))
                    SDL_RenderFillRect(app.renderer,&(SDL_Rect){x+i*scale,y+j*scale,scale,scale});
    }
}

static void button(int id, int x, int y, int w, const char *label)
{
    bool focus = id == app.focus;
    app.buttons[id] = (SDL_Rect){x,y,w,44};
    box(app.buttons[id],focus ? GOLD : BLUE);
    box((SDL_Rect){x+3,y+3,w-6,38},focus ? NAVY : BLUE);
    text(x+(w-16*(int)strlen(label))/2,y+14,2,focus ? GOLD : WHITE,label);
}

static void setting(int id, int y, const char *label, bool on)
{
    char buf[32];
    snprintf(buf,sizeof buf,"[%c] %s",on ? 'X' : ' ',label);
    button(id,620,y,372,buf);
}

static void draw(void)
{
    char buf[128];
    box((SDL_Rect){0,0,WIDTH,HEIGHT},NAVY);
    text(32,28,3,PAPER,"Age of Wonders");
    if (app.verified)
        snprintf(buf,sizeof buf,"VERIFIED %zu/%zu",app.receipt.verified_files,app.receipt.total_files);
    else strcpy(buf,"SETUP REQUIRED");
    box((SDL_Rect){412,18,344,44},app.verified ? GREEN : RED);
    text(428,32,2,WHITE,buf);
    text(778,32,2,GOLD,app.receipt.soundtrack_installed ? "Soundtrack ON" : "Soundtrack OFF");
    text(32,82,2,GOLD,"Data");
    text(134,86,1,WHITE,app.launch.data_dir ? app.launch.data_dir : "Choose Setup Wizard");
    text(32,112,2,GOLD,"Saves");
    text(134,116,1,WHITE,app.saves);
    box((SDL_Rect){28,154,550,340},PAPER);
    box((SDL_Rect){598,154,414,340},PAPER);
    text(48,176,2,NAVY,"Mods/");
    if (app.mods.count) {
        aow_setup_mod_entry_t *m = &app.mods.items[app.selected];
        snprintf(buf,sizeof buf,"%zu / %zu",app.selected+1,app.mods.count);
        text(164,176,2,NAVY,buf);
        button(PREV,392,164,76,"<");
        button(NEXT,480,164,76,">");
        snprintf(buf,sizeof buf,"%.31s",m->title && *m->title ? m->title : m->dir_name);
        text(48,236,2,NAVY,buf);
        snprintf(buf,sizeof buf,"%.62s",m->dir_name);
        text(48,270,1,BLUE,buf);
        if (m->enabled) snprintf(buf,sizeof buf,"Layer %d   Enabled #%zu",m->layer_hint,app.selected+1);
        else snprintf(buf,sizeof buf,"Layer %d   Disabled",m->layer_hint);
        text(48,310,2,m->enabled ? GREEN : BLUE,buf);
        button(TOGGLE,48,358,508,m->enabled ? "Disable mod" : "Enable mod");
        button(UP,48,420,248,"Move Up");
        button(DOWN,308,420,248,"Move Down");
    } else text(48,244,2,BLUE,app.discovery_failed ? "Cannot read Mods/" : "No mods found");
    text(620,176,2,NAVY,"Settings");
    setting(AI,218,"--smart-ai",app.options.gameplay.smart_ai);
    setting(VANILLA,284,"--vanilla-rules",app.options.gameplay.vanilla_rules);
    setting(CRT,350,"CRT shader",app.options.display.crt_shader);
    snprintf(buf,sizeof buf,"UI Scale  %u%%",app.options.display.ui_scale);
    button(SCALE,620,416,372,buf);
    text(32,518,2,app.error ? GOLD : WHITE,*app.message ? app.message :
         "Tab: select   Enter: activate   Esc: quit");
    button(GAME,28,566,204,"Launch Game");
    button(EDITOR,242,566,232,"Launch Editor");
    button(SETUP,484,566,216,"Setup Wizard");
    button(SAVE,710,566,228,"Save Settings");
    button(QUIT,948,566,80,"Quit");
    SDL_RenderPresent(app.renderer);
}

static bool sync_mods(void)
{
    if (app.discovery_failed || !aow_setup_apply_mods_to_options(&app.mods,&app.options)) {
        strcpy(app.saves,"Unavailable");
        strcpy(app.message,"Cannot apply mod selection.");
        app.error = true;
        return false;
    }
    if (!aow_setup_compute_mod_save_path(app.user,&app.options,app.saves,sizeof app.saves))
        strcpy(app.saves,"Unavailable - check enabled mods");
    return true;
}

static void move_mod(int delta)
{
    if (aow_setup_mod_move(&app.mods,app.selected,delta)) {
        if (delta < 0) --app.selected;
        else ++app.selected;
        sync_mods();
    }
}

static void toggle_mod(void)
{
    /* Move to the group boundary before changing membership. */
    aow_setup_mod_entry_t *m = &app.mods.items[app.selected];
    size_t boundary = 0;
    while (boundary < app.mods.count && app.mods.items[boundary].enabled) ++boundary;
    if (!m->enabled && boundary >= AOW_OPTIONS_MAX_MODS) {
        app.error = true;
        strcpy(app.message,"Enabled mod limit reached.");
        return;
    }
    size_t target = m->enabled ? boundary-1 : boundary;
    if (target != app.selected &&
        !aow_setup_mod_move(&app.mods,app.selected,(int)target-(int)app.selected)) return;
    app.selected = target;
    m = &app.mods.items[target];
    m->enabled = !m->enabled;
    m->enabled_order = target;
    sync_mods();
}

static bool save(void)
{
    if (!sync_mods()) return false;
    if (!aow_mkdir_p(app.user) || !aow_options_save(&app.options,app.path)) {
        app.error = true;
        strcpy(app.message,"Could not save options.toml.");
        return false;
    }
    strcpy(app.message,"Settings saved.");
    return true;
}

static bool command(bool editor)
{
    char *args[10];
    app.launch.editor = editor;
    size_t n = aow_setup_build_launch_argv(&app.launch,args,10);
    if (!n) { strcpy(app.message,"Cannot build launch command."); return false; }
    const char *view[10] = {0};
    for (size_t i=0; i<n; ++i) view[i] = args[i];
    bool ok = true;
    if (app.print) {
        char *line = aow_setup_format_command(view);
        ok = line && puts(line) >= 0;
        aow_free(line);
    } else if (app.smoke) {
        size_t k = 0;
        const char *expected[10] = {app.launch.game_bin};
        if (app.launch.data_dir && *app.launch.data_dir) {
            expected[++k] = "--data-dir";
            expected[++k] = app.launch.data_dir;
        }
        expected[++k] = "--user-dir";
        expected[++k] = app.user;
        if (editor) expected[++k] = "--editor";
        if (app.options.gameplay.vanilla_rules) expected[++k] = "--vanilla-rules";
        if (app.options.gameplay.smart_ai) expected[++k] = "--smart-ai";
        ok = n == k+1 && !args[n];
        for (size_t i=0; ok && i<n; ++i) ok = !strcmp(args[i],expected[i]);
    } else ok = !aow_setup_spawn_process(view,false,NULL,app.message,sizeof app.message);
    aow_setup_free_argv(args,n);
    return ok;
}

static void activate(int id)
{
    app.error = false;
    *app.message = 0;
    aow_options_t *o = &app.options;
    switch (id) {
    case GAME: case EDITOR:
        if (save()) app.quit = command(id == EDITOR);
        app.error = !app.quit;
        break;
    case SETUP: {
        const char *args[] = {app.setup,"--user-dir",app.user,NULL};
        app.quit = !aow_setup_spawn_process(args,false,NULL,app.message,sizeof app.message);
        app.error = !app.quit;
        break;
    }
    case SAVE: save(); break;
    case QUIT: app.quit = true; break;
    case AI: o->gameplay.smart_ai = !o->gameplay.smart_ai; break;
    case VANILLA: o->gameplay.vanilla_rules = !o->gameplay.vanilla_rules; break;
    case CRT:
        o->display.crt_shader = !o->display.crt_shader;
        strcpy(o->display.crt_mode,o->display.crt_shader ? "crt" : "none");
        break;
    case SCALE:
        if (o->display.ui_scale < 100 || o->display.ui_scale >= 150)
            o->display.ui_scale = 100;
        else
            o->display.ui_scale = o->display.ui_scale + 10 > 150 ? 150 : o->display.ui_scale + 10;
        break;
    case PREV: app.selected = app.selected ? app.selected-1 : app.mods.count-1; break;
    case NEXT: app.selected = (app.selected+1)%app.mods.count; break;
    case TOGGLE: toggle_mod(); break;
    case UP: move_mod(-1); break;
    case DOWN: move_mod(1); break;
    }
}

static void event(SDL_Event e)
{
    int count = app.mods.count ? COUNT : PREV;
    if (e.type == SDL_QUIT) app.quit = true;
    if (e.type == SDL_CONTROLLERDEVICEADDED && !app.pad)
        app.pad = SDL_GameControllerOpen(e.cdevice.which);
    if (e.type == SDL_CONTROLLERDEVICEREMOVED && app.pad &&
        SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(app.pad)) == e.cdevice.which) {
        SDL_GameControllerClose(app.pad);
        app.pad = NULL;
    }
    SDL_Keycode key = e.type == SDL_KEYDOWN ? e.key.keysym.sym : SDLK_UNKNOWN;
    if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        switch (e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: case SDL_CONTROLLER_BUTTON_DPAD_LEFT: key = SDLK_UP; break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: key = SDLK_DOWN; break;
        case SDL_CONTROLLER_BUTTON_A: key = SDLK_RETURN; break;
        case SDL_CONTROLLER_BUTTON_B: key = SDLK_ESCAPE; break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: activate(UP); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: activate(DOWN); break;
        case SDL_CONTROLLER_BUTTON_START: activate(GAME); break;
        }
    }
    if (key == SDLK_ESCAPE) app.quit = true;
    else if (key == SDLK_UP || key == SDLK_LEFT) app.focus = (app.focus+count-1)%count;
    else if (key == SDLK_DOWN || key == SDLK_RIGHT || key == SDLK_TAB) app.focus = (app.focus+1)%count;
    else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE) activate(app.focus);
    bool touch = e.type == SDL_FINGERDOWN || e.type == SDL_FINGERUP;
    if (!touch && e.type != SDL_MOUSEBUTTONDOWN && e.type != SDL_MOUSEBUTTONUP) return;
    if (!touch && (e.button.which == SDL_TOUCH_MOUSEID || e.button.button != SDL_BUTTON_LEFT)) return;
    int w,h;
    SDL_GetWindowSize(app.window,&w,&h);
    SDL_Point p = touch ? (SDL_Point){(int)(e.tfinger.x*w),(int)(e.tfinger.y*h)}
                        : (SDL_Point){e.button.x,e.button.y};
    int hit = -1;
    for (int i=0; i<count; ++i)
        if (SDL_PointInRect(&p,&app.buttons[i])) hit = i;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_FINGERDOWN) {
        app.pressed = hit;
        if (hit >= 0) app.focus = hit;
    } else {
        if (hit >= 0 && hit == app.pressed) activate(hit);
        app.pressed = -1;
    }
}

static bool smoke(void)
{
    if (!command(false)) return false;
    app.options.display.ui_scale = 100;
    for (int id=AI; id<=CRT; ++id) {
        activate(id);
        draw();
    }
    for (unsigned scale=110; scale<=150; scale+=10) {
        activate(SCALE);
        if (app.options.display.ui_scale != scale) return false;
        draw();
    }
    if (app.mods.count) {
        activate(TOGGLE);
        draw();
        for (size_t i=0; i<2 && i<app.mods.count; ++i) {
            app.selected = i;
            if (!app.mods.items[i].enabled) activate(TOGGLE);
        }
        if (app.mods.count>1) {
            app.selected = 0;
            const char *first = app.mods.items[0].dir_name;
            activate(DOWN);
            if (app.mods.items[1].dir_name != first) return false;
            draw();
            activate(UP);
            if (app.mods.items[0].dir_name != first) return false;
        }
    }
    if (!command(true)) return false;
    printf("aow-launcher: settings, 100-150%% scale, %zu mods, game/editor argv OK\n",app.mods.count);
    return true;
}

static int parse(int argc, char **argv, const char **user)
{
    const char *names[] = {"--user-dir","--data-dir","--game-bin","--setup-bin"};
    const char **values[] = {user,&app.launch.data_dir,&app.launch.game_bin,&app.setup};
    for (int i=1; i<argc; ++i) {
        const char *arg = argv[i];
        if (!strcmp(arg,"-h") || !strcmp(arg,"--help")) {
            puts("aow-launcher [--user-dir DIR] [--data-dir DIR] [--game-bin PATH] "
                 "[--setup-bin PATH] [--editor] [--print-command] [--headless-smoke]");
            return 0;
        }
        if (!strcmp(arg,"--editor")) { app.launch.editor = true; continue; }
        if (!strcmp(arg,"--print-command")) { app.print = true; continue; }
        if (!strcmp(arg,"--headless-smoke")) { app.smoke = true; continue; }
        size_t len = strcspn(arg,"="), j = 0;
        while (j<4 && (strlen(names[j]) != len || strncmp(arg,names[j],len))) ++j;
        const char *value = arg[len] ? arg+len+1 : ++i<argc ? argv[i] : NULL;
        if (j==4 || !value || !*value || (!arg[len] && !strncmp(value,"--",2))) {
            fprintf(stderr,"Unknown option or missing value: %s\n",arg);
            return 2;
        }
        *values[j] = value;
    }
    return -1;
}

int main(int argc, char **argv)
{
    const char *user = NULL;
    app.launch.game_bin = "aow-port";
    app.setup = "aow-setup-gui";
    app.pressed = -1;
    int rc = parse(argc,argv,&user);
    if (rc >= 0) return rc;
    rc = 1;
    app.user = aow_user_data_dir(user);
    if (!app.user) return 1;
    app.launch.user_dir = app.user;
    app.launch.options = &app.options;
    app.path = aow_options_path(app.user);
    char *receipt = aow_setup_receipt_path(app.user);
    bool loaded = aow_setup_receipt_load(receipt,&app.receipt);
    aow_free(receipt);
    if (!app.launch.data_dir) app.launch.data_dir = app.receipt.data_dir;
    aow_options_defaults(&app.options);
    if (!app.path) goto cleanup;
    aow_options_load(&app.options,app.path);
    if (app.print) {
        rc = command(app.launch.editor) ? 0 : 1;
        goto cleanup;
    }
    app.options.display.ui_scale = SDL_clamp(app.options.display.ui_scale/10,10u,15u)*10;
    app.verified = loaded && app.receipt.schema_version == 1 && app.receipt.total_files &&
        app.receipt.verified_files == app.receipt.total_files && app.receipt.data_dir &&
        aow_setup_inspect_path(app.launch.data_dir) == SETUP_PATH_DIR &&
        aow_setup_same_file(app.receipt.data_dir,app.launch.data_dir);
    char *mods = aow_mods_dir(app.user);
    app.discovery_failed = !mods || (!aow_setup_discover_mods(mods,&app.options,&app.mods) &&
                                     aow_setup_inspect_path(mods) != SETUP_PATH_MISSING);
    aow_free(mods);
    sync_mods();
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)) goto cleanup;
    app.window = SDL_CreateWindow("Age of Wonders | Launcher",SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,WIDTH,HEIGHT,app.smoke ? SDL_WINDOW_HIDDEN : 0);
    if (!app.window) goto cleanup;
    app.renderer = SDL_CreateRenderer(app.window,-1,0);
    if (!app.renderer) app.renderer = SDL_CreateRenderer(app.window,-1,SDL_RENDERER_SOFTWARE);
    if (!app.renderer) goto cleanup;
    draw();
    if (app.smoke) rc = smoke() ? 0 : 1;
    else {
        SDL_Event e;
        while (!app.quit && SDL_WaitEvent(&e)) {
            event(e);
            draw();
        }
        rc = app.quit ? 0 : 1;
    }
cleanup:
    if (rc) fprintf(stderr,"Launcher failed: %s\n",app.print ? "cannot format command" : SDL_GetError());
    if (app.pad) SDL_GameControllerClose(app.pad);
    if (app.renderer) SDL_DestroyRenderer(app.renderer);
    if (app.window) SDL_DestroyWindow(app.window);
    if (!app.print) SDL_Quit();
    aow_setup_mod_list_free(&app.mods);
    aow_setup_receipt_free(&app.receipt);
    aow_options_free(&app.options);
    aow_free(app.path);
    aow_free(app.user);
    return rc;
}

/* ============================================================================
 * CTapJ - Choose. Tap. Jump in.          a project by Yunus Emre Vurgun
 *
 * main.c - start-up and the event loop.
 *
 * The loop sleeps until something happens: an event, an animation, or a widget
 * that asked to be woken up (a blinking caret, a toast that has to disappear).
 * An idle CTapJ therefore uses no processor time at all.
 * ========================================================================== */
#define _GNU_SOURCE
#include "app.h"
#include "assets.h"
#include "cliopts.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

/* Logging out or Ctrl+C in the terminal ends CTapJ the normal way, so the session is kept. */
static volatile sig_atomic_t stop;
static void on_signal(int s) { (void)s; stop = 1; }

/* Animations run at up to 60 frames per second. */
static void pace(double frame_start) {
    double left = 1.0 / 60 - (now_seconds() - frame_start);
    if (left > 0) nanosleep(&(struct timespec){.tv_nsec = (long)(left * 1e9)}, NULL);
}

int main(int argc, char **argv) {
    if (!assets_init()) { fprintf(stderr, "ctapj: the built-in files are damaged. Build again with ./run.sh --clean\n"); return 1; }
    ui_load_fonts();
    bool handled;
    int code = run_cli(argc, argv, &handled);
    if (handled) return code;
    fonts_scan();

    Image icon = ui_logo_image(128);
    const char *err = NULL;
    if (!plat_open("CTapJ", 1360, 860, &icon, &err)) { fprintf(stderr, "ctapj: %s\n", err ? err : "cannot open a window"); return 1; }
    free(icon.px);
    app_init(argc > 1 ? argv[1] : NULL);

    const int signals[] = {SIGTERM, SIGINT, SIGHUP};
    for (int i = 0; i < COUNT(signals); i++) sigaction(signals[i], &(struct sigaction){.sa_handler = on_signal}, NULL);

    int settle = 2;                                    /* frames still to draw after the last event */
    while (!A.quit && !stop) {
        Event e;
        int wait = -1;
        if (settle > 0 || ui.animating) wait = 0;
        else if (ui.next_wake < 1e17) wait = (int)CLAMP((ui.next_wake - now_seconds()) * 1000 + 1, 0, 60000);
        bool got = plat_poll(&e, wait);
        double start = now_seconds();
        for (; got; got = plat_poll(&e, 0)) {
            if (e.type == EV_CLOSE) A.quit = true;
            ui_feed(&e);
            settle = 2;
            if (e.type == EV_UP || e.type == EV_DROP) break;     /* one press or release per frame, so none is lost */
        }
        frame_reset();
        int w, h;
        u32 *px = plat_framebuffer(&w, &h);
        if (!px || w < 2 || h < 2) { settle--; continue; }
        Canvas cv;
        float s = plat_scale();
        canvas_begin(&cv, px, w, h, s);
        ui_begin(&cv, (float)w / s, (float)h / s);
        app_frame();
        ui_end();
        plat_present();
        settle--;
        if (ui.animating) pace(start);
    }
    app_shutdown();
    plat_close();
    return 0;
}

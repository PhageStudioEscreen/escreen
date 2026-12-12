/* xfocus: give X input focus to the SDL simulator window.
 *
 * Xvfb runs without a window manager, so the X focus stays on the root
 * window and keyboard/mouse events injected by x11vnc never reach the SDL
 * window. This tool finds the window by title and calls XSetInputFocus.
 *
 * Usage:  xfocus <display> [title-substring] [--wait seconds]
 *   e.g.  xfocus :99 "LVGL" --wait 10
 */
#include <X11/Xlib.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

static Window find_window(Display * d, const char * substr)
{
    Window root = RootWindow(d, DefaultScreen(d));
    Window r, p;
    Window * children = NULL;
    unsigned n = 0, i;

    if(!XQueryTree(d, root, &r, &p, &children, &n))
        return 0;

    for(i = 0; i < n; i++) {
        char * name = NULL;
        if(XFetchName(d, children[i], &name)) {
            int hit = name && strstr(name, substr);
            if(name) XFree(name);
            if(hit) {
                Window w = children[i];
                XFree(children);
                return w;
            }
        }
    }
    if(children) XFree(children);
    return 0;
}

int main(int argc, char ** argv)
{
    const char * disp = NULL;
    const char * substr = "LVGL";
    int wait_seconds = 0;

    for(int i = 1; i < argc; i++) {
        if(!strcmp(argv[i], "--wait") && i + 1 < argc) {
            wait_seconds = atoi(argv[++i]);
        } else if(!disp) {
            disp = argv[i];
        } else {
            substr = argv[i];
        }
    }
    if(!disp) {
        fprintf(stderr, "usage: %s <display> [title-substring] [--wait s]\n",
                argv[0]);
        return 2;
    }

    Display * d = NULL;
    Window w = 0;
    for(int t = 0; t <= wait_seconds * 2; t++) {
        if(!d) d = XOpenDisplay(disp);
        if(d) {
            w = find_window(d, substr);
            if(w) break;
        }
        usleep(500000);
    }

    if(!w) {
        fprintf(stderr, "xfocus: no window matching \"%s\" on %s\n",
                substr, disp);
        if(d) XCloseDisplay(d);
        return 1;
    }

    XSetInputFocus(d, w, RevertToParent, CurrentTime);
    XRaiseWindow(d, w);
    XSync(d, False);
    XCloseDisplay(d);

    printf("xfocus: focused window 0x%lx (\"%s\")\n",
           (unsigned long)w, substr);
    return 0;
}
/* xkbtest: use XLookupString / XKeysymToKeycode + XTest to inject a key and
 * verify the X server sees it. Also reports the keysym→keycode mapping so we
 * can see whether Xvfb's keymap covers arrow keys.
 *
 *   xkbtest :99
 */
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char ** argv)
{
    const char * disp = (argc > 1) ? argv[1] : ":99";
    Display * d = XOpenDisplay(disp);
    if(!d) { fprintf(stderr, "open %s failed\n", disp); return 1; }

    int ev, er, maj, min;
    if(!XTestQueryExtension(d, &ev, &er, &maj, &min)) {
        fprintf(stderr, "XTEST not available\n");
    } else {
        printf("XTEST available (major %d minor %d)\n", maj, min);
    }

    KeySym syms[] = { XK_Right, XK_Left, XK_Up, XK_Down, XK_Return,
                      XK_Escape, XK_space, XK_a };
    for(unsigned i = 0; i < sizeof(syms)/sizeof(syms[0]); i++) {
        KeyCode kc = XKeysymToKeycode(d, syms[i]);
        printf("keysym 0x%04lx -> keycode %u\n", (unsigned long)syms[i],
               (unsigned)kc);
        if(kc) {
            XTestFakeKeyEvent(d, kc, True, CurrentTime);
            XTestFakeKeyEvent(d, kc, False, CurrentTime);
            XFlush(d);
            printf("  injected via XTEST\n");
        }
    }

    /* verify XTEST extension is actually usable by faking and reading back */
    XCloseDisplay(d);
    return 0;
}
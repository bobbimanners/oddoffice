#ifndef ODD_KEYS_H
#define ODD_KEYS_H
#ifdef CTRL
#undef CTRL
#endif
#define CTRL(c) ((c)&31)
#define ALT(c) (0x110100+(c))
enum {
    K_LEFT = 0x110000,
    K_RIGHT,
    K_UP,
    K_DOWN,
    K_HOME,
    K_END,
    K_PGUP,
    K_PGDN,
    K_DEL,
    K_F1,
    K_F2,
    K_F3,
    K_F4,
    K_F5,
    K_F6,
    K_F7,
    K_F8,
    K_F9,
    K_F10,
    K_F11,
    K_F12,
    K_DOC_HOME,
    K_DOC_END,
    K_SL,
    K_SR,
    K_SU,
    K_SD,
    K_WORDL,
    K_WORDR,
    K_RESIZE,
    K_EOF,
    K_ESC,
    K_MOUSE,
    K_PARAPREV,
    K_PARANEXT,
    K_BTAB
};
#endif

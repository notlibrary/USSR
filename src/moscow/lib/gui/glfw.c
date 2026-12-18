/* glfw.c - GLFW 3 for Moscow: a window system on the machine itself.
 *
 * The screen is the firmware's linear framebuffer (UEFI GOP or BIOS VBE),
 * or Bochs/QEMU standard VGA's DISPI framebuffer at 32 bits a pixel. The
 * latter starts 256 KiB into video memory so VGA text mode stays intact;
 * gui_video_stop returns the screen to the kernel console. The PS/2
 * controller is read here while the GUI is on: keys become GLFW key codes
 * and characters, the mouse (a wheel mouse when it answers as one) moves a
 * pointer.
 *
 * Each window has its own pixels, which gl.c draws into; glfwPollEvents
 * delivers input and puts the windows on the screen, bottom to top, the
 * decorated ones with a title bar: dragged by it, closed by its box. A
 * window goes to the top when clicked. */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <GLFW/glfw3.h>

/* the kernel's (arch/amd64/cffi.inc) */
extern long moscow_ticks(void);
extern void moscow_gui(long on);
/* the firmware framebuffer the console is on: 0 its address (0: VGA
 * text mode), 1 width, 2 height, 3 pixels a line */
extern long moscow_fb(long which);
extern uint64_t moscow_usb_mouse(long present);
extern unsigned long moscow_usb_key(void);

static unsigned char petersburg_glyph(char character, int row);

#define GLFW_TITLE 24
#define GLFW_KEYS 512

struct GLFWwindow
{
    int x, y;               /* the content's top left on the screen */
    int width, height;
    uint32_t *pixels;
    char title[96];
    int visible;
    int decorated;
    int should_close;
    int maximized;
    int saved_x, saved_y, saved_w, saved_h;
    void *user;
    GLFWmousebuttonfun mouse_button;
    GLFWcharfun character;
    GLFWkeyfun key;
    GLFWwindowfocusfun focus;
    GLFWscrollfun scroll;
    GLFWcursorposfun cursor_pos;
    GLFWwindowrefreshfun refresh;
    GLFWframebuffersizefun framebuffer_size;
    int cursor_mode;
    struct GLFWwindow *above;
    struct GLFWwindow *below;
};

static struct
{
    int on;
    uint32_t *lfb;
    int width, height;
    int first_row;          /* rows of video memory before the picture */
    int lfb_stride;
    int lfb_bgrx;
    int firmware_framebuffer;
    int usb_mouse;
    uint32_t *screen;       /* composed here, then copied */
    GLFWwindow *bottom;
    GLFWwindow *top;
    GLFWwindow *focused;
    GLFWwindow *current;
    GLFWwindow *cursor_window;
    int hint_visible;
    int hint_decorated;
    int cursor_x, cursor_y;
    int drawn_cursor_x, drawn_cursor_y;
    int cursor_drawn, cursor_dirty, drawn_cursor_resize;
    int buttons;
    GLFWwindow *pressed;    /* where the button went down */
    GLFWwindow *dragging;
    int drag_dx, drag_dy;
    unsigned char keys[GLFW_KEYS];
    long backspace_repeat_at;
    int e0;
    int shift, ctrl, alt;
    int russian_layout, layout_chord;
    unsigned char packet[4];
    int packet_n;
    int packet_size;
    int vmmouse;            /* QEMU's absolute pointer is on */
    int abs_x, abs_y;       /* its last position, 0..0xffff */
    int dirty;
    GLFWvidmode mode;
    int switching;          /* Alt+Tab's list is up: the one chosen, 1.. */
} glfw;

/* titles in a TrueType font (moscow.c, once the kernel has handed one
 * over): 1 when it drew, else the bitmap font, which has capitals only */
static int (*glfw_title_draw)(int x, int y, const char *text, int max_width,
                              uint32_t color);

/* the terminal (moscow.c) may take a window's keys: 1 when it did */
static int (*glfw_key_filter)(GLFWwindow *window, int key, int action, int mods,
                              unsigned codepoint);

static GLFWwindow *glfw_window_at(int x, int y, int *on_bar);

/* --- the hardware */

static uint32_t pci_read(int bus, int dev, int fn, int reg)
{
    port_out32(0xcf8, 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)dev << 11) |
                      ((uint32_t)fn << 8) | ((uint32_t)reg & 0xfc));
    return port_in32(0xcfc);
}

static void dispi(int index, int value)
{
    port_out16(0x1ce, (uint16_t)index);
    port_out16(0x1cf, (uint16_t)value);
}

static int dispi_get(int index)
{
    port_out16(0x1ce, (uint16_t)index);
    return port_in16(0x1cf);
}

/* The framebuffer of the display adapter whose VBE registers (DISPI)
 * answer, or 0: the first PCI display device (class 03h), its first
 * memory BAR - BAR0 on QEMU's standard VGA (1234:1111) and VirtualBox's
 * VBoxVGA (80ee:beef), BAR1 on VMSVGA (15ad:0405) and VBoxSVGA, whose
 * BAR0 is I/O ports. Below 4 GiB only: the kernel maps that much. */
static uintptr_t vga_lfb(void)
{
    int bus, dev;
    for (bus = 0; bus < 4; ++bus)
        for (dev = 0; dev < 32; ++dev)
        {
            uint32_t id = pci_read(bus, dev, 0, 0);
            int bar;
            if ((id & 0xffff) == 0xffff || (pci_read(bus, dev, 0, 8) >> 24) != 0x03)
                continue;
            for (bar = 0; bar < 6; ++bar)
            {
                uint32_t b = pci_read(bus, dev, 0, 0x10 + bar * 4);
                if (b & 1)
                    continue;                   /* I/O ports */
                if ((b & 6) == 4)
                {
                    /* 64 bits: the high half must be 0 */
                    if (bar < 5 && pci_read(bus, dev, 0, 0x14 + bar * 4) != 0)
                        return 0;
                }
                if ((b & ~(uint32_t)15) != 0)
                    return b & ~(uint32_t)15;
                if ((b & 6) == 4)
                    ++bar;
            }
        }
    return 0;
}

/* VGA text mode 3, 80x25, as the BIOS leaves it */
static const unsigned char vga_seq3[5] = { 0x03, 0x00, 0x03, 0x00, 0x02 };
static const unsigned char vga_crtc3[25] = {
    0x5f, 0x4f, 0x50, 0x82, 0x55, 0x81, 0xbf, 0x1f, 0x00, 0x4f, 0x0d, 0x0e,
    0x00, 0x00, 0x00, 0x50, 0x9c, 0x0e, 0x8f, 0x28, 0x1f, 0x96, 0xb9, 0xa3, 0xff
};
static const unsigned char vga_gc3[9] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0e, 0x00, 0xff };
static const unsigned char vga_ac3[21] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3a, 0x3b,
    0x3c, 0x3d, 0x3e, 0x3f, 0x0c, 0x00, 0x0f, 0x08, 0x00
};

static void vga_text_mode(void)
{
    int i;
    port_out8(0x3c2, 0x67);
    for (i = 0; i < 5; ++i)
    {
        port_out8(0x3c4, (uint8_t)i);
        port_out8(0x3c5, vga_seq3[i]);
    }
    port_out8(0x3d4, 0x11);
    port_out8(0x3d5, port_in8(0x3d5) & 0x7f);
    for (i = 0; i < 25; ++i)
    {
        port_out8(0x3d4, (uint8_t)i);
        port_out8(0x3d5, vga_crtc3[i]);
    }
    for (i = 0; i < 9; ++i)
    {
        port_out8(0x3ce, (uint8_t)i);
        port_out8(0x3cf, vga_gc3[i]);
    }
    (void)port_in8(0x3da);
    for (i = 0; i < 21; ++i)
    {
        port_out8(0x3c0, (uint8_t)i);
        port_out8(0x3c0, vga_ac3[i]);
    }
    port_out8(0x3c0, 0x20);
}

/* --- the PS/2 controller */

static int ps2_wait_write(void)
{
    int spin;
    for (spin = 0; spin < 100000; ++spin)
        if ((port_in8(0x64) & 2) == 0)
            return 1;
    return 0;
}

static int ps2_read(void)
{
    int spin;
    for (spin = 0; spin < 200000; ++spin)
        if (port_in8(0x64) & 1)
            return port_in8(0x60);
    return -1;
}

/* whatever the controller holds - the release of the Enter that started
 * the GUI, say - away, so the next byte read is an answer */
static void ps2_flush(void)
{
    int spin;
    for (spin = 0; spin < 64 && (port_in8(0x64) & 1); ++spin)
        (void)port_in8(0x60);
}

/* a byte to the mouse; its answer */
static int ps2_mouse(int byte)
{
    if (!ps2_wait_write())
        return -1;
    port_out8(0x64, 0xd4);
    if (!ps2_wait_write())
        return -1;
    port_out8(0x60, (uint8_t)byte);
    return ps2_read();
}

static void ps2_mouse_start(void)
{
    int config;
    int id;

    ps2_wait_write();
    port_out8(0x64, 0xa8);              /* the second port on */
    ps2_wait_write();
    ps2_flush();
    port_out8(0x64, 0x20);
    config = ps2_read();
    if (config >= 0)
    {
        /* the mouse's clock on and no interrupt from it (polled); the
         * keyboard's clock on and scan codes translated to set 1, should
         * a key have come in place of the answer */
        config = (config & ~0x32) | 0x40;
        ps2_wait_write();
        port_out8(0x64, 0x60);
        ps2_wait_write();
        port_out8(0x60, (uint8_t)config);
    }
    ps2_mouse(0xf6);
    /* 200, 100, 80: a wheel mouse answers to it as device 3 */
    ps2_mouse(0xf3); ps2_mouse(200);
    ps2_mouse(0xf3); ps2_mouse(100);
    ps2_mouse(0xf3); ps2_mouse(80);
    ps2_mouse(0xf2);
    id = ps2_read();
    glfw.packet_size = id == 3 ? 4 : 3;
    ps2_mouse(0xf3); ps2_mouse(100);
    ps2_mouse(0xf4);
    glfw.packet_n = 0;
}

/* --- QEMU's vmmouse: the pointer where the host's is
 *
 * A PS/2 mouse only says how far it moved, so a pointer that leaves
 * QEMU's window and comes back elsewhere lands where it did not go. The
 * vmmouse (VMware's backdoor port, which QEMU's PC has on its i8042)
 * says where it is instead; QEMU then lets the host pointer go in and
 * out of the window freely. Each of its packets also sends a PS/2 one
 * (a one-pixel move) to wake a driver; those buttons are not believed
 * then, but moves are (QEMU's monitor still moves the PS/2 mouse). */

#define VMPORT_MAGIC 0x564d5868u
#define VMPORT_PORT 0x5658
#define VMMOUSE_GETVERSION 10
#define VMMOUSE_DATA 39
#define VMMOUSE_STATUS 40
#define VMMOUSE_COMMAND 41
#define VMMOUSE_READ_ID 0x45414552u
#define VMMOUSE_DISABLE 0x000000f5u
#define VMMOUSE_REQUEST_RELATIVE 0x4c455252u
#define VMMOUSE_REQUEST_ABSOLUTE 0x53424152u
#define VMMOUSE_VERSION_ID 0x3442554au
#define VMMOUSE_RELATIVE_PACKET 0x00010000u

/* a backdoor call: command, argument; eax ebx ecx edx back */
static void vmport(uint32_t command, uint32_t arg, uint32_t out[4])
{
    uint32_t a = VMPORT_MAGIC, b = arg, c = command, d = VMPORT_PORT;
    __asm__ volatile("inl %%dx, %%eax" : "+a"(a), "+b"(b), "+c"(c), "+d"(d) : : "memory");
    out[0] = a;
    out[1] = b;
    out[2] = c;
    out[3] = d;
}

static void vmmouse_start(void)
{
    uint32_t r[4];
    glfw.vmmouse = 0;
    vmport(VMMOUSE_GETVERSION, 0, r);
    if (r[1] != VMPORT_MAGIC || r[0] == 0xffffffffu)
        return;
    vmport(VMMOUSE_COMMAND, VMMOUSE_READ_ID, r);
    vmport(VMMOUSE_STATUS, 0, r);
    if ((r[0] & 0xffff) == 0)
        return;
    vmport(VMMOUSE_DATA, 1, r);
    if (r[0] != VMMOUSE_VERSION_ID)
        return;
    vmport(VMMOUSE_COMMAND, VMMOUSE_REQUEST_ABSOLUTE, r);
    glfw.abs_x = glfw.abs_y = 0;    /* where QEMU starts it */
    glfw.vmmouse = 1;
}

static void vmmouse_stop(void)
{
    uint32_t r[4];
    if (!glfw.vmmouse)
        return;
    vmport(VMMOUSE_COMMAND, VMMOUSE_REQUEST_RELATIVE, r);
    vmport(VMMOUSE_COMMAND, VMMOUSE_DISABLE, r);
    glfw.vmmouse = 0;
}

/* --- starting and stopping */

/* the picture: width x height at 32 bits; Bochs VBE or firmware framebuffer */
long gui_video_start(long width, long height)
{
    uintptr_t lfb;
    long fb_width, fb_height, fb_stride, fb_format;
    int id, firmware_framebuffer;

    if (glfw.on)
        return 0;
    firmware_framebuffer = moscow_fb(0) != 0;
    if (firmware_framebuffer)
    {
        lfb = (uintptr_t)moscow_fb(0);
        fb_width = moscow_fb(1);
        fb_height = moscow_fb(2);
        fb_stride = moscow_fb(3);
        fb_format = moscow_fb(4);
        if (lfb == 0 || fb_width < 1 || fb_width > 8192 ||
            fb_height < 1 || fb_height > 8192 ||
            fb_stride < fb_width || fb_stride > 8192 ||
            (fb_format != 0 && fb_format != 1))
            return -1;
        width = fb_width;
        height = fb_height;
    }
    else
    {
        id = dispi_get(0);
        lfb = vga_lfb();
        if (id < 0xb0c0 || id > 0xb0cf || lfb == 0 ||
            width < 1 || width > 8192 || height < 1 || height > 8192)
            return -1;
        fb_stride = width;
        fb_format = 1;
    }
    glfw.screen = malloc((size_t)width * height * 4);
    if (glfw.screen == NULL)
        return -1;
    glfw.width = (int)width;
    glfw.height = (int)height;
    glfw.firmware_framebuffer = firmware_framebuffer;
    glfw.lfb_stride = (int)fb_stride;
    glfw.lfb_bgrx = (fb_format == 1);
    glfw.first_row = firmware_framebuffer ? 0
                          : (int)((256 * 1024 + width * 4 - 1) / (width * 4));
    if (!firmware_framebuffer)
    {
        dispi(4, 0);
        dispi(1, (int)width);
        dispi(2, (int)height);
        dispi(3, 32);
        dispi(4, 0x01 | 0x40 | 0x80);   /* on, linear, memory kept */
        dispi(6, (int)width);
        dispi(7, (int)height + glfw.first_row);
        dispi(8, 0);
        dispi(9, glfw.first_row);
    }
    glfw.lfb = (uint32_t *)(lfb + (uintptr_t)glfw.first_row * fb_stride * 4);
    glfw.mode.width = (int)width;
    glfw.mode.height = (int)height;
    glfw.mode.redBits = glfw.mode.greenBits = glfw.mode.blueBits = 8;
    glfw.mode.refreshRate = 60;
    glfw.cursor_x = (int)width / 2;
    glfw.cursor_y = (int)height / 2;
    memset(glfw.keys, 0, sizeof glfw.keys);
    glfw.ctrl = glfw.alt = glfw.shift = glfw.e0 = 0;
    glfw.layout_chord = 0;
    glfw.on = 1;
    glfw.dirty = 1;
    moscow_gui(1);
    glfw.usb_mouse = moscow_usb_mouse(1) != 0;
    if (!glfw.usb_mouse)
    {
        ps2_mouse_start();
        vmmouse_start();
    }
    return 0;
}

/* text mode again */
long gui_video_stop(void)
{
    if (!glfw.on)
        return 0;
    if (!glfw.usb_mouse)
    {
        vmmouse_stop();
        ps2_mouse(0xf5);
    }
    if (!glfw.firmware_framebuffer)
    {
        dispi(4, 0);
        vga_text_mode();
    }
    free(glfw.screen);
    glfw.screen = NULL;
    glfw.on = 0;
    moscow_gui(0);
    return 0;
}

/* --- composing the screen */

static void glfw_fill(int x, int y, int w, int h, uint32_t color)
{
    int r, c;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > glfw.width) w = glfw.width - x;
    if (y + h > glfw.height) h = glfw.height - y;
    for (r = 0; r < h; ++r)
    {
        uint32_t *row = glfw.screen + (size_t)(y + r) * glfw.width + x;
        for (c = 0; c < w; ++c)
            row[c] = color;
    }
}

static void glfw_text(int x, int y, const char *text, int max_width, uint32_t color)
{
    int i;
    for (i = 0; text[i] != '\0' && (i + 1) * 7 <= max_width; ++i)
    {
        int row;
        for (row = 0; row < 7; ++row)
        {
            unsigned char bits = petersburg_glyph(text[i], row);
            int col;
            for (col = 0; col < 5; ++col)
                if (bits & (1u << (4 - col)))
                    glfw_fill(x + i * 7 + col, y + row, 1, 1, color);
        }
    }
}

static void glfw_blit(const GLFWwindow *w)
{
    int x0 = w->x, y0 = w->y, x1 = w->x + w->width, y1 = w->y + w->height;
    int r;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > glfw.width) x1 = glfw.width;
    if (y1 > glfw.height) y1 = glfw.height;
    if (x0 >= x1)
        return;
    for (r = y0; r < y1; ++r)
        memcpy(glfw.screen + (size_t)r * glfw.width + x0,
               w->pixels + (size_t)(r - w->y) * w->width + (x0 - w->x),
               (size_t)(x1 - x0) * 4);
}

static void glfw_frame(const GLFWwindow *w)
{
    int focused = w == glfw.focused;
    int tx = w->x - 1, ty = w->y - GLFW_TITLE, tw = w->width + 2;
    uint32_t bar = focused ? 0x2a4f86 : 0x3a3f4a;
    /* the border, the bar, the title and the close box */
    glfw_fill(tx - 1, ty - 1, tw + 2, w->height + GLFW_TITLE + 3, 0x101218);
    glfw_fill(tx, ty, tw, GLFW_TITLE, bar);
    if (glfw_title_draw == NULL ||
        !glfw_title_draw(tx + 10, ty + 4, w->title, tw - 50, 0xf0f2f6))
        glfw_text(tx + 10, ty + 9, w->title, tw - 50, 0xf0f2f6);
    glfw_fill(tx + tw - 22, ty + 4, 16, 16, focused ? 0xb03a2e : 0x5a5f6a);
    {
        int k;
        for (k = 3; k < 13; ++k)
        {
            glfw_fill(tx + tw - 22 + k, ty + 4 + k, 1, 1, 0xffffff);
            glfw_fill(tx + tw - 22 + 15 - k, ty + 4 + k, 1, 1, 0xffffff);
        }
    }
}

/* the pointer: an arrow, black edged */
static const char *glfw_arrow[19] = {
    "X", "XX", "X.X", "X..X", "X...X", "X....X", "X.....X", "X......X",
    "X.......X", "X........X", "X.........X", "X..........X", "X......XXXXX",
    "X...X..X", "X..XX..X", "X.X  X..X", "XX   X..X", "     X..X", "      XX"
};

static const char *glfw_resize_arrow[19] = {
    "    X         X", "   XX         XX", "  X.X         X.X",
    " X..XXXXXXXXXXX..X", "X.................X", " X..XXXXXXXXXXX..X",
    "  X.X         X.X", "   XX         XX", "    X         X",
    "", "", "", "", "", "", "", "", "", ""
};

static uint32_t glfw_screen_pixel(uint32_t color)
{
    if (glfw.lfb_bgrx)
        return color;
    return (color << 16 & 0x00ff0000) | (color & 0x0000ff00) |
           (color >> 16 & 0x000000ff);
}

/* The composed screen stays cursor-free. Restore only the old arrow's
 * pixels for pointer-only frames, so motion never copies the whole GOP. */
static void glfw_pointer(void)
{
    int r, c;
    const char **shape;
    int resize = glfw.cursor_window != NULL &&
                 glfw.cursor_window->cursor_mode == GLFW_CURSOR_HRESIZE;
    if (glfw.cursor_drawn)
    {
        shape = glfw.drawn_cursor_resize ? glfw_resize_arrow : glfw_arrow;
        for (r = 0; r < 19 && glfw.drawn_cursor_y + r < glfw.height; ++r)
            for (c = 0; shape[r][c] && glfw.drawn_cursor_x + c < glfw.width; ++c)
            {
                int x = glfw.drawn_cursor_x + c, y = glfw.drawn_cursor_y + r;
                if (x >= 0 && y >= 0 && shape[r][c] != ' ')
                    glfw.lfb[(size_t)y * glfw.lfb_stride + x] =
                        glfw_screen_pixel(glfw.screen[(size_t)y * glfw.width + x]);
            }
    }
    glfw.cursor_drawn = 0;
    glfw.cursor_dirty = 0;
    if (glfw.cursor_window != NULL &&
        glfw.cursor_window->cursor_mode == GLFW_CURSOR_HIDDEN)
        return;
    glfw.drawn_cursor_x = glfw.cursor_x - (resize ? 9 : 0);
    glfw.drawn_cursor_y = glfw.cursor_y - (resize ? 4 : 0);
    glfw.drawn_cursor_resize = resize;
    glfw.cursor_drawn = 1;
    shape = resize ? glfw_resize_arrow : glfw_arrow;
    for (r = 0; r < 19; ++r)
        for (c = 0; shape[r][c] != '\0'; ++c)
        {
            int x = glfw.drawn_cursor_x + c, y = glfw.drawn_cursor_y + r;
            char k = shape[r][c];
            if (k == ' ' || x < 0 || y < 0 || x >= glfw.width || y >= glfw.height)
                continue;
            glfw.lfb[(size_t)y * glfw.lfb_stride + x] = k == 'X' ? 0x000000 : 0xffffff;
        }
}

/* --- Alt+Tab: the windows top to bottom, the desktop last; held Alt and
 * Tab go down the list (Shift+Tab up), letting Alt go brings the one
 * chosen to the top with the keys, Esc keeps things as they were. The
 * top is the window used last, so one Alt+Tab goes back to the one
 * before. */

#define GLFW_SWITCH_MAX 32
#define GLFW_SWITCH_ROW 26

static int glfw_is_desktop(const GLFWwindow *w);
static void glfw_raise(GLFWwindow *w);

/* the windows Alt+Tab goes through: the focused one first (the desktop
 * when it was clicked), the rest top to bottom, the desktop last; how
 * many */
static int glfw_switch_list(GLFWwindow **list)
{
    GLFWwindow *w, *desktop = NULL;
    int n = 0;
    if (glfw.focused != NULL && glfw.focused->visible)
        list[n++] = glfw.focused;
    for (w = glfw.top; w != NULL && n < GLFW_SWITCH_MAX - 1; w = w->below)
    {
        if (!w->visible || w == glfw.focused)
            continue;
        if (glfw_is_desktop(w))
        {
            if (desktop == NULL)
                desktop = w;
            continue;
        }
        list[n++] = w;
    }
    if (desktop != NULL)
        list[n++] = desktop;
    return n;
}

/* Tab with Alt down: the next (back: the one before) */
static void glfw_switch_step(int back)
{
    GLFWwindow *list[GLFW_SWITCH_MAX];
    int n = glfw_switch_list(list);
    if (n < 2)
        return;
    if (glfw.switching == 0)
        glfw.switching = back ? n - 1 : 1;
    else
        glfw.switching = (glfw.switching + (back ? n - 1 : 1)) % n;
    glfw.dirty = 1;
}

/* Alt let go: the window chosen to the top */
static void glfw_switch_end(int choose)
{
    GLFWwindow *list[GLFW_SWITCH_MAX];
    int n = glfw_switch_list(list);
    int chosen = glfw.switching;
    glfw.switching = 0;
    glfw.dirty = 1;
    if (choose && chosen < n)
        glfw_raise(list[chosen]);
}

static void glfw_switcher_draw(void)
{
    GLFWwindow *list[GLFW_SWITCH_MAX];
    int n, i, w, h, x, y;
    if (glfw.switching == 0)
        return;
    n = glfw_switch_list(list);
    if (glfw.switching >= n)
        glfw.switching = n > 1 ? 1 : 0;
    if (glfw.switching == 0)
        return;
    w = 420;
    h = n * GLFW_SWITCH_ROW + 16;
    x = (glfw.width - w) / 2;
    y = (glfw.height - h) / 2;
    glfw_fill(x - 2, y - 2, w + 4, h + 4, 0x101218);
    glfw_fill(x, y, w, h, 0x262a33);
    for (i = 0; i < n; ++i)
    {
        int ry = y + 8 + i * GLFW_SWITCH_ROW;
        const char *title = list[i]->title[0] != '\0' ? list[i]->title : "(untitled)";
        uint32_t color = i == glfw.switching ? 0xffffff : 0xb8bcc6;
        if (i == glfw.switching)
            glfw_fill(x + 6, ry, w - 12, GLFW_SWITCH_ROW - 2, 0x2a4f86);
        if (glfw_title_draw == NULL ||
            !glfw_title_draw(x + 16, ry + 4, title, w - 32, color))
            glfw_text(x + 16, ry + 9, title, w - 32, color);
    }
}

/* everything onto the screen */
static void glfw_present(void)
{
    GLFWwindow *w;
    int covered = 0;
    int r;

    if (!glfw.on)
        return;
    if (!glfw.dirty)
    {
        if (glfw.cursor_dirty)
            glfw_pointer();
        return;
    }
    for (w = glfw.bottom; w != NULL; w = w->above)
        if (w->visible && !w->decorated && w->x <= 0 && w->y <= 0 &&
            w->width >= glfw.width && w->height >= glfw.height)
            covered = 1;
    if (!covered)
        glfw_fill(0, 0, glfw.width, glfw.height, 0x1d3b4a);
    for (w = glfw.bottom; w != NULL; w = w->above)
    {
        if (!w->visible)
            continue;
        if (w->decorated)
            glfw_frame(w);
        glfw_blit(w);
    }
    glfw_switcher_draw();
    for (r = 0; r < glfw.height; ++r)
    {
        uint32_t *dst = glfw.lfb + (size_t)r * glfw.lfb_stride;
        const uint32_t *src = glfw.screen + (size_t)r * glfw.width;
        int c;
        if (glfw.lfb_bgrx)
            memcpy(dst, src, (size_t)glfw.width * 4);
        else
            for (c = 0; c < glfw.width; ++c)
                dst[c] = glfw_screen_pixel(src[c]);
    }
    glfw.dirty = 0;
    glfw.cursor_drawn = 0;
    glfw_pointer();
}

/* --- windows */

static void glfw_unlink(GLFWwindow *w)
{
    if (w->below != NULL)
        w->below->above = w->above;
    else
        glfw.bottom = w->above;
    if (w->above != NULL)
        w->above->below = w->below;
    else
        glfw.top = w->below;
    w->above = w->below = NULL;
}

static void glfw_push_top(GLFWwindow *w)
{
    w->below = glfw.top;
    w->above = NULL;
    if (glfw.top != NULL)
        glfw.top->above = w;
    else
        glfw.bottom = w;
    glfw.top = w;
}

static void glfw_focus(GLFWwindow *w)
{
    GLFWwindow *old = glfw.focused;
    if (old == w)
        return;
    glfw.focused = w;
    glfw.backspace_repeat_at = 0;
    glfw.dirty = 1;
    if (old != NULL && old->focus != NULL)
        old->focus(old, 0);
    if (w != NULL && w->focus != NULL)
        w->focus(w, 1);
}

/* a desktop: no frame, the whole screen */
static int glfw_is_desktop(const GLFWwindow *w)
{
    return !w->decorated && w->x <= 0 && w->y <= 0 &&
           w->width >= glfw.width && w->height >= glfw.height;
}

/* to the top and the focus; a desktop takes the focus but stays below
 * the windows over it, which a click on it would otherwise bury */
static void glfw_raise(GLFWwindow *w)
{
    if (glfw.top != w && !glfw_is_desktop(w))
    {
        glfw_unlink(w);
        glfw_push_top(w);
    }
    glfw_focus(w);
    glfw.dirty = 1;
}

static void glfw_cursor_event(void)
{
    int on_bar;
    GLFWwindow *w = glfw_window_at(glfw.cursor_x, glfw.cursor_y, &on_bar);
    if (on_bar)
        w = NULL;
    if (w != glfw.cursor_window)
    {
        if (glfw.cursor_window != NULL && glfw.cursor_window->cursor_pos != NULL)
            glfw.cursor_window->cursor_pos(glfw.cursor_window, -1.0, -1.0);
        glfw.cursor_window = w;
    }
    if (w != NULL && w->cursor_pos != NULL)
        w->cursor_pos(w, (double)(glfw.cursor_x - w->x),
                      (double)(glfw.cursor_y - w->y));
}

/* the top visible window still there, for the focus */
static GLFWwindow *glfw_topmost(void)
{
    GLFWwindow *w;
    for (w = glfw.top; w != NULL; w = w->below)
        if (w->visible)
            return w;
    return NULL;
}

static int glfw_resize(GLFWwindow *w, int width, int height)
{
    uint32_t *pixels;
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    if (width > glfw.width) width = glfw.width;
    if (height > glfw.height) height = glfw.height;
    if (w->pixels != NULL && width == w->width && height == w->height)
        return 1;
    pixels = calloc((size_t)width * height, 4);
    if (pixels == NULL)
        return 0;
    free(w->pixels);
    w->pixels = pixels;
    w->width = width;
    w->height = height;
    if (glfw.current == w)
        gl_bind(w, w->pixels, w->width, w->height);
    glfw.dirty = 1;
    if (w->framebuffer_size != NULL)
        w->framebuffer_size(w, width, height);
    return 1;
}

int glfwInit(void)
{
    glfw.hint_visible = 1;
    glfw.hint_decorated = 1;
    return glfw.on;
}

void glfwTerminate(void) {}

void glfwWindowHint(int hint, int value)
{
    if (hint == GLFW_VISIBLE)
        glfw.hint_visible = value;
    else if (hint == GLFW_DECORATED)
        glfw.hint_decorated = value;
}

GLFWwindow *glfwCreateWindow(int width, int height, const char *title,
                             GLFWmonitor *monitor, GLFWwindow *share)
{
    GLFWwindow *w;
    size_t n;
    (void)monitor;
    (void)share;
    if (!glfw.on)
        return NULL;
    w = calloc(1, sizeof(*w));
    if (w == NULL)
        return NULL;
    if (!glfw_resize(w, width, height))
    {
        free(w);
        return NULL;
    }
    n = strlen(title);
    if (n >= sizeof(w->title))
        n = sizeof(w->title) - 1;
    memcpy(w->title, title, n);
    w->decorated = glfw.hint_decorated;
    w->visible = glfw.hint_visible;
    w->cursor_mode = GLFW_CURSOR_NORMAL;
    /* in the middle of the screen, a step down and right of a window
     * already there */
    w->x = (glfw.width - w->width) / 2;
    w->y = (glfw.height - w->height + GLFW_TITLE) / 2;
    {
        GLFWwindow *o;
        int moved = 1;
        while (moved)
        {
            moved = 0;
            for (o = glfw.bottom; o != NULL; o = o->above)
                if (o->visible && o->x == w->x && o->y == w->y)
                {
                    w->x += 32;
                    w->y += 28;
                    moved = 1;
                }
        }
    }
    if (w->x + w->width > glfw.width)
        w->x = glfw.width - w->width;
    if (w->y + w->height > glfw.height)
        w->y = glfw.height - w->height;
    if (w->x < 0) w->x = 0;
    if (w->y < GLFW_TITLE) w->y = w->decorated ? GLFW_TITLE : 0;
    glfw_push_top(w);
    if (w->visible)
        glfw_focus(w);
    glfw.hint_visible = 1;
    glfw.hint_decorated = 1;
    glfw.dirty = 1;
    return w;
}

void glfwDestroyWindow(GLFWwindow *w)
{
    if (w == NULL)
        return;
    glfw_unlink(w);
    gl_forget(w);
    if (glfw.current == w)
        glfw.current = NULL;
    if (glfw.pressed == w)
        glfw.pressed = NULL;
    if (glfw.cursor_window == w)
    {
        if (w->cursor_pos != NULL)
            w->cursor_pos(w, -1.0, -1.0);
        glfw.cursor_window = NULL;
    }
    if (glfw.dragging == w)
        glfw.dragging = NULL;
    if (glfw.focused == w)
    {
        glfw.focused = NULL;
        glfw_focus(glfw_topmost());
    }
    free(w->pixels);
    free(w);
    glfw.dirty = 1;
}

int glfwWindowShouldClose(GLFWwindow *w) { return w->should_close; }
void glfwSetWindowShouldClose(GLFWwindow *w, int value) { w->should_close = value; }

void glfwShowWindow(GLFWwindow *w)
{
    if (!w->visible)
    {
        w->visible = 1;
        glfw_raise(w);
        if (w->refresh != NULL)
            w->refresh(w);
    }
}

void glfwMakeContextCurrent(GLFWwindow *w)
{
    glfw.current = w;
    if (w != NULL)
        gl_bind(w, w->pixels, w->width, w->height);
}

GLFWwindow *glfwGetCurrentContext(void) { return glfw.current; }
void glfwFocusWindow(GLFWwindow *w)
{
    if (w != NULL && w->visible)
        glfw_raise(w);
}
void glfwSwapBuffers(GLFWwindow *w) { if (w->visible) glfw.dirty = 1; }
void glfwSwapInterval(int interval) { (void)interval; }

void glfwGetFramebufferSize(GLFWwindow *w, int *width, int *height)
{
    *width = w->width;
    *height = w->height;
}

void glfwGetWindowSize(GLFWwindow *w, int *width, int *height)
{
    *width = w->width;
    *height = w->height;
}

void glfwSetWindowSize(GLFWwindow *w, int width, int height)
{
    glfw_resize(w, width, height);
}

void glfwSetWindowPos(GLFWwindow *w, int x, int y)
{
    w->x = x;
    w->y = y;
    glfw.dirty = 1;
}

void glfwSetWindowAttrib(GLFWwindow *w, int attrib, int value)
{
    if (attrib == GLFW_DECORATED)
        w->decorated = value;
    glfw.dirty = 1;
}

int glfwGetWindowAttrib(GLFWwindow *w, int attrib)
{
    if (attrib == GLFW_VISIBLE)
        return w->visible;
    if (attrib == GLFW_DECORATED)
        return w->decorated;
    if (attrib == GLFW_FOCUSED)
        return w == glfw.focused;
    return 0;
}

int glfwGetInputMode(GLFWwindow *w, int mode)
{
    return mode == GLFW_CURSOR ? w->cursor_mode : 0;
}

void glfwSetInputMode(GLFWwindow *w, int mode, int value)
{
    if (mode == GLFW_CURSOR &&
        (value == GLFW_CURSOR_NORMAL || value == GLFW_CURSOR_HIDDEN ||
         value == GLFW_CURSOR_HRESIZE))
    {
        w->cursor_mode = value;
        glfw.cursor_dirty = 1;
    }
}

void glfwMaximizeWindow(GLFWwindow *w)
{
    if (!w->maximized)
    {
        w->saved_x = w->x;
        w->saved_y = w->y;
        w->saved_w = w->width;
        w->saved_h = w->height;
    }
    w->maximized = 1;
    w->x = 0;
    w->y = w->decorated ? GLFW_TITLE : 0;
    glfw_resize(w, glfw.width, glfw.height - w->y);
}

void glfwRestoreWindow(GLFWwindow *w)
{
    if (!w->maximized)
        return;
    w->maximized = 0;
    w->x = w->saved_x;
    w->y = w->saved_y;
    glfw_resize(w, w->saved_w, w->saved_h);
}

void glfwGetCursorPos(GLFWwindow *w, double *x, double *y)
{
    *x = glfw.cursor_x - w->x;
    *y = glfw.cursor_y - w->y;
}

int glfwGetKey(GLFWwindow *w, int key)
{
    return w == glfw.focused && key >= 0 && key < GLFW_KEYS && glfw.keys[key];
}

int glfwGetMouseButton(GLFWwindow *w, int button)
{
    (void)w;
    return (glfw.buttons >> button) & 1;
}

void glfwSetWindowUserPointer(GLFWwindow *w, void *p) { w->user = p; }
void *glfwGetWindowUserPointer(GLFWwindow *w) { return w->user; }

GLFWmousebuttonfun glfwSetMouseButtonCallback(GLFWwindow *w, GLFWmousebuttonfun f)
{
    GLFWmousebuttonfun old = w->mouse_button;
    w->mouse_button = f;
    return old;
}

GLFWcharfun glfwSetCharCallback(GLFWwindow *w, GLFWcharfun f)
{
    GLFWcharfun old = w->character;
    w->character = f;
    return old;
}

GLFWkeyfun glfwSetKeyCallback(GLFWwindow *w, GLFWkeyfun f)
{
    GLFWkeyfun old = w->key;
    w->key = f;
    return old;
}

GLFWwindowfocusfun glfwSetWindowFocusCallback(GLFWwindow *w, GLFWwindowfocusfun f)
{
    GLFWwindowfocusfun old = w->focus;
    w->focus = f;
    return old;
}

GLFWscrollfun glfwSetScrollCallback(GLFWwindow *w, GLFWscrollfun f)
{
    GLFWscrollfun old = w->scroll;
    w->scroll = f;
    return old;
}

GLFWcursorposfun glfwSetCursorPosCallback(GLFWwindow *w, GLFWcursorposfun f)
{
    GLFWcursorposfun old = w->cursor_pos;
    w->cursor_pos = f;
    return old;
}

GLFWwindowrefreshfun glfwSetWindowRefreshCallback(GLFWwindow *w, GLFWwindowrefreshfun f)
{
    GLFWwindowrefreshfun old = w->refresh;
    w->refresh = f;
    return old;
}

GLFWframebuffersizefun glfwSetFramebufferSizeCallback(GLFWwindow *w,
                                                       GLFWframebuffersizefun f)
{
    GLFWframebuffersizefun old = w->framebuffer_size;
    w->framebuffer_size = f;
    return old;
}

static int glfw_monitor_token;
GLFWmonitor *glfwGetPrimaryMonitor(void)
{
    return glfw.on ? (GLFWmonitor *)&glfw_monitor_token : NULL;
}

const GLFWvidmode *glfwGetVideoMode(GLFWmonitor *monitor)
{
    (void)monitor;
    return &glfw.mode;
}

void glfwGetMonitorPos(GLFWmonitor *monitor, int *x, int *y)
{
    (void)monitor;
    *x = 0;
    *y = 0;
}

double glfwGetTime(void) { return (double)moscow_ticks() / 100.0; }

/* --- input */

/* set 1 scan codes: GLFW keys, then the extended (0xe0) ones */
static const short glfw_scan[0x59] = {
    0, GLFW_KEY_ESCAPE, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=',
    GLFW_KEY_BACKSPACE, GLFW_KEY_TAB,
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '[', ']', GLFW_KEY_ENTER,
    GLFW_KEY_LEFT_CONTROL,
    'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ';', '\'', '`', GLFW_KEY_LEFT_SHIFT, '\\',
    'Z', 'X', 'C', 'V', 'B', 'N', 'M', ',', '.', '/', GLFW_KEY_RIGHT_SHIFT,
    332 /* KP * */, GLFW_KEY_LEFT_ALT, ' ', GLFW_KEY_CAPS_LOCK,
    290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 282 /* num lock */, 281 /* scroll lock */,
    327, 328, 329, 333, 324, 325, 326, 334, 321, 322, 323, 320, 330, /* keypad */
    0, 0, 0, 300, 301
};

static int glfw_extended(int code)
{
    switch (code)
    {
    case 0x1c: return GLFW_KEY_KP_ENTER;
    case 0x1d: return GLFW_KEY_RIGHT_CONTROL;
    case 0x38: return GLFW_KEY_RIGHT_ALT;
    case 0x35: return 331;      /* KP / */
    case 0x47: return GLFW_KEY_HOME;
    case 0x48: return GLFW_KEY_UP;
    case 0x49: return GLFW_KEY_PAGE_UP;
    case 0x4b: return GLFW_KEY_LEFT;
    case 0x4d: return GLFW_KEY_RIGHT;
    case 0x4f: return GLFW_KEY_END;
    case 0x50: return GLFW_KEY_DOWN;
    case 0x51: return GLFW_KEY_PAGE_DOWN;
    case 0x52: return GLFW_KEY_INSERT;
    case 0x53: return GLFW_KEY_DELETE;
    case 0x5b: return 343;     /* left Super */
    case 0x5c: return 347;     /* right Super */
    case 0x5d: return 348;     /* Menu */
    default: return 0;
    }
}

/* JCUKEN on the same physical scan codes for USB and PS/2. */
static unsigned glfw_russian_char(int key)
{
    static const char keys[] = "QWERTYUIOP[]ASDFGHJKL;'ZXCVBNM,.`";
    static const uint16_t letters[] = {
        0x0439, 0x0446, 0x0443, 0x043a, 0x0435, 0x043d, 0x0433, 0x0448, 0x0449, 0x0437, 0x0445,
        0x044a, 0x0444, 0x044b, 0x0432, 0x0430, 0x043f, 0x0440, 0x043e, 0x043b, 0x0434, 0x0436,
        0x044d, 0x044f, 0x0447, 0x0441, 0x043c, 0x0438, 0x0442, 0x044c, 0x0431, 0x044e, 0x0451
    };
    static const uint16_t shifted_digits[] = {
        ')', '!', '"', 0x2116, ';', '%', ':', '?', '*', '('
    };
    const char *p;
    unsigned letter;
    if (key >= '0' && key <= '9' && glfw.shift)
        return shifted_digits[key - '0'];
    if (key == '/')
        return glfw.shift ? ',' : '.';
    if (key == '\\')
        return glfw.shift ? '/' : '\\';
    if (key >= 128 || (p = strchr(keys, key)) == NULL)
        return 0;
    letter = letters[p - keys];
    return !glfw.shift ? letter : letter == 0x0451 ? 0x0401 : letter - 0x20;
}

/* the character a key types, 0 for none */
static unsigned glfw_char(int key)
{
    static const char plain[] = "`1234567890-=[]\\;',./";
    static const char shifted[] = "~!@#$%^&*()_+{}|:\"<>?";
    const char *p;
    if (glfw.ctrl || glfw.alt)
        return 0;
    if (glfw.russian_layout)
    {
        unsigned russian = glfw_russian_char(key);
        if (russian != 0)
            return russian;
    }
    if (key >= 'A' && key <= 'Z')
        return glfw.shift ? (unsigned)key : (unsigned)(key + 32);
    if (key == ' ')
        return ' ';
    if (key >= 320 && key <= 329)
        return (unsigned)('0' + key - 320);
    if (key == 330) return '.';
    if (key == 331) return '/';
    if (key == 332) return '*';
    if (key == 333) return '-';
    if (key == 334) return '+';
    if (key < 128 && (p = strchr(plain, key)) != NULL)
        return glfw.shift ? (unsigned char)shifted[p - plain] : (unsigned)key;
    return 0;
}

static int glfw_mods(void)
{
    return (glfw.shift ? GLFW_MOD_SHIFT : 0) | (glfw.ctrl ? GLFW_MOD_CONTROL : 0) |
           (glfw.alt ? GLFW_MOD_ALT : 0);
}

static void glfw_key_event(int key, int down)
{
    GLFWwindow *w = glfw.focused;
    int action;
    unsigned ch;
    int both = glfw.alt && glfw.shift;
    int layout_modifier = key == GLFW_KEY_LEFT_ALT || key == GLFW_KEY_RIGHT_ALT ||
                          key == GLFW_KEY_LEFT_SHIFT || key == GLFW_KEY_RIGHT_SHIFT;

    if (key <= 0 || key >= GLFW_KEYS)
        return;
    action = !down ? GLFW_RELEASE : glfw.keys[key] ? GLFW_REPEAT : GLFW_PRESS;
    glfw.keys[key] = (unsigned char)down;
    if (key == GLFW_KEY_BACKSPACE)
    {
        /* Apply the same repeat timing to a USB hold and PS/2 typematic. */
        if (action == GLFW_REPEAT)
            return;
        glfw.backspace_repeat_at = down ? moscow_ticks() + 45 : 0;
    }
    if (key == GLFW_KEY_LEFT_SHIFT || key == GLFW_KEY_RIGHT_SHIFT)
        glfw.shift = glfw.keys[GLFW_KEY_LEFT_SHIFT] || glfw.keys[GLFW_KEY_RIGHT_SHIFT];
    if (key == GLFW_KEY_LEFT_CONTROL || key == GLFW_KEY_RIGHT_CONTROL)
        glfw.ctrl = glfw.keys[GLFW_KEY_LEFT_CONTROL] || glfw.keys[GLFW_KEY_RIGHT_CONTROL];
    if (key == GLFW_KEY_LEFT_ALT || key == GLFW_KEY_RIGHT_ALT)
    {
        glfw.alt = glfw.keys[GLFW_KEY_LEFT_ALT] || glfw.keys[GLFW_KEY_RIGHT_ALT];
        if (!glfw.alt && glfw.switching)
        {
            glfw_switch_end(1);
            return;
        }
    }
    /* Complete Alt+Shift on release so Alt+Shift+Tab still switches windows. */
    if (down && !layout_modifier)
        glfw.layout_chord = 0;
    else if (action == GLFW_PRESS && layout_modifier && !both &&
             glfw.alt && glfw.shift && !glfw.ctrl && !glfw.switching)
        glfw.layout_chord = 1;
    else if (!down && glfw.layout_chord && (!glfw.alt || !glfw.shift))
    {
        glfw.layout_chord = 0;
        glfw.russian_layout = !glfw.russian_layout;
    }
    /* Alt+Tab is the window system's: no program sees it */
    if (key == GLFW_KEY_TAB && glfw.alt)
    {
        if (down)
            glfw_switch_step(glfw.shift);
        return;
    }
    if (glfw.switching && key == GLFW_KEY_ESCAPE)
    {
        if (down)
            glfw_switch_end(0);
        return;
    }
    w = glfw.focused;
    if (w == NULL)
        return;
    ch = down ? glfw_char(key) : 0;
    if (glfw_key_filter != NULL && glfw_key_filter(w, key, action, glfw_mods(), ch))
        return;
    if (w->key != NULL)
        w->key(w, key, 0, action, glfw_mods());
    if (ch != 0 && w->character != NULL && glfw.focused == w)
        w->character(w, ch);
}

static void glfw_scancode(int code)
{
    int key;
    if (code == 0xe0)
    {
        glfw.e0 = 1;
        return;
    }
    if (glfw.e0)
    {
        glfw.e0 = 0;
        key = glfw_extended(code & 0x7f);
    }
    else
        key = (code & 0x7f) < 0x59 ? glfw_scan[code & 0x7f] : 0;
    glfw_key_event(key, (code & 0x80) == 0);
}

/* the visible window at a point of the screen, and whether on its bar */
static GLFWwindow *glfw_window_at(int x, int y, int *on_bar)
{
    GLFWwindow *w;
    for (w = glfw.top; w != NULL; w = w->below)
    {
        int top = w->decorated ? w->y - GLFW_TITLE : w->y;
        if (!w->visible || x < w->x - 1 || x > w->x + w->width ||
            y < top || y >= w->y + w->height)
            continue;
        *on_bar = y < w->y;
        return w;
    }
    *on_bar = 0;
    return NULL;
}

static int (*glfw_pointer_filter)(GLFWwindow *, int, int, int, int);

static void glfw_button(int button, int down)
{
    int bit = 1 << button;
    int on_bar;
    GLFWwindow *w;

    if (((glfw.buttons & bit) != 0) == down)
        return;
    glfw.buttons = down ? glfw.buttons | bit : glfw.buttons & ~bit;
    if (!down)
    {
        if (button == 0)
            glfw.dragging = NULL;
        w = glfw.pressed;
        if (w != NULL &&
            !(glfw_pointer_filter && glfw_pointer_filter(w, button, GLFW_RELEASE,
                                                        glfw.cursor_x - w->x, glfw.cursor_y - w->y)) &&
            w->mouse_button != NULL)
            w->mouse_button(w, button, GLFW_RELEASE, glfw_mods());
        if (glfw.buttons == 0)
            glfw.pressed = NULL;
        return;
    }
    w = glfw_window_at(glfw.cursor_x, glfw.cursor_y, &on_bar);
    if (w == NULL)
        return;
    glfw_raise(w);
    if (on_bar)
    {
        if (button == 0 && glfw.cursor_x >= w->x + w->width - 22)
            w->should_close = 1;
        else if (button == 0)
        {
            glfw.dragging = w;
            glfw.drag_dx = glfw.cursor_x - w->x;
            glfw.drag_dy = glfw.cursor_y - w->y;
        }
        return;
    }
    glfw.pressed = w;
    if (!(glfw_pointer_filter && glfw_pointer_filter(w, button, GLFW_PRESS,
                                                    glfw.cursor_x - w->x, glfw.cursor_y - w->y)) &&
        w->mouse_button != NULL)
        w->mouse_button(w, button, GLFW_PRESS, glfw_mods());
}

/* the pointer to x, y (kept on the screen), a dragged window with it */
static void glfw_move_to(int x, int y)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= glfw.width) x = glfw.width - 1;
    if (y >= glfw.height) y = glfw.height - 1;
    if (x == glfw.cursor_x && y == glfw.cursor_y)
        return;
    glfw.cursor_x = x;
    glfw.cursor_y = y;
    glfw.cursor_dirty = 1;
    if (glfw.dragging != NULL)
    {
        glfw.dirty = 1;
        glfw.dragging->x = glfw.cursor_x - glfw.drag_dx;
        glfw.dragging->y = glfw.cursor_y - glfw.drag_dy;
        if (glfw.dragging->y < GLFW_TITLE)
            glfw.dragging->y = GLFW_TITLE;
    }
    if ((glfw.buttons & 1) && glfw.pressed && glfw_pointer_filter)
    {
        GLFWwindow *w = glfw.pressed;
        glfw_pointer_filter(w, -1, 0, x - w->x, y - w->y);
    }
    glfw_cursor_event();
}

/* the wheel: z < 0 up, to the window under the pointer */
static void glfw_wheel(int z)
{
    int on_bar;
    GLFWwindow *w;
    if (z == 0)
        return;
    w = glfw_window_at(glfw.cursor_x, glfw.cursor_y, &on_bar);
    if (w != NULL && !on_bar && w->scroll != NULL)
        w->scroll(w, 0.0, z < 0 ? 1.0 : -1.0);
}

static void glfw_mouse_packet(void)
{
    int b0 = glfw.packet[0];
    int dx = glfw.packet[1] - ((b0 << 4) & 0x100);
    int dy = glfw.packet[2] - ((b0 << 3) & 0x100);

    if ((b0 & 0xc0) == 0)
        glfw_move_to(glfw.cursor_x + dx, glfw.cursor_y - dy);
    /* with the vmmouse on its buttons are the ones that count */
    if (glfw.vmmouse)
        return;
    glfw_button(0, b0 & 1);
    glfw_button(1, (b0 >> 1) & 1);
    glfw_button(2, (b0 >> 2) & 1);
    if (glfw.packet_size == 4)
    {
        int z = glfw.packet[3] & 15;
        glfw_wheel(z >= 8 ? z - 16 : z);
    }
}

/* what the vmmouse has queued */
static void vmmouse_input(void)
{
    uint32_t r[4];
    int queued, packets;

    if (!glfw.vmmouse)
        return;
    vmport(VMMOUSE_STATUS, 0, r);
    if ((r[0] & 0xffff0000u) == 0xffff0000u)
    {
        /* it gave up (a bad read): again from the start */
        vmmouse_start();
        return;
    }
    queued = (int)(r[0] & 0xffff);
    for (packets = 0; queued >= 4 && packets < 64; ++packets, queued -= 4)
    {
        uint32_t flags;
        int x, y;
        vmport(VMMOUSE_DATA, 4, r);
        flags = r[0];
        if (flags & VMMOUSE_RELATIVE_PACKET)
            glfw_move_to(glfw.cursor_x + (int32_t)r[1], glfw.cursor_y + (int32_t)r[2]);
        else
        {
            x = (int)(r[1] & 0xffff);
            y = (int)(r[2] & 0xffff);
            /* a packet for the buttons alone repeats the last place:
             * a PS/2 move since (QEMU's monitor) stays */
            if (x != glfw.abs_x || y != glfw.abs_y)
                glfw_move_to((int)((long)x * glfw.width / 0x10000),
                             (int)((long)y * glfw.height / 0x10000));
            glfw.abs_x = x;
            glfw.abs_y = y;
        }
        glfw_button(0, (flags & 0x20) != 0);
        glfw_button(1, (flags & 0x10) != 0);
        glfw_button(2, (flags & 0x08) != 0);
        glfw_wheel((int)(int8_t)(r[3] & 0xff));
    }
}

static void usb_mouse_input(void)
{
    for (int count = 0; count < 64; ++count)
    {
        uint64_t report = moscow_usb_mouse(0);
        if (!report)
            break;
        int dx = (int8_t)(report >> 8), dy = (int8_t)(report >> 16);
        glfw_move_to(glfw.cursor_x + dx, glfw.cursor_y + dy);
        glfw_button(0, (report & 1) != 0);
        glfw_button(1, (report & 2) != 0);
        glfw_button(2, (report & 4) != 0);
        int wheel = -(int8_t)(report >> 24);
        int direction = wheel < 0 ? -1 : 1;
        for (; wheel != 0; wheel -= direction)
            glfw_wheel(direction);
    }
}

/* everything the controllers have */
static void glfw_input(void)
{
    int spin;
    for (spin = 0; spin < 512; ++spin)
    {
        uint8_t status = port_in8(0x64);
        uint8_t byte;
        if (status == 0xff || (status & 1) == 0)
            break;
        byte = port_in8(0x60);
        if (status & 0x20)
        {
            if (glfw.usb_mouse)
                continue;
            if (glfw.packet_n == 0 && (byte & 8) == 0)
                continue;       /* not the first byte of a packet */
            glfw.packet[glfw.packet_n++] = byte;
            if (glfw.packet_n == glfw.packet_size)
            {
                glfw.packet_n = 0;
                glfw_mouse_packet();
            }
        }
        else
            glfw_scancode(byte);
    }
    for (spin = 0; spin < 64; ++spin)
    {
        unsigned long scan = moscow_usb_key();
        if (!scan)
            break;
        unsigned code = scan & 0x7f;
        int key = scan & 0x100 ? glfw_extended(code) :
                  code < sizeof glfw_scan / sizeof glfw_scan[0] ? glfw_scan[code] : 0;
        glfw_key_event(key, (scan & 0x80) == 0);
    }
    long now = moscow_ticks();
    GLFWwindow *window = glfw.focused;
    if (glfw.backspace_repeat_at != 0 && glfw.keys[GLFW_KEY_BACKSPACE] &&
        now >= glfw.backspace_repeat_at && window != NULL)
    {
        int mods = glfw_mods();
        glfw.backspace_repeat_at = now + 5;
        if ((glfw_key_filter == NULL ||
             !glfw_key_filter(window, GLFW_KEY_BACKSPACE, GLFW_REPEAT, mods, 0)) &&
            window->key != NULL)
            window->key(window, GLFW_KEY_BACKSPACE, 0, GLFW_REPEAT, mods);
    }
    if (glfw.usb_mouse)
        usb_mouse_input();
    else
        vmmouse_input();
}

void glfwPollEvents(void)
{
    if (!glfw.on)
        return;
    glfw_input();
    glfw_present();
}

void glfwWaitEventsTimeout(double timeout)
{
    (void)timeout;
    glfwPollEvents();
}

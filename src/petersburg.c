#include "petersburg.h"
#include "eventq.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef USSR_WITH_GLFW
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif
#include <GLFW/glfw3.h>

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>

#include "ttf.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 4096
#define STBI_ASSERT(x) ((void)0)
#include "stb_image.h"

#define PETERSBURG_MAX_SHAPES 200000

typedef enum
{
    PETERSBURG_WINDOW,
    PETERSBURG_LABEL,
    PETERSBURG_BUTTON,
    PETERSBURG_TEXTBOX,
    PETERSBURG_CHECKBOX,
    PETERSBURG_LIST,
    PETERSBURG_COMBOBOX,
    PETERSBURG_IMAGE,
    PETERSBURG_CANVAS,
    PETERSBURG_TOOLBAR,
    PETERSBURG_MENU  /* a toolbar entry that drops down a list of items */
} petersburg_type_t;

typedef enum
{
    PETERSBURG_SHAPE_LINE,
    PETERSBURG_SHAPE_CIRCLE,
    PETERSBURG_SHAPE_ARC,
    PETERSBURG_SHAPE_RECT,
    PETERSBURG_SHAPE_FILL,
    PETERSBURG_SHAPE_TEXT,
    PETERSBURG_SHAPE_IMAGE,
    PETERSBURG_SHAPE_FONT_TEXT /* v[2] pixels per em, v[3] font handle */
} petersburg_shape_kind_t;

/* One retained canvas primitive, in canvas-local framebuffer pixels. */
typedef struct
{
    petersburg_shape_kind_t kind;
    double v[6];
    unsigned long color;
    char *text;
    GLuint texture;
    double width; /* lines, circles, arcs: pixels wide (0 or 1: thin) */
} petersburg_shape_t;

typedef struct petersburg_bitmap
{
    GLuint texture;
    struct petersburg_bitmap *next;
} petersburg_bitmap_t;

typedef struct petersburg_widget
{
    long id;
    long parent_id;
    petersburg_type_t type;
    char *text;
    char *click_callback;
    char *change_callback;
    char *key_callback;
    char *keyup_callback;
    char *focus_callback;
    char *close_callback;
    char *wheel_callback;
    char *menu_callback;
    char *middle_callback;
    char *double_callback;
    char *char_callback;
    char *motion_callback;
    char *hint;
    int motion_x;      /* the last cursor position over a canvas */
    int motion_y;
    int motion_dirty;  /* a move not sent yet (sent once per pump) */
    int motion_inside;
    int hide_cursor;   /* hide the system cursor over this canvas */
    int resize_cursor; /* request the horizontal resize cursor */
    int applied_cursor; /* cursor mode currently set on a native window */
    char *menu_items;      /* a menu's items, "|" between, "-" a line */
    char *select_callback; /* a menu's "select": menu, item index */
    unsigned char *icon; /* a button's picture, RGBA, drawn before its text */
    int icon_width;
    int icon_height;
    int x;
    int y;
    int width;
    int height;
    int preferred_height;
    int multiline;
    int masked;
    size_t text_caret;
    size_t text_anchor;
    double text_offset;
    int laid_out;
    int expand;
    int grid_row;
    int grid_column;
    int in_grid;
    int scroll;
    int checked;
    int selected;
    unsigned char *pixels;
    GLFWwindow *native_window;
    int image_width;
    int image_height;
    unsigned char *marks;
    size_t mark_count;
    petersburg_shape_t *shapes;
    petersburg_bitmap_t *bitmaps;
    size_t bitmap_pixels;
    size_t shape_count;
    size_t shape_capacity;
    size_t keep_count;  /* canvaskeep: shapes up to here stay on canvasback */
    double pen_width;   /* canvaspen: the width of the lines drawn next */
    unsigned long background;
    int canvas_batch;
    int edge_to_edge; /* a fullscreen window: no margin around widgets */
    int visible;
    int movable;
    int toolbar_row;
    int toolbar_order;
    int toolbar_dragging;
    int toolbar_drag_x;
    int toolbar_drag_y;
    int toolbar_drag_offset_x;
    int toolbar_drag_offset_y;
    int toolbar_row_y;
    struct petersburg_widget *next;
} petersburg_widget_t;

/* A queued callback: the widget handle plus up to three integer values. */
typedef struct
{
    long widget_id;
    size_t value_count;
    long values[3];
    char callback[128];
} petersburg_event_t;

static petersburg_widget_t *petersburg_widgets;
static long petersburg_next_id = 1;
static int petersburg_initialized;
static int petersburg_run_requested;
/* Windows are drawn again only when something may have changed (a
   Petersburg call that changes widgets or shapes, input, a resize or an
   expose), at most PETERSBURG_FPS times a second. Drawing every pump made
   each scheduler slice wait for the display's vertical sync. */
static int petersburg_dirty = 1;
static double petersburg_last_render = -1.0;
/* A modal window (setmodal): while it is open the other windows get no
   input, and a click on them brings it to the front. */
static long petersburg_modal_id;
#define PETERSBURG_FRAME (1.0 / 120.0)
static int petersburg_last_error;
static petersburg_event_t petersburg_events[64];
static size_t petersburg_event_head;
static size_t petersburg_event_count;
static petersburg_widget_t *petersburg_focus;
static long petersburg_dragging_textbox;
static long petersburg_dragging_toolbar;
static long petersburg_hovered_button;
static long petersburg_hovered_window;
static int petersburg_cursor_x;
static int petersburg_cursor_y;
#ifndef MOSCOW_GUI_SHIM_H
static GLFWcursor *petersburg_hresize_cursor;
#endif

static petersburg_widget_t *petersburg_find(long id);

static char *petersburg_strdup(const char *value)
{
    size_t size;
    char *copy;

    if (value == NULL)
        value = "";
    size = strlen(value) + 1;
    copy = malloc(size);
    if (copy != NULL)
        memcpy(copy, value, size);
    return copy;
}

static petersburg_widget_t *petersburg_find(long id)
{
    petersburg_widget_t *widget;

    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
        if (widget->id == id)
            return widget;
    return NULL;
}

static int petersburg_expect_integer(
    const ussr_value_t *value,
    size_t index,
    long *out
)
{
    if (value == NULL)
        return 0;
    if (value[index].type != USSR_INTEGER ||
        value[index].data.integer < LONG_MIN ||
        value[index].data.integer > LONG_MAX)
        return 0;
    *out = (long)value[index].data.integer;
    return 1;
}
static int petersburg_expect_string(
    const ussr_value_t *value,
    size_t index,
    const char **out
)
{
    if (value == NULL || value[index].type != USSR_STRING)
        return 0;
    *out = value[index].data.string;
    return *out != NULL;
}

static int petersburg_expect_number(
    const ussr_value_t *value,
    size_t index,
    double *out
)
{
    if (value == NULL)
        return 0;
    if (value[index].type == USSR_INTEGER)
        *out = (double)value[index].data.integer;
    else if (value[index].type == USSR_REAL)
        *out = value[index].data.real;
    else
        return 0;
    return isfinite(*out);
}

static int petersburg_arity(
    const char *name,
    size_t actual,
    size_t expected
)
{
    if (actual == expected)
        return 1;
    fprintf(stderr, "USSR: %s expects %lu argument(s), got %lu\n",
            name, (unsigned long)expected, (unsigned long)actual);
    return 0;
}

static int petersburg_initialize(void)
{
    if (petersburg_initialized)
        return 1;
    if (!glfwInit())
    {
        fprintf(stderr, "USSR: Petersburg could not initialize GLFW\n");
        return 0;
    }
#ifdef _WIN32
    /* waits to the millisecond, not the 15.6 ms default tick */
    timeBeginPeriod(1);
#endif
    petersburg_initialized = 1;
    return 1;
}

static petersburg_widget_t *petersburg_add(
    petersburg_type_t type,
    long parent_id,
    const char *text
)
{
    petersburg_widget_t *widget;

    widget = calloc(1, sizeof(*widget));
    if (widget == NULL)
    {
        fprintf(stderr, "USSR: Petersburg could not allocate a widget\n");
        return NULL;
    }
    widget->text = petersburg_strdup(text);
    if (widget->text == NULL)
    {
        free(widget);
        return NULL;
    }
    if (type == PETERSBURG_TEXTBOX)
        widget->text_caret = widget->text_anchor = strlen(widget->text);
    widget->id = petersburg_next_id++;
    widget->parent_id = parent_id;
    widget->type = type;
    widget->grid_row = -1;
    widget->grid_column = -1;
    widget->visible = 1;
    widget->movable = 1;
    widget->preferred_height = type == PETERSBURG_LABEL ? 28 :
                               type == PETERSBURG_TEXTBOX ? 34 :
                               type == PETERSBURG_LIST ? 112 :
                               type == PETERSBURG_IMAGE ? 120 :
                               type == PETERSBURG_CANVAS ? 240 : 36;
    widget->height = widget->preferred_height;
    if (petersburg_widgets == NULL)
        petersburg_widgets = widget;
    else
    {
        petersburg_widget_t *last = petersburg_widgets;
        while (last->next != NULL)
            last = last->next;
        last->next = widget;
    }
    return widget;
}

static void petersburg_queue(
    const petersburg_widget_t *widget,
    const char *callback,
    size_t value_count,
    long first,
    long second,
    long third
)
{
    petersburg_event_t *event;

    petersburg_dirty = 1;
    if (widget == NULL || callback == NULL || callback[0] == '\0' ||
        petersburg_last_error)
        return;
    if (petersburg_event_count == sizeof(petersburg_events) /
                                 sizeof(petersburg_events[0]))
    {
        fprintf(stderr, "USSR: Petersburg event queue is full\n");
        petersburg_last_error = 1;
        return;
    }
    event = &petersburg_events[
        (petersburg_event_head + petersburg_event_count) %
        (sizeof(petersburg_events) / sizeof(petersburg_events[0]))
    ];
    event->widget_id = widget->id;
    event->value_count = value_count;
    event->values[0] = first;
    event->values[1] = second;
    event->values[2] = third;
    snprintf(event->callback, sizeof(event->callback), "%s", callback);
    ++petersburg_event_count;
}

static void petersburg_queue_event(
    petersburg_widget_t *widget,
    int changed
)
{
    if (widget == NULL)
        return;
    petersburg_queue(widget,
                     changed ? widget->change_callback
                             : widget->click_callback,
                     0, 0, 0, 0);
}

static void petersburg_queue_pointer(
    petersburg_widget_t *widget,
    int x,
    int y
)
{
    if (widget == NULL)
        return;
    petersburg_queue(widget, widget->click_callback, 2, x, y, 0);
}

/* A second left press on the same canvas within this many seconds and
 * pixels of the first is a double click. */
#define PETERSBURG_DOUBLE_SECONDS 0.45
#define PETERSBURG_DOUBLE_PIXELS 5
static long petersburg_last_press_id;
static double petersburg_last_press_time = -10.0;
static int petersburg_last_press_x;
static int petersburg_last_press_y;

/* Left press on a canvas: "pointer" always, then "double" when it is the
 * second press of a double click (a third press starts over). */
static void petersburg_canvas_press(
    petersburg_widget_t *widget,
    int x,
    int y,
    double now
)
{
    petersburg_queue_pointer(widget, x, y);
    if (petersburg_last_press_id == widget->id &&
        now - petersburg_last_press_time <= PETERSBURG_DOUBLE_SECONDS &&
        abs(x - petersburg_last_press_x) <= PETERSBURG_DOUBLE_PIXELS &&
        abs(y - petersburg_last_press_y) <= PETERSBURG_DOUBLE_PIXELS)
    {
        petersburg_queue(widget, widget->double_callback, 2, x, y, 0);
        petersburg_last_press_time = -10.0;
        return;
    }
    petersburg_last_press_id = widget->id;
    petersburg_last_press_time = now;
    petersburg_last_press_x = x;
    petersburg_last_press_y = y;
}

static void petersburg_queue_key(
    petersburg_widget_t *window,
    int key
)
{
    if (window == NULL)
        return;
    petersburg_queue(window, window->key_callback, 1, key, 0, 0);
}

static petersburg_widget_t *petersburg_open_menu(const petersburg_widget_t *window);
static void petersburg_render_menu(const petersburg_widget_t *menu);

static void petersburg_rect(float x, float y, float width, float height)
{
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + width, y);
    glVertex2f(x + width, y + height);
    glVertex2f(x, y + height);
    glEnd();
}

static unsigned char petersburg_glyph(char character, int row)
{
    static const unsigned char glyphs[36][7] = {
        {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},
        {14,17,1,2,4,8,31}, {30,1,1,14,1,1,30},
        {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},
        {14,17,17,14,17,17,14}, {14,17,17,15,1,1,14},
        {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
        {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
        {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17},
        {14,4,4,4,4,4,14}, {7,2,2,2,18,18,12},
        {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17},
        {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
        {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
        {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
        {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},
        {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31}
    };
    unsigned char pattern[7] = {0,0,0,0,0,0,0};
    unsigned int index;

    if (character >= 'a' && character <= 'z')
        character = (char)(character - 'a' + 'A');
    if (character >= '0' && character <= '9')
        index = (unsigned int)(character - '0');
    else if (character >= 'A' && character <= 'Z')
        index = (unsigned int)(character - 'A' + 10);
    else
    {
        switch (character)
        {
        case '.': pattern[6] = 4; break;
        case ',': pattern[5] = 4; pattern[6] = 8; break;
        case ':': pattern[2] = 4; pattern[5] = 4; break;
        case ';': pattern[2] = 4; pattern[5] = 4; pattern[6] = 8; break;
        case '!': pattern[0] = 4; pattern[1] = 4; pattern[2] = 4;
                  pattern[3] = 4; pattern[5] = 4; break;
        case '?': pattern[0] = 14; pattern[1] = 17; pattern[2] = 1;
                  pattern[3] = 2; pattern[4] = 4; pattern[6] = 4; break;
        case '-': pattern[3] = 14; break;
        case '_': pattern[6] = 31; break;
        case '*': pattern[0] = 17; pattern[1] = 10; pattern[2] = 31;
                  pattern[3] = 10; pattern[4] = 17; break;
        case '+': pattern[2] = 4; pattern[3] = 14; pattern[4] = 4; break;
        case '@': pattern[0] = 14; pattern[1] = 17; pattern[2] = 23;
                  pattern[3] = 21; pattern[4] = 23; pattern[5] = 16;
                  pattern[6] = 14; break;
        case '/': pattern[0] = 1; pattern[1] = 2; pattern[2] = 2;
                  pattern[3] = 4; pattern[4] = 8; pattern[5] = 8;
                  pattern[6] = 16; break;
        case '\\': pattern[0] = 16; pattern[1] = 8; pattern[2] = 8;
                   pattern[3] = 4; pattern[4] = 2; pattern[5] = 2;
                   pattern[6] = 1; break;
        case '|': pattern[0] = 4; pattern[1] = 4; pattern[2] = 4;
                  pattern[3] = 4; pattern[4] = 4; pattern[5] = 4;
                  pattern[6] = 4; break;
        case '[': pattern[0] = 14; pattern[1] = 8; pattern[2] = 8;
                  pattern[3] = 8; pattern[4] = 8; pattern[5] = 8;
                  pattern[6] = 14; break;
        case ']': pattern[0] = 14; pattern[1] = 2; pattern[2] = 2;
                  pattern[3] = 2; pattern[4] = 2; pattern[5] = 2;
                  pattern[6] = 14; break;
        case '(': pattern[0] = 2; pattern[1] = 4; pattern[2] = 8;
                  pattern[3] = 8; pattern[4] = 8; pattern[5] = 4;
                  pattern[6] = 2; break;
        case ')': pattern[0] = 8; pattern[1] = 4; pattern[2] = 2;
                  pattern[3] = 2; pattern[4] = 2; pattern[5] = 4;
                  pattern[6] = 8; break;
        case '=': pattern[2] = 14; pattern[4] = 14; break;
        default: break;
        }
        return pattern[row];
    }
    return glyphs[index][row];
}

/* Bitmap text, each font pixel drawn as a scale x scale square. */
static void petersburg_text_scaled(
    float x,
    float y,
    const char *text,
    float red,
    float green,
    float blue,
    int max_width,
    int scale
)
{
    size_t i;
    float k = (float)scale;
    glColor3f(red, green, blue);
    for (i = 0; text != NULL && text[i] != '\0' &&
                (int)(i * 7) * scale < max_width; ++i)
    {
        int row;
        for (row = 0; row < 7; ++row)
        {
            unsigned char bits = petersburg_glyph(text[i], row);
            int column;
            for (column = 0; column < 5; ++column)
            {
                if ((bits & (1u << (4 - column))) != 0)
                    petersburg_rect(x + (float)(i * 7 + column) * k,
                                    y + row * k, k, k);
            }
        }
    }
}

static void petersburg_text(
    float x,
    float y,
    const char *text,
    float red,
    float green,
    float blue,
    int max_width
)
{
    petersburg_text_scaled(x, y, text, red, green, blue, max_width, 1);
}

/* --- outline fonts --------------------------------------------------------
 * loadfont reads a TrueType file once per path; handles index
 * petersburg_fonts from 1. Glyph bitmaps become alpha textures, cached per
 * OpenGL context (each window has its own) and dropped with the window. */
#define PETERSBURG_MAX_FONTS 64
#define PETERSBURG_GLYPH_BUCKETS 1024

typedef struct petersburg_glyph_entry
{
    GLFWwindow *context;
    int font;
    int glyph;
    int px;
    GLuint texture; /* 0: an empty glyph (a space) */
    int width;
    int height;
    int left;
    int top;
    struct petersburg_glyph_entry *next;
} petersburg_glyph_entry_t;

static ttf_font_t petersburg_fonts[PETERSBURG_MAX_FONTS];
static char *petersburg_font_paths[PETERSBURG_MAX_FONTS];
static int petersburg_font_count;
static petersburg_glyph_entry_t *petersburg_glyph_cache[PETERSBURG_GLYPH_BUCKETS];

static ttf_font_t *petersburg_font(long handle)
{
    if (handle < 1 || handle > petersburg_font_count)
        return NULL;
    return &petersburg_fonts[handle - 1];
}

/* Handle of the font at path, loading it the first time; 0 if unusable. */
static long petersburg_font_load(const char *path)
{
    FILE *file;
    long size;
    unsigned char *data;
    int i;

    for (i = 0; i < petersburg_font_count; ++i)
        if (strcmp(petersburg_font_paths[i], path) == 0)
            return i + 1;
    if (petersburg_font_count == PETERSBURG_MAX_FONTS ||
        (file = fopen(path, "rb")) == NULL)
        return 0;
    if (fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) <= 0 ||
        size > 64L * 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0 ||
        (data = malloc((size_t)size)) == NULL)
    {
        fclose(file);
        return 0;
    }
    if (fread(data, 1, (size_t)size, file) != (size_t)size ||
        !ttf_load(&petersburg_fonts[petersburg_font_count], data,
                  (size_t)size) ||
        (petersburg_font_paths[petersburg_font_count] =
             petersburg_strdup(path)) == NULL)
    {
        fclose(file);
        free(data);
        return 0;
    }
    fclose(file);
    return ++petersburg_font_count;
}

static double petersburg_font_scale(const ttf_font_t *font, double px)
{
    return px / (double)font->units_per_em;
}

/* Advance of UTF-8 text in pixels at px pixels per em. */
static double petersburg_font_width(const ttf_font_t *font, double px,
                                    const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    long units = 0;

    while (*s != '\0')
        units += ttf_advance(font, ttf_glyph_index(font, ttf_utf8_next(&s)));
    return (double)units * petersburg_font_scale(font, px);
}

static petersburg_glyph_entry_t *petersburg_font_glyph(int font_handle,
                                                       int glyph, int px)
{
    GLFWwindow *context = glfwGetCurrentContext();
    unsigned bucket = ((unsigned)glyph * 31u + (unsigned)px * 131u +
                       (unsigned)font_handle * 7919u) %
                      PETERSBURG_GLYPH_BUCKETS;
    petersburg_glyph_entry_t *entry;
    unsigned char *pixels;

    for (entry = petersburg_glyph_cache[bucket]; entry != NULL;
         entry = entry->next)
        if (entry->context == context && entry->font == font_handle &&
            entry->glyph == glyph && entry->px == px)
            return entry;
    entry = calloc(1, sizeof(*entry));
    if (entry == NULL)
        return NULL;
    entry->context = context;
    entry->font = font_handle;
    entry->glyph = glyph;
    entry->px = px;
    pixels = ttf_render_glyph(petersburg_font(font_handle), glyph,
                              (float)px, &entry->width, &entry->height,
                              &entry->left, &entry->top);
    if (pixels != NULL)
    {
        glGenTextures(1, &entry->texture);
        glBindTexture(GL_TEXTURE_2D, entry->texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, entry->width, entry->height,
                     0, GL_ALPHA, GL_UNSIGNED_BYTE, pixels);
        free(pixels);
    }
    entry->next = petersburg_glyph_cache[bucket];
    petersburg_glyph_cache[bucket] = entry;
    return entry;
}

/* Drops the cached glyphs of a window's context (the context frees the
 * textures when it is destroyed). */
static void petersburg_glyphs_forget(GLFWwindow *context)
{
    int bucket;

    for (bucket = 0; bucket < PETERSBURG_GLYPH_BUCKETS; ++bucket)
    {
        petersburg_glyph_entry_t **link = &petersburg_glyph_cache[bucket];
        while (*link != NULL)
        {
            petersburg_glyph_entry_t *entry = *link;
            if (entry->context == context)
            {
                *link = entry->next;
                free(entry);
            }
            else
                link = &entry->next;
        }
    }
}

/* Text whose line box starts at y: the baseline is the font's ascent
 * below it. Pen positions are rounded per glyph so stems stay sharp. */
static void petersburg_font_text(float x, float y, const char *text,
                                 unsigned long color, long font_handle,
                                 double px, float max_x)
{
    ttf_font_t *font = petersburg_font(font_handle);
    const unsigned char *s = (const unsigned char *)text;
    double scale, pen = x;
    float baseline;
    int size = (int)(px + 0.5);

    if (font == NULL || size < 1)
        return;
    scale = petersburg_font_scale(font, size);
    baseline = (float)floor(y + font->ascent * scale + 0.5);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glColor3f((float)((color >> 16) & 255) / 255.0f,
              (float)((color >> 8) & 255) / 255.0f,
              (float)(color & 255) / 255.0f);
    while (*s != '\0' && pen < max_x)
    {
        int glyph = ttf_glyph_index(font, ttf_utf8_next(&s));
        petersburg_glyph_entry_t *entry =
            petersburg_font_glyph((int)font_handle, glyph, size);
        if (entry != NULL && entry->texture != 0)
        {
            float gx = (float)floor(pen + 0.5) + (float)entry->left;
            float gy = baseline + (float)entry->top;
            glBindTexture(GL_TEXTURE_2D, entry->texture);
            glBegin(GL_QUADS);
            glTexCoord2f(0, 0);
            glVertex2f(gx, gy);
            glTexCoord2f(1, 0);
            glVertex2f(gx + (float)entry->width, gy);
            glTexCoord2f(1, 1);
            glVertex2f(gx + (float)entry->width, gy + (float)entry->height);
            glTexCoord2f(0, 1);
            glVertex2f(gx, gy + (float)entry->height);
            glEnd();
        }
        pen += ttf_advance(font, glyph) * scale;
    }
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
}

#define PETERSBURG_TEXTBOX_INSET 10

/* The caret and anchor are UTF-8 byte offsets, always on a character
 * boundary. The same advances are used for drawing and mouse hit tests. */
static size_t petersburg_textbox_prev(const char *text, size_t pos)
{
    while (pos > 0 && ((unsigned char)text[--pos] & 0xc0) == 0x80)
        ;
    return pos;
}

static size_t petersburg_textbox_next(const char *text, size_t pos)
{
    if (text[pos] != '\0')
        while (((unsigned char)text[++pos] & 0xc0) == 0x80)
            ;
    return pos;
}

static const ttf_font_t *petersburg_textbox_font(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    int i;

    while (*p != '\0' && *p < 0x80)
        ++p;
    if (*p == '\0')
        return NULL;
    /* A loaded font may lack Cyrillic or other characters in this field. */
    for (i = 0; i < petersburg_font_count; ++i)
    {
        const ttf_font_t *font = &petersburg_fonts[i];
        const unsigned char *next = p;
        while (*next != '\0')
        {
            if (ttf_glyph_index(font, ttf_utf8_next(&next)) == 0)
            {
                next = NULL;
                break;
            }
        }
        if (next != NULL)
            return font;
    }
    return petersburg_font(1);
}

static double petersburg_textbox_width(const char *text, size_t end,
                                       const ttf_font_t *font)
{
    const unsigned char *p = (const unsigned char *)text;
    long units = 0;
    if (font == NULL)
        return end * 7.0;
    while (p < (const unsigned char *)text + end)
        units += ttf_advance(font, ttf_glyph_index(font, ttf_utf8_next(&p)));
    return units * petersburg_font_scale(font, 16);
}

static size_t petersburg_textbox_hit(const petersburg_widget_t *widget, double x)
{
    const char *text = widget->text;
    const ttf_font_t *font = petersburg_textbox_font(text);
    size_t pos = 0;
    double pen = widget->x + PETERSBURG_TEXTBOX_INSET - widget->text_offset;
    while (text[pos] != '\0')
    {
        size_t next = petersburg_textbox_next(text, pos);
        double width = petersburg_textbox_width(text + pos, next - pos, font);
        if (x < pen + width / 2)
            break;
        pen += width;
        pos = next;
    }
    return pos;
}

static void petersburg_textbox_selection(const petersburg_widget_t *widget,
                                        size_t *start, size_t *end)
{
    if (widget->text_anchor <= widget->text_caret)
    {
        *start = widget->text_anchor;
        *end = widget->text_caret;
    }
    else
    {
        *start = widget->text_caret;
        *end = widget->text_anchor;
    }
}

static void petersburg_render_textbox(petersburg_widget_t *widget,
                                       int framebuffer_height)
{
    const char *text = widget->text;
    const ttf_font_t *font = petersburg_textbox_font(text);
    int inset = PETERSBURG_TEXTBOX_INSET;
    int visible = widget->width - 2 * inset;
    double caret = petersburg_textbox_width(text, widget->text_caret, font);
    double x;

    if (visible <= 1 || widget->height <= 14)
        return;
    double max_offset = petersburg_textbox_width(text, strlen(text), font) - visible + 1;
    if (widget->text_offset > max_offset)
        widget->text_offset = max_offset > 0 ? max_offset : 0;
    if (widget == petersburg_focus)
    {
        if (caret < widget->text_offset)
            widget->text_offset = caret;
        else if (caret > widget->text_offset + visible - 1)
            widget->text_offset = caret - visible + 1;
    }
    x = widget->x + inset - widget->text_offset;
    glEnable(GL_SCISSOR_TEST);
    glScissor(widget->x + inset, framebuffer_height - widget->y - widget->height + 1,
              visible, widget->height - 2);
    if (widget == petersburg_focus && widget->text_anchor != widget->text_caret)
    {
        size_t start, end;
        double left, right;
        petersburg_textbox_selection(widget, &start, &end);
        left = petersburg_textbox_width(text, start, font);
        right = petersburg_textbox_width(text, end, font);
        glColor3f(0.18f, 0.34f, 0.57f);
        petersburg_rect((float)(x + left), widget->y + 6,
                        (float)(right - left), widget->height - 12);
    }
    if (font != NULL)
        petersburg_font_text((float)x, widget->y + 8, text, 0xF2F5FA,
                             (long)(font - petersburg_fonts) + 1, 16,
                             widget->x + widget->width - inset);
    else
        petersburg_text((float)x, widget->y + 12, text, 0.95f, 0.96f, 0.98f,
                        (int)(visible + widget->text_offset));

    if (widget == petersburg_focus)
    {
        glColor3f(0.9f, 0.95f, 1.0f);
        petersburg_rect((float)(x + caret), widget->y + 7, 1,
                        widget->height - 14);
    }
    glDisable(GL_SCISSOR_TEST);
}

static void petersburg_layout_flow(petersburg_widget_t *window, int top)
{
    petersburg_widget_t *widget;
    petersburg_widget_t *grid_widgets[256];
    int grid_rows[256];
    int row_heights[256];
    int row_expand[256];
    int count = 0;
    int preferred = 0;
    int expand_count = 0;
    int grid_count = 0;
    int max_grid_row = -1;
    int has_grid = 0;
    int gap = 8;
    int margin = window->edge_to_edge ? 0 : 16;
    int available;
    int extra;
    int y = top;

    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
    {
        if (widget->parent_id == window->id && widget->type != PETERSBURG_WINDOW &&
            widget->type != PETERSBURG_TOOLBAR)
        {
            if (widget->in_grid)
            {
                has_grid = 1;
                if (widget->grid_row >= 0 && widget->grid_row < 256 &&
                    grid_count < 256)
                {
                    grid_widgets[grid_count] = widget;
                    grid_rows[grid_count] = widget->grid_row;
                    if (widget->grid_row > max_grid_row)
                        max_grid_row = widget->grid_row;
                    ++grid_count;
                }
                continue;
            }
            ++count;
            preferred += widget->preferred_height;
            if (widget->expand)
                ++expand_count;
        }
    }

    if (has_grid && max_grid_row >= 0)
    {
        int row;
        int grid_available;
        int grid_preferred = 0;
        int grid_expand = 0;

        for (row = 0; row <= max_grid_row; ++row)
        {
            row_heights[row] = 0;
            row_expand[row] = 0;
        }
        for (count = 0; count < grid_count; ++count)
        {
            widget = grid_widgets[count];
            row = grid_rows[count];
            if (widget->preferred_height > row_heights[row])
                row_heights[row] = widget->preferred_height;
            if (widget->expand)
                row_expand[row] = 1;
        }
        for (row = 0; row <= max_grid_row; ++row)
        {
            grid_preferred += row_heights[row];
            if (row_expand[row])
                ++grid_expand;
        }
        grid_available = window->height - top - margin -
                         gap * max_grid_row;
        extra = grid_available - grid_preferred;
        for (row = 0; row <= max_grid_row; ++row)
        {
            if (extra > 0 && row_expand[row] && grid_expand > 0)
                row_heights[row] += extra / grid_expand;
            for (count = 0; count < grid_count; ++count)
            {
                int column_width;
                if (grid_rows[count] != row)
                    continue;
                widget = grid_widgets[count];
                int column = widget->grid_column;
                int columns = column >= 3 ? 3 : 2;
                if (column >= 3)
                    column -= 3;
                column_width = (window->width - margin * 2 - gap * (columns - 1)) /
                               columns;
                widget->x = margin + column *
                                      (column_width + gap);
                widget->y = y;
                widget->width = column_width;
                if (widget->grid_column == 2)
                {
                    /* column 2: the whole row */
                    widget->x = margin;
                    widget->width = window->width - margin * 2;
                }
                widget->height = row_heights[row];
            }
            y += row_heights[row] + gap;
        }
        count = 0;
        for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
        {
            if (widget->parent_id == window->id &&
                widget->type != PETERSBURG_WINDOW &&
            widget->type != PETERSBURG_TOOLBAR && !widget->in_grid)
            {
                widget->x = margin;
                widget->y = y;
                widget->width = window->width - margin * 2;
                widget->height = widget->preferred_height;
                y += widget->height + gap;
            }
        }
        return;
    }

    if (count == 0)
        return;
    available = window->height - top - margin - gap * (count - 1);
    extra = available - preferred;
    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
    {
        int height;
        if (widget->parent_id != window->id ||
            (widget->type == PETERSBURG_WINDOW ||
             widget->type == PETERSBURG_TOOLBAR))
            continue;
        height = widget->preferred_height;
        if (extra > 0 && expand_count > 0 && widget->expand)
            height += extra / expand_count;
        widget->x = margin;
        widget->y = y;
        widget->width = window->width - margin * 2;
        widget->height = height;
        y += height + gap;
    }
}

static int petersburg_toolbar_child_width(const petersburg_widget_t *child)
{
    int width;

    if (strcmp(child->text, "|") == 0)
        width = 8;
    else if (strlen(child->text) <= 2)
        width = 28;
    else
        width = (int)strlen(child->text) * 7 + 20;
    if (child->icon != NULL)
        width = child->icon_width + 10;
    return width;
}

static int petersburg_toolbar_width(const petersburg_widget_t *toolbar)
{
    const petersburg_widget_t *child;
    int width = toolbar->movable ? 20 : 4;

    for (child = petersburg_widgets; child != NULL; child = child->next)
        if (child->parent_id == toolbar->id)
        {
            int child_width = petersburg_toolbar_child_width(child);
            width += child_width + (child_width == 8 ? 4 : 3);
        }
    return width + 4;
}

/* Fixed menu rows dock above draggable toolbars, which can occupy rows. */
static void petersburg_layout(petersburg_widget_t *window)
{
    petersburg_widget_t *widget;
    int margin = window->edge_to_edge ? 0 : 16;
    int gap = 8;
    int top = margin;
    int row_count = 0;
    int row;
    int order;
    int toolbar_count = 0;

    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
    {
        if (widget->parent_id == window->id &&
            widget->type == PETERSBURG_TOOLBAR)
            ++toolbar_count;
    }
    for (order = 0; order < toolbar_count; ++order)
    {
        petersburg_widget_t *ordered = NULL;
        for (widget = petersburg_widgets; widget != NULL;
             widget = widget->next)
            if (widget->parent_id == window->id &&
                widget->type == PETERSBURG_TOOLBAR &&
                widget->toolbar_order == order)
            {
                ordered = widget;
                break;
            }
        if (ordered == NULL || !ordered->visible || ordered->movable)
            continue;
        ordered->x = margin;
        ordered->y = top;
        ordered->width = window->width - margin * 2;
        ordered->height = ordered->preferred_height;
        top += ordered->height + gap;
    }
    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
        if (widget->parent_id == window->id &&
            widget->type == PETERSBURG_TOOLBAR &&
            widget->visible && widget->movable &&
            widget->toolbar_row >= row_count)
            row_count = widget->toolbar_row + 1;
    for (row = 0; row < row_count; ++row)
    {
        int toolbar_x = margin;
        int toolbar_height = 0;
        for (order = 0; order < toolbar_count; ++order)
        {
            petersburg_widget_t *ordered = NULL;
            for (widget = petersburg_widgets; widget != NULL;
                 widget = widget->next)
                if (widget->parent_id == window->id &&
                    widget->type == PETERSBURG_TOOLBAR &&
                    widget->toolbar_order == order)
                {
                    ordered = widget;
                    break;
                }
            if (ordered == NULL || !ordered->visible ||
                !ordered->movable || ordered->toolbar_row != row)
                continue;
            ordered->height = ordered->preferred_height;
            ordered->toolbar_row_y = top;
            ordered->x = ordered->toolbar_dragging
                             ? ordered->toolbar_drag_x : toolbar_x;
            ordered->y = ordered->toolbar_dragging
                             ? ordered->toolbar_drag_y : top;
            ordered->width = petersburg_toolbar_width(ordered);
            toolbar_x += ordered->width + gap;
            if (ordered->height > toolbar_height)
                toolbar_height = ordered->height;
        }
        if (toolbar_height > 0)
            top += toolbar_height + gap;
    }
    petersburg_layout_flow(window, top);
}

static int petersburg_item_count(const char *items)
{
    int count = 0;
    const char *cursor = items;

    while (cursor != NULL && *cursor != '\0')
    {
        int nonempty = 0;
        while (*cursor != '\0')
        {
            if (*cursor == '|')
                break;
            if (*cursor == '\\' &&
                (cursor[1] == '|' || cursor[1] == '\\'))
            {
                nonempty = 1;
                cursor += 2;
            }
            else
            {
                nonempty = 1;
                ++cursor;
            }
        }
        if (nonempty)
            ++count;
        if (*cursor == '|')
            ++cursor;
    }
    return count;
}

static int petersburg_item_at(
    const petersburg_widget_t *widget,
    int index,
    char *buffer,
    size_t buffer_size
)
{
    const char *cursor = widget->text;
    int item_index = 0;
    size_t length = 0;

    if (cursor == NULL || buffer == NULL || buffer_size == 0 || index < 0)
        return 0;
    while (*cursor != '\0')
    {
        if (*cursor == '|')
        {
            if (length > 0 && item_index == index)
            {
                buffer[length] = '\0';
                return 1;
            }
            if (length > 0)
                ++item_index;
            length = 0;
            if (*cursor == '|')
            {
                ++cursor;
                continue;
            }
            break;
        }
        if (*cursor == '\\' &&
            (cursor[1] == '|' || cursor[1] == '\\'))
        {
            ++cursor;
        }
        if (length + 1 >= buffer_size)
            return 0;
        buffer[length++] = *cursor++;
    }
    if (item_index == index && length > 0)
    {
        buffer[length] = '\0';
        return 1;
    }
    return 0;
}

static const char *petersburg_selected_item(
    const petersburg_widget_t *widget,
    char *buffer,
    size_t buffer_size
)
{
    if (!petersburg_item_at(widget, widget->selected, buffer, buffer_size))
    {
        if (buffer_size > 0)
            buffer[0] = '\0';
    }
    return buffer;
}

static char *petersburg_selected_item_copy(
    const petersburg_widget_t *widget
)
{
    size_t size = widget != NULL && widget->text != NULL
                      ? strlen(widget->text) + 1
                      : 1;
    char *copy = malloc(size);

    if (copy == NULL)
        return NULL;
    if (!petersburg_item_at(widget, widget->selected, copy, size))
        copy[0] = '\0';
    return copy;
}

static void petersburg_color(unsigned long color)
{
    glColor3f((float)((color >> 16) & 255) / 255.0f,
              (float)((color >> 8) & 255) / 255.0f,
              (float)(color & 255) / 255.0f);
}

/* a filled disc (a thick line's round end) */
static void petersburg_disc(double x, double y, double radius)
{
    int i;
    int n = radius < 3.0 ? 8 : 16;
    glBegin(GL_TRIANGLE_FAN);
    glVertex2d(x, y);
    for (i = 0; i <= n; ++i)
    {
        double a = 6.283185307179586 * i / n;
        glVertex2d(x + radius * cos(a), y + radius * sin(a));
    }
    glEnd();
}

/* a line width pixels wide: a quad, and round ends so joins close */
static void petersburg_thick_line(double x1, double y1, double x2, double y2,
                                  double width)
{
    double dx = x2 - x1;
    double dy = y2 - y1;
    double length = sqrt(dx * dx + dy * dy);
    double h = width / 2.0;
    if (length > 0.0)
    {
        double nx = -dy / length * h;
        double ny = dx / length * h;
        glBegin(GL_QUADS);
        glVertex2d(x1 + nx, y1 + ny);
        glVertex2d(x2 + nx, y2 + ny);
        glVertex2d(x2 - nx, y2 - ny);
        glVertex2d(x1 - nx, y1 - ny);
        glEnd();
    }
    petersburg_disc(x1, y1, h);
    petersburg_disc(x2, y2, h);
}

static int petersburg_arc_segments(double radius, double sweep)
{
    double segments = radius * sweep / 4.0;

    if (segments < 12.0)
        segments = 12.0;
    if (segments > 720.0)
        segments = 720.0;
    return (int)segments;
}

/* Places a toolbar's buttons left to right at their natural width. */
static void petersburg_layout_toolbar(petersburg_widget_t *toolbar)
{
    petersburg_widget_t *child;
    int x = toolbar->x + (toolbar->movable ? 20 : 4);

    for (child = petersburg_widgets; child != NULL; child = child->next)
    {
        int width;
        if (child->parent_id != toolbar->id)
            continue;
        width = petersburg_toolbar_child_width(child);
        child->x = x;
        child->y = toolbar->y + 3;
        child->width = width;
        child->height = toolbar->height - 6;
        child->laid_out = 1;
        x += width + (width == 8 ? 4 : 3);
    }
}

static void petersburg_render_button(const petersburg_widget_t *widget)
{
    int inset = strlen(widget->text) <= 2 ? 2 : 10;
    int text_x = widget->x + inset;

    /* A checked (pressed) button shows the active tool or mode. */
    if (widget->checked)
        glColor3f(0.86f, 0.55f, 0.16f);
    else
        glColor3f(0.20f, 0.42f, 0.72f);
    petersburg_rect(widget->x, widget->y, widget->width, widget->height);
    if (widget->icon != NULL && widget->icon_width > 0)
    {
        /* Small toolbar pictures are centred in their square button. */
        int ix = widget->x + (widget->width - widget->icon_width) / 2;
        int iy = widget->y + (widget->height - widget->icon_height) / 2;
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        /* rows run down the screen from the top edge (zoom -1) */
        glRasterPos2i(ix, iy);
        glPixelZoom(1.0f, -1.0f);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glDrawPixels(widget->icon_width, widget->icon_height, GL_RGBA,
                     GL_UNSIGNED_BYTE, widget->icon);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glPixelZoom(1.0f, 1.0f);
        glDisable(GL_BLEND);
    }
    if (widget->icon == NULL && widget->text != NULL &&
        widget->text[0] != '\0')
    {
        if (strlen(widget->text) <= 2)
            text_x = widget->x +
                     (widget->width - (int)strlen(widget->text) * 7) / 2;
        petersburg_text(text_x, widget->y + (widget->height - 7) / 2,
                        widget->text, 1.0f, 1.0f, 1.0f,
                        widget->x + widget->width - inset - text_x);
    }
}

static void petersburg_render_toolbar_separator(const petersburg_widget_t *widget)
{
    glColor3f(0.48f, 0.52f, 0.60f);
    petersburg_rect(widget->x + 3, widget->y + 5, 1, widget->height - 10);
}

static void petersburg_render_tooltip(petersburg_widget_t *window)
{
    petersburg_widget_t *button = petersburg_find(petersburg_hovered_button);
    int x, y, width;

    if (petersburg_hovered_window != window->id || button == NULL ||
        button->hint == NULL || button->hint[0] == '\0')
        return;
    width = (int)strlen(button->hint) * 7 + 12;
    x = petersburg_cursor_x + 12;
    y = petersburg_cursor_y + 18;
    if (x + width > window->width)
        x = window->width - width - 2;
    if (y + 20 > window->height)
        y = petersburg_cursor_y - 22;
    glColor3f(0.04f, 0.05f, 0.07f);
    petersburg_rect(x, y, width, 20);
    glColor3f(0.65f, 0.69f, 0.76f);
    petersburg_rect(x, y, width, 1);
    petersburg_rect(x, y + 19, width, 1);
    petersburg_text(x + 6, y + 7, button->hint, 0.98f, 0.98f, 1.0f,
                    width - 12);
}

/* Built-in 18 x 18 RGBA toolbar pictures. */
static unsigned char *petersburg_builtin_icon(const char *name, int *width,
                                              int *height)
{
    enum { W = 18, H = 18 };
    unsigned char *p;
    int x;
    int y;
    int folder = strcmp(name, "folder") == 0;
    int disk = strcmp(name, "disk") == 0;
    int pointer = strcmp(name, "pointer") == 0;
    int sigma = strcmp(name, "sigma") == 0;
    int az = strcmp(name, "sort-az") == 0;
    int za = strcmp(name, "sort-za") == 0;
    int bold = strcmp(name, "cell-bold") == 0;
    int italic = strcmp(name, "cell-italic") == 0;
    int fill = strcmp(name, "cell-fill") == 0;
    int clear_format = strcmp(name, "cell-clear-format") == 0;
    int clone_format = strcmp(name, "cell-clone-format") == 0;
    static const char *const eraser[7] = {
        "   XXX ", "  X..XX", " X..X X", "X..X X ", "XX.XX  ", " XXX   ", "   XXXX"};
    static const char *const clone[7] = {
        "XXXX   ", "X..X   ", "X.XXXXX", "X.X...X", "XXX...X", "  X...X", "  XXXXX"};
    int ink_icon = strncmp(name, "font-color:", 11) == 0 && strlen(name) == 17;
    int swatch = strncmp(name, "swatch:", 7) == 0 && strlen(name) == 13;
    unsigned ink_rgb = 0;
    static const char *const b_shape[7] = {
        "XXXX ", "XX XX", "XX XX", "XXXX ", "XX XX", "XX XX", "XXXX "};
    static const char *const i_shape[7] = {
        "  XXXX", "   XX ", "   XX ", "  XX  ", "  XX  ", " XX   ", "XXXX  "};
    static const char *const pot[14] = {
        "   ####       ", "  #    #      ", "  #    #      ", " ##    ##     ",
        "#@@@@@@@@#    ", "#@@@@@@@@#    ", "#@@@@@@@@#    ", "#@@@@@@@@# @  ",
        "#@@@@@@@@# @  ", "#@@@@@@@@#@@@ ", "#@@@@@@@@#@@@ ", "#@@@@@@@@# @@ ",
        " ######## @@@ ", "          @@@ "};
    static const char *const brush[14] = {
        "            ##", "           ## ", "          ##  ", "         ##   ",
        "        ##    ", "       ##     ", " ##   ##      ", "#  # ###      ",
        "#  # ##       ", "####  #       ", "#  #          ", "#  #          ",
        "#  #          ", "              "};
    static const char *const sigma_shape[7] = {
        "XXXXXXX", "XX     ", " XX    ", "  XX   ",
        " XX    ", "XX     ", "XXXXXXX"};
    static const char *const a_shape[7] = {
        " XXX ", "XX XX", "XX XX", "XXXXX", "XX XX", "XX XX", "XX XX"};
    static const char *const z_shape[7] = {
        "XXXXX", "   XX", "  XX ", " XX  ", "XX   ", "XX   ", "XXXXX"};
    /* the mouse pointer: X its black edge, . its white inside */
    static const char *const arrow[17] = {
        "X           ",
        "XX          ",
        "X.X         ",
        "X..X        ",
        "X...X       ",
        "X....X      ",
        "X.....X     ",
        "X......X    ",
        "X.......X   ",
        "X........X  ",
        "X.....XXXXX ",
        "X..X..X     ",
        "X.X X..X    ",
        "XX  X..X    ",
        "X    X..X   ",
        "     X..X   ",
        "      XX    "};

    if (ink_icon || swatch)
    {
        int offset = swatch ? 7 : 11;
        for (x = offset; x < offset + 6; ++x)
        {
            unsigned char ch = (unsigned char)name[x];
            if (ch >= '0' && ch <= '9')
                ink_rgb = (ink_rgb << 4) | (unsigned)(ch - '0');
            else if (ch >= 'a' && ch <= 'f')
                ink_rgb = (ink_rgb << 4) | (unsigned)(ch - 'a' + 10);
            else
                return NULL;
        }
    }
    if (!folder && !disk && !pointer && !sigma && !az && !za &&
        !bold && !italic && !fill && !ink_icon && !swatch &&
        !clear_format && !clone_format)
        return NULL;
    p = calloc(W * H, 4);
    if (p == NULL)
        return NULL;
    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x)
        {
            unsigned char *q = p + (y * W + x) * 4;
            unsigned r = 0, g = 0, b = 0, a = 0;
            if (clear_format || clone_format)
            {
                char glyph = ' ';
                if (x >= 2 && x < 16 && y >= 2 && y < 16)
                    glyph = (clear_format ? eraser : clone)[(y - 2) / 2][(x - 2) / 2];
                unsigned rgb = glyph == 'X' ? 0x26354a :
                               glyph == '.' ? (clear_format ? 0xe69bb1 : 0x9fcaff) : 0xf4f4f4;
                r = (rgb >> 16) & 255;
                g = (rgb >> 8) & 255;
                b = rgb & 255;
                a = 255;
            }
            else if (bold || italic || fill || ink_icon || swatch)
            {
                unsigned rgb = swatch ? ink_rgb : 0xf4f4f4;
                if (y >= 2 && y < 16)
                {
                    if (bold && x >= 4 && x < 14 &&
                        b_shape[(y - 2) / 2][(x - 4) / 2] == 'X')
                        rgb = 0;
                    if (italic && x >= 3 && x < 15 &&
                        i_shape[(y - 2) / 2][(x - 3) / 2] == 'X')
                        rgb = 0;
                    if (fill && x >= 2 && x < 16)
                    {
                        char c = pot[y - 2][x - 2];
                        if (c == '#') rgb = 0x3f3230;
                        if (c == '@') rgb = 0xe9a622;
                    }
                    if (ink_icon && x >= 2 && x < 16 && brush[y - 2][x - 2] == '#')
                        rgb = ink_rgb;
                }
                r = (rgb >> 16) & 255;
                g = (rgb >> 8) & 255;
                b = rgb & 255;
                a = 255;
            }
            else if (sigma || az || za)
            {
                /* A neutral tile keeps the black glyph readable on blue. */
                int ink = 0;
                if (y >= 2 && y < 16)
                {
                    int row = (y - 2) / 2;
                    if (sigma && x >= 2 && x < 16)
                        ink = sigma_shape[row][(x - 2) / 2] == 'X';
                    else if (!sigma && x >= 3 && x < 8)
                        ink = (az ? a_shape : z_shape)[row][x - 3] == 'X';
                    else if (!sigma && x >= 10 && x < 15)
                        ink = (az ? z_shape : a_shape)[row][x - 10] == 'X';
                }
                r = g = b = ink ? 0 : 244;
                a = 255;
            }
            else if (pointer)
            {
                int ax = x - 5;
                if (y < 17 && ax >= 0 && ax < 12)
                {
                    char c = arrow[y][ax];
                    if (c == 'X')
                        a = 255;
                    else if (c == '.')
                    {
                        r = 255; g = 255; b = 255; a = 255;
                    }
                }
            }
            else if (folder)
            {
                /* a manila folder: its tab, then the body, a darker edge */
                int tab = y >= 3 && y <= 5 && x >= 1 && x <= 7;
                int body = y >= 5 && y <= 15 && x >= 1 && x <= 16;
                int edge = body && (y == 5 || y == 15 || x == 1 || x == 16);
                int lip = y == 7 && x >= 1 && x <= 16;
                if (tab || body)
                {
                    r = 240; g = 196; b = 82; a = 255;
                }
                if (tab && (y == 3 || x == 1 || x == 7))
                {
                    r = 176; g = 128; b = 34;
                }
                if (edge || lip)
                {
                    r = 176; g = 128; b = 34;
                }
            }
            else
            {
                /* a diskette: dark case with a cut corner, the metal
                   shutter at the top, the white label below */
                int inside = x >= 1 && x <= 16 && y >= 1 && y <= 16 &&
                             !(x >= 14 && y <= 3 && (x - 14) > (y - 1));
                int shutter = x >= 5 && x <= 12 && y >= 1 && y <= 6;
                int slot = x >= 9 && x <= 11 && y >= 2 && y <= 5;
                int label = x >= 3 && x <= 14 && y >= 9 && y <= 16;
                int line = label && (y == 11 || y == 13);
                if (inside)
                {
                    r = 46; g = 64; b = 110; a = 255;
                }
                if (inside && shutter)
                {
                    r = 196; g = 202; b = 212;
                }
                if (inside && slot)
                {
                    r = 46; g = 64; b = 110;
                }
                if (inside && label)
                {
                    r = 246; g = 246; b = 240;
                }
                if (inside && line)
                {
                    r = 160; g = 168; b = 180;
                }
            }
            q[0] = (unsigned char)r;
            q[1] = (unsigned char)g;
            q[2] = (unsigned char)b;
            q[3] = (unsigned char)a;
        }
    *width = W;
    *height = H;
    return p;
}

/* Draws the retained primitives clipped to the canvas rectangle. */
static void petersburg_render_canvas(
    const petersburg_widget_t *canvas,
    int framebuffer_height
)
{
    const double pi = 3.14159265358979323846;
    double ox = canvas->x;
    double oy = canvas->y;
    size_t index;

    if (canvas->width <= 0 || canvas->height <= 0)
        return;
    glEnable(GL_SCISSOR_TEST);
    glScissor(canvas->x, framebuffer_height - canvas->y - canvas->height,
              canvas->width, canvas->height);
    petersburg_color(canvas->background);
    petersburg_rect((float)canvas->x, (float)canvas->y,
                    (float)canvas->width, (float)canvas->height);
    for (index = 0; index < canvas->shape_count; ++index)
    {
        const petersburg_shape_t *shape = &canvas->shapes[index];
        const double *v = shape->v;
        int i;
        int segments;
        double start;
        double sweep;

        petersburg_color(shape->color);
        switch (shape->kind)
        {
        case PETERSBURG_SHAPE_LINE:
            if (shape->width > 1.5)
            {
                petersburg_thick_line(ox + v[0] + 0.5, oy + v[1] + 0.5,
                                      ox + v[2] + 0.5, oy + v[3] + 0.5,
                                      shape->width);
                break;
            }
            glBegin(GL_LINES);
            glVertex2d(ox + v[0] + 0.5, oy + v[1] + 0.5);
            glVertex2d(ox + v[2] + 0.5, oy + v[3] + 0.5);
            glEnd();
            break;
        case PETERSBURG_SHAPE_CIRCLE:
        case PETERSBURG_SHAPE_ARC:
            if (shape->kind == PETERSBURG_SHAPE_CIRCLE)
            {
                start = 0.0;
                sweep = 2.0 * pi;
            }
            else
            {
                start = v[3] * pi / 180.0;
                sweep = (v[4] - v[3]) * pi / 180.0;
                while (sweep <= 0.0)
                    sweep += 2.0 * pi;
            }
            segments = petersburg_arc_segments(v[2], sweep);
            if (shape->width > 1.5)
            {
                /* a ring between radius - w/2 and radius + w/2 */
                double inner = v[2] - shape->width / 2.0;
                double outer = v[2] + shape->width / 2.0;
                if (inner < 0.0)
                    inner = 0.0;
                glBegin(GL_TRIANGLE_STRIP);
                for (i = 0; i <= segments; ++i)
                {
                    double angle = start + sweep * i / segments;
                    double c = cos(angle);
                    double s = sin(angle);
                    glVertex2d(ox + v[0] + outer * c + 0.5,
                               oy + v[1] - outer * s + 0.5);
                    glVertex2d(ox + v[0] + inner * c + 0.5,
                               oy + v[1] - inner * s + 0.5);
                }
                glEnd();
                if (shape->kind == PETERSBURG_SHAPE_ARC)
                {
                    double h = shape->width / 2.0;
                    petersburg_disc(ox + v[0] + v[2] * cos(start) + 0.5,
                                    oy + v[1] - v[2] * sin(start) + 0.5, h);
                    petersburg_disc(ox + v[0] + v[2] * cos(start + sweep) + 0.5,
                                    oy + v[1] - v[2] * sin(start + sweep) + 0.5,
                                    h);
                }
                break;
            }
            glBegin(shape->kind == PETERSBURG_SHAPE_CIRCLE
                        ? GL_LINE_LOOP : GL_LINE_STRIP);
            for (i = 0; i <= segments; ++i)
            {
                double angle = start + sweep * i / segments;
                if (shape->kind == PETERSBURG_SHAPE_CIRCLE && i == segments)
                    break;
                /* Angles run counter-clockwise as seen on screen. */
                glVertex2d(ox + v[0] + v[2] * cos(angle) + 0.5,
                           oy + v[1] - v[2] * sin(angle) + 0.5);
            }
            glEnd();
            break;
        case PETERSBURG_SHAPE_RECT:
            glBegin(GL_LINE_LOOP);
            glVertex2d(ox + v[0] + 0.5, oy + v[1] + 0.5);
            glVertex2d(ox + v[0] + v[2] - 0.5, oy + v[1] + 0.5);
            glVertex2d(ox + v[0] + v[2] - 0.5, oy + v[1] + v[3] - 0.5);
            glVertex2d(ox + v[0] + 0.5, oy + v[1] + v[3] - 0.5);
            glEnd();
            break;
        case PETERSBURG_SHAPE_FILL:
            petersburg_rect((float)(ox + v[0]), (float)(oy + v[1]),
                            (float)v[2], (float)v[3]);
            break;
        case PETERSBURG_SHAPE_TEXT:
            /* v[2] is the scale of canvastextscale, 0 for canvastext */
            petersburg_text_scaled((float)(ox + v[0]), (float)(oy + v[1]),
                                   shape->text,
                                   (float)((shape->color >> 16) & 255) / 255.0f,
                                   (float)((shape->color >> 8) & 255) / 255.0f,
                                   (float)(shape->color & 255) / 255.0f,
                                   canvas->width,
                                   v[2] >= 1.0 ? (int)v[2] : 1);
            break;
        case PETERSBURG_SHAPE_IMAGE:
        {
            float x = (float)(ox + v[0]), y = (float)(oy + v[1]);
            float w = (float)v[2], h = (float)v[3];
            float top = (float)v[4], bottom = (float)v[5];
            glEnable(GL_TEXTURE_2D);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glBindTexture(GL_TEXTURE_2D, shape->texture);
            glBegin(GL_QUADS);
            glTexCoord2f(0, top);    glVertex2f(x, y);
            glTexCoord2f(1, top);    glVertex2f(x + w, y);
            glTexCoord2f(1, bottom); glVertex2f(x + w, y + h);
            glTexCoord2f(0, bottom); glVertex2f(x, y + h);
            glEnd();
            glDisable(GL_BLEND);
            glDisable(GL_TEXTURE_2D);
            break;
        }
        case PETERSBURG_SHAPE_FONT_TEXT:
            petersburg_font_text((float)(ox + v[0]), (float)(oy + v[1]),
                                 shape->text, shape->color, (long)v[3], v[2],
                                 (float)(ox + canvas->width));
            break;
        }
    }
    glDisable(GL_SCISSOR_TEST);
}

static void petersburg_render_window(petersburg_widget_t *window)
{
    GLFWwindow *native = window->native_window;
    petersburg_widget_t *widget;
    int width;
    int height;

    if (native == NULL || glfwWindowShouldClose(native))
        return;
    /* Keep the previous window pixels while an application rebuilds a
       canvas across scheduler slices. Other windows can still redraw. */
    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
        if (widget->parent_id == window->id &&
            widget->type == PETERSBURG_CANVAS && widget->canvas_batch)
            return;
    glfwMakeContextCurrent(native);
    glfwGetFramebufferSize(native, &width, &height);
    if (width <= 0 || height <= 0)
        return;
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, width, height, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0.12f, 0.14f, 0.18f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    window->width = width;
    window->height = height;
    petersburg_layout(window);

    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
    {
        int inset = widget->type == PETERSBURG_LABEL ? 4 : 10;
        if (widget->parent_id != window->id ||
            widget->type == PETERSBURG_WINDOW)
            continue;
        if (widget->type == PETERSBURG_TOOLBAR && !widget->visible)
            continue;
        widget->laid_out = 1;

        switch (widget->type)
        {
        case PETERSBURG_LABEL:
            petersburg_text(widget->x, widget->y + 8, widget->text,
                            0.92f, 0.94f, 0.98f, widget->width);
            break;
        case PETERSBURG_BUTTON:
            petersburg_render_button(widget);
            break;
        case PETERSBURG_TOOLBAR:
            {
                petersburg_widget_t *child;
                glColor3f(0.17f, 0.20f, 0.26f);
                petersburg_rect(widget->x, widget->y, widget->width,
                                widget->height);
                if (widget->movable)
                {
                    glColor3f(0.48f, 0.52f, 0.60f);
                    petersburg_rect(widget->x + 5, widget->y + 8, 1, 2);
                    petersburg_rect(widget->x + 8, widget->y + 8, 1, 2);
                    petersburg_rect(widget->x + 5, widget->y + 12, 1, 2);
                    petersburg_rect(widget->x + 8, widget->y + 12, 1, 2);
                    petersburg_rect(widget->x + 5, widget->y + 16, 1, 2);
                    petersburg_rect(widget->x + 8, widget->y + 16, 1, 2);
                    petersburg_rect(widget->x + widget->width + 4,
                                    widget->y + 5, 1, widget->height - 10);
                }
                petersburg_layout_toolbar(widget);
                for (child = petersburg_widgets; child != NULL;
                     child = child->next)
                    if (child->parent_id == widget->id)
                    {
                        if (strcmp(child->text, "|") == 0)
                            petersburg_render_toolbar_separator(child);
                        else
                            petersburg_render_button(child);
                    }
            }
            break;
        case PETERSBURG_TEXTBOX:
        {
            const unsigned char *p = (const unsigned char *)widget->text;
            if (widget == petersburg_focus)
            {
                glColor3f(0.44f, 0.67f, 0.96f);
                petersburg_rect(widget->x, widget->y, widget->width, widget->height);
            }
            if (widget == petersburg_focus && (widget->multiline || widget->masked) &&
                widget->text_anchor != widget->text_caret)
                glColor3f(0.18f, 0.34f, 0.57f);
            else
                glColor3f(0.07f, 0.08f, 0.11f);
            petersburg_rect(widget->x + 1, widget->y + 1, widget->width - 2,
                            widget->height - 2);
            if (widget->masked)
            {
                char mask[128];
                size_t n = 0;
                for (; *p != 0 && n < sizeof(mask) - 1; ++p)
                    if ((*p & 0xC0) != 0x80)
                        mask[n++] = '*';
                mask[n] = 0;
                petersburg_text(widget->x + inset, widget->y + 12, mask,
                                0.95f, 0.96f, 0.98f, widget->width - inset * 2);
                break;
            }
            if (widget->multiline)
            {
                const char *line = widget->text;
                const char *end = line;
                int rows = (widget->height - 14) / 18;
                int columns = (widget->width - 2 * inset) / 9;
                int count = 1;
                int column = 0;
                if (rows < 1 || columns < 1)
                    break;
                if (columns > 120)
                    columns = 120;
                /* Follow the last lines as the user types. Hard-wrap at
                   UTF-8 character boundaries for display only. */
                while (*end)
                {
                    if (*end == '\n' || (column == columns &&
                                          ((unsigned char)*end & 0xC0) != 0x80))
                    {
                        ++count;
                        column = 0;
                    }
                    if (*end != '\n' && ((unsigned char)*end & 0xC0) != 0x80)
                        ++column;
                    ++end;
                }
                for (int row = 0; *line; ++row)
                {
                    char piece[512];
                    end = line;
                    column = 0;
                    while (*end && *end != '\n')
                    {
                        if (((unsigned char)*end & 0xC0) != 0x80 && column++ >= columns)
                            break;
                        ++end;
                    }
                    if (row >= count - rows)
                    {
                        size_t size = (size_t)(end - line);
                        memcpy(piece, line, size);
                        piece[size] = 0;
                        int y = widget->y + 7 + (row - (count > rows ? count - rows : 0)) * 18;
                        if (petersburg_font_count > 0)
                            petersburg_font_text(widget->x + inset, y, piece, 0xF2F5FA,
                                                 1, 14, widget->x + widget->width - inset);
                        else
                            petersburg_text(widget->x + inset, y + 4, piece, 0.95f,
                                            0.96f, 0.98f, widget->width - 2 * inset);
                    }
                    line = *end == '\n' ? end + 1 : end;
                }
                break;
            }
            petersburg_render_textbox(widget, height);
            break;
        }
        case PETERSBURG_CHECKBOX:
            glColor3f(0.86f, 0.89f, 0.94f);
            petersburg_rect(widget->x, widget->y + 9, 18, 18);
            if (widget->checked)
            {
                glColor3f(0.18f, 0.55f, 0.88f);
                petersburg_rect(widget->x + 4, widget->y + 13, 10, 10);
            }
            petersburg_text(widget->x + 28, widget->y + 14,
                            widget->text, 0.92f, 0.94f, 0.98f,
                            widget->width - 32);
            break;
        case PETERSBURG_LIST:
            glColor3f(0.07f, 0.08f, 0.11f);
            petersburg_rect(widget->x, widget->y, widget->width,
                            widget->height);
            if (widget->text != NULL)
            {
                int row = 0;
                int visible = widget->height / 18;
                if (visible < 1)
                    visible = 1;
                if (widget->selected < widget->scroll)
                    widget->scroll = widget->selected;
                if (widget->selected >= widget->scroll + visible)
                    widget->scroll = widget->selected - visible + 1;
                for (row = 0; row < visible; ++row)
                {
                    size_t item_size = strlen(widget->text) + 1;
                    char *item = malloc(item_size);
                    if (item == NULL)
                    {
                        fprintf(stderr,
                                "USSR: Petersburg could not render list items\n");
                        petersburg_last_error = 1;
                        break;
                    }
                    if (!petersburg_item_at(widget, widget->scroll + row,
                                            item, item_size))
                    {
                        free(item);
                        break;
                    }
                    {
                        size_t item_index = (size_t)(widget->scroll + row);
                        int marked = item_index < widget->mark_count &&
                                     widget->marks[item_index];
                        if (marked)
                        {
                            /* Marked rows: amber band and text, kept
                             * distinct from the blue cursor band. */
                            glColor3f(0.36f, 0.27f, 0.08f);
                            petersburg_rect(widget->x + 2,
                                            widget->y + 2 + row * 18,
                                            widget->width - 4, 17);
                        }
                        if (widget->scroll + row == widget->selected)
                        {
                            if (petersburg_focus == widget)
                                glColor3f(0.18f, 0.37f, 0.62f);
                            else
                                glColor3f(0.12f, 0.22f, 0.34f);
                            petersburg_rect(widget->x + (marked ? 8 : 2),
                                            widget->y + 2 + row * 18,
                                            widget->width - (marked ? 10 : 4),
                                            17);
                        }
                        if (marked)
                        {
                            glColor3f(1.0f, 0.74f, 0.20f);
                            petersburg_rect(widget->x + 2,
                                            widget->y + 2 + row * 18, 4, 17);
                        }
                        petersburg_text(widget->x + 12,
                                        widget->y + 7 + row * 18,
                                        item,
                                        marked ? 1.0f : 0.92f,
                                        marked ? 0.80f : 0.94f,
                                        marked ? 0.30f : 0.98f,
                                        widget->width - 20);
                    }
                    free(item);
                }
            }
            break;
        case PETERSBURG_COMBOBOX:
            glColor3f(0.07f, 0.08f, 0.11f);
            petersburg_rect(widget->x, widget->y, widget->width,
                            widget->height);
            if (widget->text != NULL)
            {
                char item[256];
                petersburg_text(widget->x + 10, widget->y + 13,
                                petersburg_selected_item(widget, item,
                                                         sizeof(item)),
                                0.92f, 0.94f, 0.98f,
                                widget->width - 20);
            }
            petersburg_text(widget->x + widget->width - 16,
                            widget->y + 13, "v", 0.92f, 0.94f, 0.98f, 8);
            break;
        case PETERSBURG_IMAGE:
            if (widget->pixels != NULL && widget->image_width > 0 &&
                widget->image_height > 0)
            {
                glRasterPos2i(widget->x, widget->y);
                glPixelZoom(
                    (float)widget->width / widget->image_width,
                    -(float)widget->height / widget->image_height
                );
                glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                glDrawPixels(widget->image_width, widget->image_height,
                             GL_RGB, GL_UNSIGNED_BYTE, widget->pixels);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                glPixelZoom(1.0f, 1.0f);
            }
            break;
        case PETERSBURG_CANVAS:
            petersburg_render_canvas(widget, height);
            break;
        default:
            break;
        }
    }
    petersburg_render_tooltip(window);
    {
        petersburg_widget_t *menu = petersburg_open_menu(window);
        if (menu != NULL)
            petersburg_render_menu(menu);
    }
    glfwSwapBuffers(native);
}

static petersburg_widget_t *petersburg_window_for(GLFWwindow *native)
{
    return (petersburg_widget_t *)glfwGetWindowUserPointer(native);
}

#define PETERSBURG_MENU_ROW 22
#define PETERSBURG_MENU_SEP 9

/* item index of a menu (its items in text form): 1 when there is one */
static int petersburg_menu_item(const petersburg_widget_t *menu, int index,
                                char *buffer, size_t size)
{
    petersburg_widget_t view;
    memset(&view, 0, sizeof(view));
    view.text = menu->menu_items;
    return petersburg_item_at(&view, index, buffer, size);
}

/* the drop-down box below a menu's entry */
static void petersburg_menu_box(const petersburg_widget_t *menu, int *x,
                                int *y, int *w, int *h)
{
    int count = petersburg_item_count(menu->menu_items);
    int i;
    int widest = 0;
    int height = 8;
    char item[512];

    for (i = 0; i < count; ++i)
    {
        int n;
        if (!petersburg_menu_item(menu, i, item, sizeof(item)))
            continue;
        if (strcmp(item, "-") == 0)
        {
            height += PETERSBURG_MENU_SEP;
            continue;
        }
        n = (int)strlen(item);
        if (n > widest)
            widest = n;
        height += PETERSBURG_MENU_ROW;
    }
    *x = menu->x;
    *y = menu->y + menu->height + 2;
    *w = widest * 7 + 40;
    if (*w < 180)
        *w = 180;
    *h = height;
}

/* the item at (mx, my) of an open menu: its index, -1 for none or a line */
static int petersburg_menu_hit(const petersburg_widget_t *menu, double mx,
                               double my)
{
    int x, y, w, h, i, row;
    int count = petersburg_item_count(menu->menu_items);
    char item[512];

    petersburg_menu_box(menu, &x, &y, &w, &h);
    if (mx < x || mx >= x + w || my < y || my >= y + h)
        return -1;
    row = y + 4;
    for (i = 0; i < count; ++i)
    {
        int rh;
        if (!petersburg_menu_item(menu, i, item, sizeof(item)))
            continue;
        rh = strcmp(item, "-") == 0 ? PETERSBURG_MENU_SEP : PETERSBURG_MENU_ROW;
        if (my >= row && my < row + rh)
            return strcmp(item, "-") == 0 ? -1 : i;
        row += rh;
    }
    return -1;
}

/* the window a widget is in (a toolbar's entries are a level down) */
static long petersburg_window_of(const petersburg_widget_t *widget);

/* the menu open in window, or NULL */
static petersburg_widget_t *petersburg_open_menu(const petersburg_widget_t *window)
{
    petersburg_widget_t *w;
    if (window == NULL)
        return NULL;
    for (w = petersburg_widgets; w != NULL; w = w->next)
        if (w->type == PETERSBURG_MENU && w->checked &&
            petersburg_window_of(w) == window->id)
            return w;
    return NULL;
}

static void petersburg_menu_close(petersburg_widget_t *menu)
{
    if (menu != NULL)
    {
        menu->checked = 0;
        menu->selected = -1;
    }
}

/* the next item from index going dir (1 or -1), lines skipped */
static int petersburg_menu_step(const petersburg_widget_t *menu, int index,
                                int dir)
{
    int count = petersburg_item_count(menu->menu_items);
    int k;
    char item[512];
    for (k = 0; k < count; ++k)
    {
        index += dir;
        if (index < 0)
            index = count - 1;
        if (index >= count)
            index = 0;
        if (petersburg_menu_item(menu, index, item, sizeof(item)) &&
            strcmp(item, "-") != 0)
            return index;
    }
    return -1;
}

static void petersburg_render_menu(const petersburg_widget_t *menu)
{
    int x, y, w, h, i, row;
    int count = petersburg_item_count(menu->menu_items);
    char item[512];

    petersburg_menu_box(menu, &x, &y, &w, &h);
    glColor3f(0.04f, 0.05f, 0.07f);
    petersburg_rect(x + 3, y + 3, w, h);
    glColor3f(0.17f, 0.20f, 0.26f);
    petersburg_rect(x, y, w, h);
    row = y + 4;
    for (i = 0; i < count; ++i)
    {
        if (!petersburg_menu_item(menu, i, item, sizeof(item)))
            continue;
        if (strcmp(item, "-") == 0)
        {
            glColor3f(0.36f, 0.40f, 0.48f);
            petersburg_rect(x + 8, row + PETERSBURG_MENU_SEP / 2, w - 16, 1);
            row += PETERSBURG_MENU_SEP;
            continue;
        }
        if (i == menu->selected)
        {
            glColor3f(0.20f, 0.42f, 0.72f);
            petersburg_rect(x + 2, row, w - 4, PETERSBURG_MENU_ROW);
        }
        petersburg_text(x + 14, row + (PETERSBURG_MENU_ROW - 7) / 2, item,
                        0.95f, 0.96f, 0.98f, w - 28);
        row += PETERSBURG_MENU_ROW;
    }
}

static petersburg_widget_t *petersburg_find(long id);

static long petersburg_window_of(const petersburg_widget_t *widget)
{
    const petersburg_widget_t *w = widget;
    int depth = 0;
    while (w != NULL && w->type != PETERSBURG_WINDOW && depth < 8)
    {
        w = petersburg_find(w->parent_id);
        ++depth;
    }
    return w != NULL ? w->id : 0;
}

/* 1 when native is not the open modal window (its input is dropped) */
static int petersburg_input_blocked(GLFWwindow *native)
{
    petersburg_widget_t *window = petersburg_window_for(native);
    petersburg_widget_t *modal;

    if (petersburg_modal_id == 0 || window == NULL)
        return 0;
    modal = petersburg_find(petersburg_modal_id);
    if (modal == NULL || modal->native_window == NULL ||
        glfwWindowShouldClose(modal->native_window))
    {
        petersburg_modal_id = 0;
        return 0;
    }
    return window->id != petersburg_modal_id;
}

/* Translate a window-manager close into a request for applications
   that handle it. Destroy remains the unconditional close operation. */
static int petersburg_handle_close(petersburg_widget_t *window)
{
    GLFWwindow *native = window->native_window;
    int blocked;
    if (native == NULL || !glfwWindowShouldClose(native))
        return 0;
    blocked = petersburg_input_blocked(native);
    if ((window->close_callback && window->close_callback[0]) || blocked)
    {
        glfwSetWindowShouldClose(native, GLFW_FALSE);
        if (!blocked)
            petersburg_queue(window, window->close_callback, 0, 0, 0, 0);
        return 0;
    }
    return 1;
}

/* Publish the most recent motion once per event collection. */
static void petersburg_flush_motion(void)
{
    petersburg_widget_t *widget;
    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
        if (widget->motion_dirty)
        {
            int dirty = petersburg_dirty;
            widget->motion_dirty = 0;
            petersburg_queue(widget, widget->motion_callback, 2,
                             widget->motion_x, widget->motion_y, 0);
            /* Pointer delivery alone does not change retained pixels. */
            petersburg_dirty = dirty;
        }
}

/* The cursor moved: the canvas under it keeps the position for its
   "motion" callback, sent once per pump (so a fast mouse does not flood
   the scheduler); leaving a canvas sends -1, -1. A canvas may ask for the
   system cursor to be hidden over it (canvascursor). */
/* Apply a canvas cursor only to the window currently under it. */
static void petersburg_apply_cursor(petersburg_widget_t *window, GLFWwindow *native,
                                    int hide, int resize)
{
    int shape = hide ? 1 : resize ? 2 : 0;
    if (window->applied_cursor == shape)
        return;
    window->applied_cursor = shape;
#ifdef MOSCOW_GUI_SHIM_H
    glfwSetInputMode(native, GLFW_CURSOR, hide ? GLFW_CURSOR_HIDDEN :
                     resize ? GLFW_CURSOR_HRESIZE : GLFW_CURSOR_NORMAL);
#else
    if (resize && !hide && petersburg_hresize_cursor == NULL)
        petersburg_hresize_cursor = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
    glfwSetCursor(native, resize && !hide ? petersburg_hresize_cursor : NULL);
    glfwSetInputMode(native, GLFW_CURSOR, hide ? GLFW_CURSOR_HIDDEN : GLFW_CURSOR_NORMAL);
#endif
}

static void petersburg_cursor_pos(GLFWwindow *native, double x, double y)
{
    petersburg_widget_t *window = petersburg_window_for(native);
    petersburg_widget_t *widget;
    int logical_width;
    int logical_height;
    int framebuffer_width;
    int framebuffer_height;
    int hide = 0, resize = 0;

    if (window == NULL || petersburg_input_blocked(native))
        return;
    glfwGetWindowSize(native, &logical_width, &logical_height);
    glfwGetFramebufferSize(native, &framebuffer_width, &framebuffer_height);
    if (logical_width > 0 && logical_height > 0)
    {
        x *= (double)framebuffer_width / logical_width;
        y *= (double)framebuffer_height / logical_height;
    }
    if (petersburg_focus != NULL &&
        petersburg_dragging_textbox == petersburg_focus->id &&
        petersburg_focus->parent_id == window->id &&
        glfwGetMouseButton(native, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS)
    {
        petersburg_focus->text_caret = petersburg_textbox_hit(petersburg_focus, x);
        petersburg_dirty = 1;
    }
    petersburg_cursor_x = (int)x;
    petersburg_cursor_y = (int)y;
    if (petersburg_dragging_toolbar != 0 &&
        glfwGetMouseButton(native, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS)
    {
        petersburg_widget_t *dragged =
            petersburg_find(petersburg_dragging_toolbar);
        if (dragged != NULL)
        {
            dragged->toolbar_drag_x =
                (int)x - dragged->toolbar_drag_offset_x;
            dragged->toolbar_drag_y =
                (int)y - dragged->toolbar_drag_offset_y;
            petersburg_dirty = 1;
        }
    }
    {
        long hovered = 0;
        for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
        {
            petersburg_widget_t *parent;
            if (widget->type != PETERSBURG_BUTTON || widget->hint == NULL)
                continue;
            parent = petersburg_find(widget->parent_id);
            if (parent == NULL || parent->type != PETERSBURG_TOOLBAR ||
                !parent->visible ||
                petersburg_window_of(parent) != window->id)
                continue;
            if (x >= widget->x && x < widget->x + widget->width &&
                y >= widget->y && y < widget->y + widget->height)
            {
                hovered = widget->id;
                break;
            }
        }
        if (hovered != petersburg_hovered_button ||
            petersburg_hovered_window != window->id)
            petersburg_dirty = 1;
        petersburg_hovered_button = hovered;
        petersburg_hovered_window = window->id;
    }
    {
        petersburg_widget_t *menu = petersburg_open_menu(window);
        if (menu != NULL)
        {
            int index = petersburg_menu_hit(menu, x, y);
            if (index != menu->selected)
            {
                menu->selected = index;
                petersburg_dirty = 1;
            }
        }
    }
    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
    {
        int inside;
        if (widget->parent_id != window->id ||
            widget->type != PETERSBURG_CANVAS)
            continue;
        inside = x >= widget->x && x < widget->x + widget->width &&
                 y >= widget->y && y < widget->y + widget->height;
        if (inside && widget->hide_cursor)
            hide = 1;
        if (inside && widget->resize_cursor)
            resize = 1;
        if (widget->motion_callback == NULL)
            continue;
        if (inside)
        {
            widget->motion_x = (int)(x - widget->x);
            widget->motion_y = (int)(y - widget->y);
            widget->motion_dirty = 1;
            widget->motion_inside = 1;
        }
        else if (widget->motion_inside)
        {
            widget->motion_x = -1;
            widget->motion_y = -1;
            widget->motion_dirty = 1;
            widget->motion_inside = 0;
        }
    }
    petersburg_apply_cursor(window, native, hide, resize);
}

/* an expose or a resize: the window is drawn again */
static void petersburg_window_refresh(GLFWwindow *native)
{
    (void)native;
    petersburg_dirty = 1;
}

static void petersburg_framebuffer_size(GLFWwindow *native, int width,
                                        int height)
{
    (void)native;
    (void)width;
    (void)height;
    petersburg_dirty = 1;
}

static void petersburg_mouse_button(GLFWwindow *native, int button,
                                    int action, int modifiers)
{
    petersburg_widget_t *window = petersburg_window_for(native);
    petersburg_widget_t *widget;
    double mouse_x;
    double mouse_y;
    petersburg_dirty = 1;
    if (action == GLFW_RELEASE && button == GLFW_MOUSE_BUTTON_LEFT)
    {
        petersburg_widget_t *dragged =
            petersburg_find(petersburg_dragging_toolbar);
        if (dragged != NULL)
        {
            petersburg_widget_t *ordered[256];
            petersburg_widget_t *candidate;
            size_t count = 0;
            size_t i;
            int movable_count = 0;
            int target_row = dragged->toolbar_row;
            petersburg_widget_t *nearest = NULL;
            double nearest_distance = 0.0;
            double drop_x, drop_y;

            glfwGetCursorPos(native, &drop_x, &drop_y);
            {
                int lw, lh, fw, fh;
                glfwGetWindowSize(native, &lw, &lh);
                glfwGetFramebufferSize(native, &fw, &fh);
                if (lw > 0 && lh > 0)
                {
                    drop_x *= (double)fw / lw;
                    drop_y *= (double)fh / lh;
                }
            }
            dragged->toolbar_drag_x =
                (int)drop_x - dragged->toolbar_drag_offset_x;
            dragged->toolbar_drag_y =
                (int)drop_y - dragged->toolbar_drag_offset_y;
            dragged->x = dragged->toolbar_drag_x;
            dragged->y = dragged->toolbar_drag_y;
            for (candidate = petersburg_widgets; candidate != NULL;
                 candidate = candidate->next)
                if (candidate->parent_id == dragged->parent_id &&
                    candidate->type == PETERSBURG_TOOLBAR &&
                    count < sizeof(ordered) / sizeof(ordered[0]))
                {
                    ordered[count++] = candidate;
                    if (candidate->movable)
                        ++movable_count;
                    if (candidate != dragged && candidate->movable &&
                        candidate->visible)
                    {
                        double center_y =
                            candidate->toolbar_row_y + candidate->height / 2;
                        double distance = drop_y - center_y;
                        if (distance < 0.0)
                            distance = -distance;
                        if (nearest == NULL || distance < nearest_distance)
                        {
                            nearest = candidate;
                            nearest_distance = distance;
                        }
                    }
                }
            if (nearest != NULL)
            {
                double center_y =
                    nearest->toolbar_row_y + nearest->height / 2;
                if (drop_y < center_y - nearest->height / 2)
                    target_row = nearest->toolbar_row - 1;
                else if (drop_y > center_y + nearest->height / 2)
                    target_row = nearest->toolbar_row + 1;
                else
                    target_row = nearest->toolbar_row;
            }
            else
            {
                double center_y =
                    dragged->toolbar_row_y + dragged->height / 2;
                if (drop_y < center_y - dragged->height / 2)
                    --target_row;
                else if (drop_y > center_y + dragged->height / 2)
                    ++target_row;
            }
            if (target_row < 0)
                target_row = 0;
            if (target_row >= movable_count)
                target_row = movable_count - 1;
            dragged->toolbar_row = target_row;
            for (i = 1; i < count; ++i)
            {
                petersburg_widget_t *value = ordered[i];
                size_t j = i;
                while (j > 0)
                {
                    petersburg_widget_t *previous = ordered[j - 1];
                    int move_previous = 0;
                    if (previous->movable != value->movable)
                        move_previous = previous->movable;
                    else if (previous->movable)
                    {
                        if (previous->toolbar_row != value->toolbar_row)
                            move_previous =
                                previous->toolbar_row > value->toolbar_row;
                        else if (previous->visible != value->visible)
                            move_previous = !previous->visible;
                        else if (previous->visible)
                            move_previous =
                                previous->x + previous->width / 2 >
                                    value->x + value->width / 2 ||
                                (previous->x + previous->width / 2 ==
                                     value->x + value->width / 2 &&
                                 previous->toolbar_order >
                                     value->toolbar_order);
                        else
                            move_previous =
                                previous->toolbar_order > value->toolbar_order;
                    }
                    else
                        move_previous =
                            previous->toolbar_order > value->toolbar_order;
                    if (!move_previous)
                        break;
                    ordered[j] = ordered[j - 1];
                    --j;
                }
                ordered[j] = value;
            }
            for (i = 0; i < count; ++i)
                ordered[i]->toolbar_order = (int)i;
            dragged->toolbar_dragging = 0;
        }
        petersburg_dragging_textbox = 0;
        petersburg_dragging_toolbar = 0;
        return;
    }
    if (petersburg_input_blocked(native))
    {
        petersburg_widget_t *modal = petersburg_find(petersburg_modal_id);
        if (action == GLFW_PRESS && modal != NULL)
            glfwFocusWindow(modal->native_window);
        return;
    }

    if (window == NULL || action != GLFW_PRESS ||
        (button != GLFW_MOUSE_BUTTON_LEFT &&
         button != GLFW_MOUSE_BUTTON_RIGHT &&
         button != GLFW_MOUSE_BUTTON_MIDDLE))
        return;
    glfwGetCursorPos(native, &mouse_x, &mouse_y);
    {
        int logical_width;
        int logical_height;
        int framebuffer_width;
        int framebuffer_height;
        glfwGetWindowSize(native, &logical_width, &logical_height);
        glfwGetFramebufferSize(native, &framebuffer_width, &framebuffer_height);
        if (logical_width > 0 && logical_height > 0)
        {
            mouse_x *= (double)framebuffer_width / logical_width;
            mouse_y *= (double)framebuffer_height / logical_height;
        }
    }
    {
        /* an open menu: a click on an item picks it; any other click
           closes the menu and does nothing else */
        petersburg_widget_t *menu = petersburg_open_menu(window);
        if (menu != NULL)
        {
            int index = petersburg_menu_hit(menu, mouse_x, mouse_y);
            int x, y, w, h;
            petersburg_menu_box(menu, &x, &y, &w, &h);
            if (index >= 0 || mouse_x < x || mouse_x >= x + w ||
                mouse_y < y || mouse_y >= y + h)
            {
                petersburg_menu_close(menu);
                if (index >= 0)
                    petersburg_queue(menu, menu->select_callback, 1, index, 0, 0);
            }
            return;
        }
    }
    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
    {
        if (widget->parent_id != window->id ||
            (widget->type == PETERSBURG_TOOLBAR && !widget->visible) ||
            mouse_x < widget->x || mouse_x >= widget->x + widget->width ||
            mouse_y < widget->y || mouse_y >= widget->y + widget->height)
            continue;
        if (button != GLFW_MOUSE_BUTTON_LEFT)
        {
            if (widget->type == PETERSBURG_CANVAS)
                petersburg_queue(widget, button == GLFW_MOUSE_BUTTON_RIGHT ?
                                 widget->menu_callback : widget->middle_callback, 2,
                                 (long)(mouse_x - widget->x),
                                 (long)(mouse_y - widget->y), 0);
            return;
        }
        petersburg_widget_t *previous_focus = petersburg_focus;
        petersburg_focus = widget->type == PETERSBURG_TEXTBOX ||
                          widget->type == PETERSBURG_LIST ? widget : NULL;
        if (widget->type == PETERSBURG_CHECKBOX)
        {
            widget->checked = !widget->checked;
            petersburg_queue_event(widget, 1);
        }
        else if (widget->type == PETERSBURG_TEXTBOX)
        {
            if (widget->multiline || widget->masked)
                widget->text_anchor = widget->text_caret = strlen(widget->text);
            else
            {
                widget->text_caret = petersburg_textbox_hit(widget, mouse_x);
                if (previous_focus != widget || !(modifiers & GLFW_MOD_SHIFT))
                    widget->text_anchor = widget->text_caret;
                petersburg_dragging_textbox = widget->id;
            }
        }
        else if (widget->type == PETERSBURG_LIST ||
                 widget->type == PETERSBURG_COMBOBOX)
        {
            int item_count = petersburg_item_count(widget->text);
            if (item_count > 0)
            {
                if (widget->type == PETERSBURG_LIST)
                {
                    int row = (int)(mouse_y - widget->y - 2) / 18;
                    if (row < 0)
                        row = 0;
                    if (widget->scroll + row >= item_count)
                    {
                        petersburg_queue_event(widget, 1);
                        return;
                    }
                    widget->selected = widget->scroll + row;
                    if (widget->selected < 0)
                        widget->selected = 0;
                    if (widget->selected >= item_count)
                        widget->selected = item_count - 1;
                    /* a second press on the same row soon after the
                       first: "change" and then "double" with the row */
                    if (button == GLFW_MOUSE_BUTTON_LEFT)
                    {
                        double now = glfwGetTime();
                        if (petersburg_last_press_id == widget->id &&
                            petersburg_last_press_x == widget->selected &&
                            now - petersburg_last_press_time <=
                                PETERSBURG_DOUBLE_SECONDS)
                        {
                            petersburg_queue_event(widget, 1);
                            petersburg_queue(widget, widget->double_callback,
                                             1, widget->selected, 0, 0);
                            petersburg_last_press_time = -10.0;
                            return;
                        }
                        petersburg_last_press_id = widget->id;
                        petersburg_last_press_time = now;
                        petersburg_last_press_x = widget->selected;
                        petersburg_last_press_y = -1;
                    }
                }
                else
                    widget->selected =
                        (widget->selected + 1) % item_count;
                if (widget->selected >= item_count)
                    widget->selected = item_count - 1;
            }
            petersburg_queue_event(widget, 1);
        }
        else if (widget->type == PETERSBURG_TOOLBAR)
        {
            petersburg_widget_t *child;
            if (button == GLFW_MOUSE_BUTTON_LEFT && widget->movable &&
                mouse_x < widget->x + 16)
            {
                petersburg_dragging_toolbar = widget->id;
                widget->toolbar_dragging = 1;
                widget->toolbar_drag_x = (int)mouse_x;
                widget->toolbar_drag_y = (int)mouse_y;
                widget->toolbar_drag_offset_x =
                    (int)mouse_x - widget->x;
                widget->toolbar_drag_offset_y =
                    (int)mouse_y - widget->y;
                return;
            }
            for (child = petersburg_widgets; child != NULL; child = child->next)
                if (child->parent_id == widget->id &&
                    mouse_x >= child->x && mouse_x < child->x + child->width &&
                    mouse_y >= child->y && mouse_y < child->y + child->height)
                {
                    if (child->type == PETERSBURG_MENU)
                    {
                        /* a menu entry drops its list down */
                        child->checked = 1;
                        child->selected = -1;
                    }
                    else if (strcmp(child->text, "|") != 0)
                        petersburg_queue_event(child, 0);
                    break;
                }
        }
        else if (widget->type == PETERSBURG_CANVAS)
            petersburg_canvas_press(widget,
                                    (int)(mouse_x - widget->x),
                                    (int)(mouse_y - widget->y),
                                    glfwGetTime());
        else if (widget->type == PETERSBURG_IMAGE)
        {
            int local_x = (int)((mouse_x - widget->x) *
                                widget->image_width / widget->width);
            int local_y = (int)((mouse_y - widget->y) *
                                widget->image_height / widget->height);
            petersburg_queue_pointer(widget, local_x, local_y);
        }
        else
            petersburg_queue_event(widget, 0);
        return;
    }
    petersburg_focus = NULL;
}

static void petersburg_textbox_replace(petersburg_widget_t *widget,
                                       size_t start, size_t end,
                                       const char *insert, size_t length)
{
    size_t old_length = strlen(widget->text);
    size_t remaining = old_length - (end - start);
    char *text = widget->text;

    if ((start == end && length == 0) || length > SIZE_MAX - remaining - 1)
        return;
    if (remaining + length > old_length)
    {
        text = realloc(widget->text, remaining + length + 1);
        if (text == NULL)
        {
            fprintf(stderr, "USSR: Petersburg could not grow text-box content\n");
            petersburg_last_error = 1;
            return;
        }
    }
    memmove(text + start + length, text + end, old_length - end + 1);
    if (length > 0)
        memcpy(text + start, insert, length);
    widget->text = text;
    widget->text_anchor = widget->text_caret = start + length;
    petersburg_queue_event(widget, 1);
}

static void petersburg_textbox_insert(petersburg_widget_t *widget,
                                      const char *text, size_t length)
{
    size_t start, end;
    petersburg_textbox_selection(widget, &start, &end);
    petersburg_textbox_replace(widget, start, end, text, length);
}

static int petersburg_clipboard_write(GLFWwindow *window, const char *text)
{
#ifdef MOSCOW_GUI_SHIM_H
    (void)window;
    return desktop_clip_write("text", text, text);
#else
    glfwGetError(NULL);
    glfwSetClipboardString(window, text);
    return glfwGetError(NULL) == GLFW_NO_ERROR ? 0 : 1;
#endif
}

static const char *petersburg_clipboard_read(GLFWwindow *window)
{
#ifdef MOSCOW_GUI_SHIM_H
    (void)window;
    return desktop_clip_read("text");
#else
    return glfwGetClipboardString(window);
#endif
}

static void petersburg_character(GLFWwindow *native, unsigned int codepoint)
{
    char encoded[5] = {0, 0, 0, 0, 0};
    size_t length = 1;
    petersburg_widget_t *window = petersburg_window_for(native);
    petersburg_dirty = 1;
    if (petersburg_input_blocked(native))
    {
        return;
    }

    /* typed text for the window, any script (Cyrillic too) */
    if (window != NULL && codepoint >= 32 && codepoint != 127 &&
        codepoint <= 0x10FFFF)
        petersburg_queue(window, window->char_callback, 1, (long)codepoint,
                         0, 0);
    /* only a text box takes the characters (a list's text is its items) */
    if (petersburg_focus == NULL || codepoint < 32 || codepoint == 127 ||
        codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint <= 0xDFFF) ||
        petersburg_focus->type != PETERSBURG_TEXTBOX ||
        window == NULL || petersburg_focus->parent_id != window->id)
        return;
    if (codepoint < 0x80)
        encoded[0] = (char)codepoint;
    else
    {
        length = codepoint < 0x800 ? 2 : codepoint < 0x10000 ? 3 : 4;
        for (size_t i = length - 1; i > 0; --i)
        {
            encoded[i] = (char)(0x80 | (codepoint & 0x3F));
            codepoint >>= 6;
        }
        encoded[0] = (char)((0xFFu << (8 - length)) | codepoint);
    }
    petersburg_textbox_insert(petersburg_focus, encoded, length);
}

static void petersburg_key(GLFWwindow *native, int key, int scancode,
                           int action, int modifiers)
{
    petersburg_widget_t *window = petersburg_window_for(native);
    (void)scancode;
    petersburg_dirty = 1;
    if (petersburg_input_blocked(native))
    {
        return;
    }
    {
        petersburg_widget_t *menu = petersburg_open_menu(petersburg_window_for(native));
        if (menu != NULL && action != GLFW_RELEASE)
        {
            if (key == GLFW_KEY_ESCAPE)
                petersburg_menu_close(menu);
            else if (key == GLFW_KEY_DOWN || key == GLFW_KEY_UP)
                menu->selected = petersburg_menu_step(menu, menu->selected,
                                                      key == GLFW_KEY_DOWN ? 1 : -1);
            else if ((key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) &&
                     menu->selected >= 0)
            {
                int index = menu->selected;
                petersburg_menu_close(menu);
                petersburg_queue(menu, menu->select_callback, 1, index, 0, 0);
            }
            return;
        }
    }

    if (action == GLFW_RELEASE)
    {
        if (window != NULL)
            petersburg_queue(window, window->keyup_callback, 1, key, 0, 0);
        return;
    }
    if (action != GLFW_PRESS && action != GLFW_REPEAT)
        return;
    /* Send presses and repeat events to the window's key handler. */
    petersburg_queue_key(window, key);
    if (petersburg_focus == NULL)
        return;
    if (petersburg_focus->type == PETERSBURG_LIST)
    {
        int count = petersburg_item_count(petersburg_focus->text);
        if (key == GLFW_KEY_UP && petersburg_focus->selected > 0)
            --petersburg_focus->selected;
        else if (key == GLFW_KEY_DOWN &&
                 petersburg_focus->selected + 1 < count)
            ++petersburg_focus->selected;
        else
            return;
        petersburg_queue_event(petersburg_focus, 1);
        return;
    }
    if (petersburg_focus->type != PETERSBURG_TEXTBOX || window == NULL ||
        petersburg_focus->parent_id != window->id)
        return;
    petersburg_widget_t *textbox = petersburg_focus;
    size_t start, end;
    petersburg_textbox_selection(textbox, &start, &end);
    if (modifiers & GLFW_MOD_CONTROL)
    {
        if (action != GLFW_PRESS)
            return;
        if (key == 'A')
        {
            textbox->text_anchor = 0;
            textbox->text_caret = strlen(textbox->text);
        }
        else if ((key == 'C' || key == 'X') && !textbox->masked && start < end)
        {
            char *copy = malloc(end - start + 1);
            if (copy != NULL)
            {
                memcpy(copy, textbox->text + start, end - start);
                copy[end - start] = '\0';
                if (petersburg_clipboard_write(native, copy) == 0 && key == 'X')
                    petersburg_textbox_replace(textbox, start, end, "", 0);
                free(copy);
            }
        }
        else if (key == 'V')
        {
            const char *paste = petersburg_clipboard_read(native);
            if (paste != NULL && *paste != '\0')
            {
                size_t count = 0;
                while (paste[count] && (textbox->multiline ||
                       (paste[count] != '\r' && paste[count] != '\n')))
                    ++count;
                if (count > 0)
                    petersburg_textbox_insert(textbox, paste, count);
            }
        }
        return;
    }
    if (key == GLFW_KEY_BACKSPACE || key == GLFW_KEY_DELETE)
    {
        if (start == end)
        {
            if (key == GLFW_KEY_BACKSPACE)
                start = petersburg_textbox_prev(textbox->text, start);
            else
                end = petersburg_textbox_next(textbox->text, end);
        }
        petersburg_textbox_replace(textbox, start, end, "", 0);
        return;
    }
    if (textbox->multiline && action == GLFW_PRESS &&
        (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER))
    {
        petersburg_textbox_insert(textbox, "\n", 1);
        return;
    }
    if (textbox->multiline || textbox->masked)
        return;

    int extend = (modifiers & GLFW_MOD_SHIFT) != 0;
    if (key == GLFW_KEY_HOME)
        textbox->text_caret = 0;
    else if (key == GLFW_KEY_END)
        textbox->text_caret = strlen(textbox->text);
    else if (key == GLFW_KEY_LEFT)
        textbox->text_caret = !extend && start != end ? start :
            petersburg_textbox_prev(textbox->text, textbox->text_caret);
    else if (key == GLFW_KEY_RIGHT)
        textbox->text_caret = !extend && start != end ? end :
            petersburg_textbox_next(textbox->text, textbox->text_caret);
    else
        return;
    if (!extend)
        textbox->text_anchor = textbox->text_caret;
}

static void petersburg_window_focus(GLFWwindow *native, int focused)
{
    petersburg_widget_t *window = petersburg_window_for(native);
    petersburg_dirty = 1;

    if (!focused)
        petersburg_dragging_textbox = 0;
    if (window != NULL)
        petersburg_queue(window, window->focus_callback, 1,
                         focused ? 1 : 0, 0, 0);
}

/* Wheel input goes to the canvas under the cursor as (x, y, +1/-1). */
static void petersburg_scroll(GLFWwindow *native, double x_offset,
                              double y_offset)
{
    petersburg_widget_t *window = petersburg_window_for(native);
    petersburg_widget_t *widget;
    double mouse_x;
    double mouse_y;
    int logical_width;
    int logical_height;
    int framebuffer_width;
    int framebuffer_height;
    (void)x_offset;
    petersburg_dirty = 1;
    if (petersburg_input_blocked(native))
    {
        return;
    }

    if (window == NULL || y_offset == 0.0)
        return;
    glfwGetCursorPos(native, &mouse_x, &mouse_y);
    glfwGetWindowSize(native, &logical_width, &logical_height);
    glfwGetFramebufferSize(native, &framebuffer_width, &framebuffer_height);
    if (logical_width > 0 && logical_height > 0)
    {
        mouse_x *= (double)framebuffer_width / logical_width;
        mouse_y *= (double)framebuffer_height / logical_height;
    }
    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
    {
        if (widget->parent_id != window->id ||
            widget->type != PETERSBURG_CANVAS ||
            mouse_x < widget->x || mouse_x >= widget->x + widget->width ||
            mouse_y < widget->y || mouse_y >= widget->y + widget->height)
            continue;
        petersburg_queue(widget, widget->wheel_callback, 3,
                         (long)(mouse_x - widget->x),
                         (long)(mouse_y - widget->y),
                         y_offset > 0.0 ? 1 : -1);
        return;
    }
}

static int petersburg_ppm_token(
    FILE *file,
    char *token,
    size_t token_capacity
)
{
    int character;
    size_t length = 0;

    for (;;)
    {
        character = fgetc(file);
        if (character == EOF)
            return 0;
        if (character == '#')
        {
            do
                character = fgetc(file);
            while (character != EOF && character != '\n');
            if (character == EOF)
                return 0;
        }
        else if (!isspace((unsigned char)character))
            break;
    }

    while (character != EOF && !isspace((unsigned char)character))
    {
        if (length + 1 >= token_capacity)
            return 0;
        token[length++] = (char)character;
        character = fgetc(file);
    }
    if (character == EOF || length == 0)
        return 0;
    if (character == '\r')
    {
        int next = fgetc(file);
        if (next != '\n' && next != EOF)
            ungetc(next, file);
    }
    token[length] = '\0';
    return 1;
}

static int petersburg_ppm_integer(FILE *file, int *out)
{
    char token[32];
    char *end;
    long value;

    if (!petersburg_ppm_token(file, token, sizeof(token)))
        return 0;
    errno = 0;
    value = strtol(token, &end, 10);
    if (errno == ERANGE || end == token || *end != '\0' ||
        value <= 0 || value > INT_MAX)
        return 0;
    *out = (int)value;
    return 1;
}

static int petersburg_read_ppm(petersburg_widget_t *widget, const char *path)
{
    FILE *file = fopen(path, "rb");
    char magic[8];
    int max_value = 0;
    size_t pixels;

    if (file == NULL)
    {
        fprintf(stderr, "USSR: Petersburg cannot open image '%s'\n", path);
        return 0;
    }
    if (!petersburg_ppm_token(file, magic, sizeof(magic)) ||
        strcmp(magic, "P6") != 0 ||
        !petersburg_ppm_integer(file, &widget->image_width) ||
        !petersburg_ppm_integer(file, &widget->image_height) ||
        !petersburg_ppm_integer(file, &max_value) || max_value != 255 ||
        (size_t)widget->image_width >
            SIZE_MAX / (size_t)widget->image_height / 3)
    {
        fprintf(stderr, "USSR: Petersburg expects a valid P6 PPM image\n");
        fclose(file);
        return 0;
    }
    pixels = (size_t)widget->image_width * widget->image_height * 3;
    widget->pixels = malloc(pixels);
    if (widget->pixels == NULL || fread(widget->pixels, 1, pixels, file) != pixels)
    {
        free(widget->pixels);
        widget->pixels = NULL;
        fclose(file);
        fprintf(stderr, "USSR: Petersburg could not read image pixels\n");
        return 0;
    }
    fclose(file);
    return 1;
}

static void petersburg_canvas_reset(petersburg_widget_t *canvas)
{
    size_t index;

    for (index = 0; index < canvas->shape_count; ++index)
        free(canvas->shapes[index].text);
    canvas->shape_count = 0;
    canvas->keep_count = 0;
    canvas->pen_width = 0.0;
}

static int petersburg_color_value(const ussr_value_t *values, size_t index,
                                  unsigned long *color);

/* Appends a shape (its text, if any, already owned by the shape). */
static int petersburg_shape_push(petersburg_widget_t *canvas,
                                 const petersburg_shape_t *shape)
{
    if (canvas->shape_count >= PETERSBURG_MAX_SHAPES)
    {
        fprintf(stderr, "USSR: Petersburg canvas holds at most %d shapes\n",
                PETERSBURG_MAX_SHAPES);
        return -1;
    }
    if (canvas->shape_count == canvas->shape_capacity)
    {
        size_t capacity = canvas->shape_capacity == 0
                              ? 64 : canvas->shape_capacity * 2;
        petersburg_shape_t *grown = realloc(canvas->shapes,
                                            capacity * sizeof(*grown));
        if (grown == NULL)
        {
            fprintf(stderr, "USSR: Petersburg could not grow a canvas\n");
            return -1;
        }
        canvas->shapes = grown;
        canvas->shape_capacity = capacity;
    }
    canvas->shapes[canvas->shape_count] = *shape;
    if (shape->kind == PETERSBURG_SHAPE_LINE ||
        shape->kind == PETERSBURG_SHAPE_CIRCLE ||
        shape->kind == PETERSBURG_SHAPE_ARC)
        canvas->shapes[canvas->shape_count].width = canvas->pen_width;
    ++canvas->shape_count;
    return 0;
}

/* canvasdash: a dashed line as line shapes, dash and gap pixels long;
   canvasdashcircle: a dashed circle as arcs of about dash pixels. */
static int petersburg_canvas_dash(const char *name, const ussr_value_t *values,
                                  size_t value_count, int circle,
                                  ussr_value_t *out)
{
    petersburg_widget_t *canvas;
    petersburg_shape_t shape;
    double v[6];
    long id;
    size_t numbers = circle ? 3 : 4;
    size_t index;
    double dash;
    double gap;

    if (!petersburg_arity(name, value_count, 1 + numbers + 3) ||
        !petersburg_expect_integer(values, 0, &id) ||
        (canvas = petersburg_find(id)) == NULL ||
        canvas->type != PETERSBURG_CANVAS)
    {
        fprintf(stderr, "USSR: %s expects a canvas handle\n", name);
        return -1;
    }
    for (index = 0; index < numbers; ++index)
        if (!petersburg_expect_number(values, 1 + index, &v[index]))
        {
            fprintf(stderr, "USSR: %s expects finite numbers\n", name);
            return -1;
        }
    memset(&shape, 0, sizeof(shape));
    if (!petersburg_color_value(values, 1 + numbers, &shape.color) ||
        !petersburg_expect_number(values, 2 + numbers, &dash) ||
        !petersburg_expect_number(values, 3 + numbers, &gap) ||
        dash <= 0.0 || gap < 0.0)
    {
        fprintf(stderr, "USSR: %s expects a color, then dash > 0 and gap >= 0\n", name);
        return -1;
    }
    if (!circle)
    {
        double dx = v[2] - v[0];
        double dy = v[3] - v[1];
        double length = sqrt(dx * dx + dy * dy);
        double d;
        shape.kind = PETERSBURG_SHAPE_LINE;
        if (length > 0.0)
        {
            double ux = dx / length;
            double uy = dy / length;
            for (d = 0.0; d < length; d += dash + gap)
            {
                double e = d + dash < length ? d + dash : length;
                shape.v[0] = v[0] + ux * d;
                shape.v[1] = v[1] + uy * d;
                shape.v[2] = v[0] + ux * e;
                shape.v[3] = v[1] + uy * e;
                if (petersburg_shape_push(canvas, &shape) != 0)
                    return -1;
            }
        }
    }
    else if (v[2] > 0.0)
    {
        double circumference = 2.0 * 3.14159265358979 * v[2];
        long count = (long)(circumference / (dash + gap));
        long i;
        shape.kind = PETERSBURG_SHAPE_ARC;
        shape.v[0] = v[0];
        shape.v[1] = v[1];
        shape.v[2] = v[2];
        if (count < 8)
        {
            shape.kind = PETERSBURG_SHAPE_CIRCLE;
            if (petersburg_shape_push(canvas, &shape) != 0)
                return -1;
        }
        else
        {
            double step;
            double on;
            if (count > 2000)
                count = 2000;
            step = 360.0 / (double)count;
            on = step * dash / (dash + gap);
            for (i = 0; i < count; ++i)
            {
                shape.v[3] = step * (double)i;
                shape.v[4] = step * (double)i + on;
                if (petersburg_shape_push(canvas, &shape) != 0)
                    return -1;
            }
        }
    }
    *out = ussr_integer(0);
    return 1;
}

static void petersburg_bitmap_clear(petersburg_widget_t *canvas)
{
    petersburg_widget_t *window;
    if (canvas->bitmaps == NULL)
        return;

    window = petersburg_find(petersburg_window_of(canvas));
    if (window != NULL && window->native_window != NULL)
        glfwMakeContextCurrent(window->native_window);
    while (canvas->bitmaps != NULL)
    {
        petersburg_bitmap_t *bitmap = canvas->bitmaps;
        canvas->bitmaps = bitmap->next;
        if (window != NULL && window->native_window != NULL)
            glDeleteTextures(1, &bitmap->texture);
        free(bitmap);
    }
    canvas->bitmap_pixels = 0;
}

/* Returns a printable handle and intrinsic dimensions for the script bridge.
 * Invalid or oversized images return null so alt text can show. */
static int petersburg_bitmap_open(long id, const unsigned char *data,
                                   size_t size, ussr_value_t *out)
{
    petersburg_widget_t *canvas = petersburg_find(id);
    petersburg_widget_t *window;
    petersburg_bitmap_t *bitmap;
    unsigned char *pixels;
    int width, height;
    size_t count;
    char info[64];

    out->type = USSR_NULL;
    if (canvas == NULL || canvas->type != PETERSBURG_CANVAS ||
        data == NULL || size == 0 || size > 4 * 1024 * 1024)
        return 1;
    window = petersburg_find(petersburg_window_of(canvas));
    if (window == NULL || window->native_window == NULL ||
        !stbi_info_from_memory(data, (int)size, &width, &height, NULL))
        return 1;
    count = (size_t)width * (size_t)height;
    if (width <= 0 || height <= 0 || width > STBI_MAX_DIMENSIONS ||
        height > STBI_MAX_DIMENSIONS || count > 4 * 1024 * 1024 ||
        canvas->bitmap_pixels + count > 8 * 1024 * 1024)
        return 1;

    pixels = stbi_load_from_memory(data, (int)size, &width, &height, NULL, STBI_rgb_alpha);
    if (pixels == NULL)
        return 1;
    bitmap = calloc(1, sizeof(*bitmap));
    if (bitmap == NULL)
    {
        stbi_image_free(pixels);
        return 1;
    }
    glfwMakeContextCurrent(window->native_window);
    glGenTextures(1, &bitmap->texture);
    if (bitmap->texture == 0)
    {
        stbi_image_free(pixels);
        free(bitmap);
        return 1;
    }
    glBindTexture(GL_TEXTURE_2D, bitmap->texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    stbi_image_free(pixels);

    bitmap->next = canvas->bitmaps;
    canvas->bitmaps = bitmap;
    canvas->bitmap_pixels += count;
    snprintf(info, sizeof(info), "%ld %d %d", (long)bitmap->texture, width, height);
    *out = ussr_string(info);
    return 1;
}

static void petersburg_free_widget(petersburg_widget_t *widget)
{
    if (widget->native_window != NULL)
    {
        petersburg_glyphs_forget(widget->native_window);
        glfwSetWindowUserPointer(widget->native_window, NULL);
        glfwDestroyWindow(widget->native_window);
    }
    petersburg_canvas_reset(widget);
    petersburg_bitmap_clear(widget);
    free(widget->shapes);
    free(widget->marks);
    free(widget->pixels);
    free(widget->text);
    free(widget->click_callback);
    free(widget->change_callback);
    free(widget->key_callback);
    free(widget->keyup_callback);
    free(widget->focus_callback);
    free(widget->close_callback);
    free(widget->wheel_callback);
    free(widget->menu_callback);
    free(widget->middle_callback);
    free(widget->double_callback);
    free(widget->char_callback);
    free(widget->motion_callback);
    free(widget->menu_items);
    free(widget->select_callback);
    free(widget->icon);
    free(widget->hint);
    free(widget);
}

static void petersburg_discard_events(long widget_id)
{
    petersburg_event_t pending[sizeof(petersburg_events) /
                               sizeof(petersburg_events[0])];
    size_t keep = 0;
    size_t i;

    for (i = 0; i < petersburg_event_count; ++i)
    {
        petersburg_event_t *event = &petersburg_events[
            (petersburg_event_head + i) %
            (sizeof(petersburg_events) / sizeof(petersburg_events[0]))
        ];
        if (event->widget_id != widget_id)
            pending[keep++] = *event;
    }
    memcpy(petersburg_events, pending, keep * sizeof(*pending));
    petersburg_event_head = 0;
    petersburg_event_count = keep;
}

static int petersburg_destroy(long id)
{
    petersburg_widget_t **link = &petersburg_widgets;
    petersburg_widget_t *target = petersburg_find(id);
    int is_window;
    long target_id;

    if (target == NULL)
        return 0;
    /* Containers first drop their toolbars, whose buttons are grandchildren
     * of the window. */
    if (target->type == PETERSBURG_WINDOW)
    {
        petersburg_widget_t *child = petersburg_widgets;
        while (child != NULL)
        {
            if (child->parent_id == target->id &&
                child->type == PETERSBURG_TOOLBAR)
            {
                (void)petersburg_destroy(child->id);
                child = petersburg_widgets;
                continue;
            }
            child = child->next;
        }
    }
    is_window = target->type == PETERSBURG_WINDOW ||
                target->type == PETERSBURG_TOOLBAR;
    /* target is freed inside the loop while its children are still being
     * looked for: compare against a copy of its id. */
    target_id = target->id;
    while (*link != NULL)
    {
        petersburg_widget_t *widget = *link;
        if (widget->id == target_id ||
            (is_window && widget->parent_id == target_id))
        {
            *link = widget->next;
            petersburg_discard_events(widget->id);
            if (petersburg_focus == widget)
                petersburg_focus = NULL;
            petersburg_free_widget(widget);
            if (!is_window)
                break;
        }
        else
            link = &widget->next;
    }
    return 1;
}

static int petersburg_create_widget(
    const char *name,
    petersburg_type_t type,
    const ussr_value_t *values,
    size_t value_count,
    ussr_value_t *out
)
{
    long parent_id;
    const char *text;
    petersburg_widget_t *parent;
    petersburg_widget_t *widget;
    const size_t expected = 2;

    if (!petersburg_arity(name, value_count, expected) ||
        !petersburg_expect_integer(values, 0, &parent_id) ||
        !petersburg_expect_string(values, 1, &text))
    {
        fprintf(stderr, "USSR: %s expects a window handle and string\n", name);
        return -1;
    }
    parent = petersburg_find(parent_id);
    if (parent == NULL ||
        (parent->type != PETERSBURG_WINDOW &&
         !(parent->type == PETERSBURG_TOOLBAR &&
           type == PETERSBURG_BUTTON)))
    {
        fprintf(stderr, "USSR: %s received an invalid window handle\n", name);
        return -1;
    }
    widget = petersburg_add(type, parent_id, text);
    if (widget == NULL)
        return -1;
    if (type == PETERSBURG_TOOLBAR)
    {
        petersburg_widget_t *sibling;
        int order = 0;
        for (sibling = petersburg_widgets; sibling != NULL;
             sibling = sibling->next)
            if (sibling != widget && sibling->parent_id == parent_id &&
                sibling->type == PETERSBURG_TOOLBAR &&
                sibling->toolbar_order >= order)
                order = sibling->toolbar_order + 1;
        widget->toolbar_order = order;
        widget->preferred_height = 32;
        widget->height = 32;
    }
    if (type == PETERSBURG_IMAGE && !petersburg_read_ppm(widget, text))
    {
        petersburg_destroy(widget->id);
        return -1;
    }
    out->type = USSR_INTEGER;
    out->data.integer = widget->id;
    return 1;
}

static int petersburg_create_window(
    const ussr_value_t *values,
    size_t value_count,
    ussr_value_t *out
)
{
    const char *title;
    long width;
    long height;
    petersburg_widget_t *widget;
    GLFWwindow *native;

    if (!petersburg_arity("petersburg_create_window", value_count, 3) ||
        !petersburg_expect_string(values, 0, &title) ||
        !petersburg_expect_integer(values, 1, &width) ||
        !petersburg_expect_integer(values, 2, &height) ||
        width < 160 || width > 8192 || height < 120 || height > 8192)
    {
        fprintf(stderr,
                "USSR: petersburg_create_window expects title, width, height\n");
        return -1;
    }
    if (!petersburg_initialize())
        return -1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    native = glfwCreateWindow((int)width, (int)height, title, NULL, NULL);
    if (native == NULL)
    {
        fprintf(stderr, "USSR: Petersburg could not create an OpenGL window\n");
        return -1;
    }
    widget = petersburg_add(PETERSBURG_WINDOW, 0, title);
    if (widget == NULL)
    {
        glfwDestroyWindow(native);
        return -1;
    }
    widget->width = (int)width;
    widget->height = (int)height;
    widget->native_window = native;
    glfwSetWindowUserPointer(native, widget);
    glfwSetMouseButtonCallback(native, petersburg_mouse_button);
    glfwSetCharCallback(native, petersburg_character);
    glfwSetKeyCallback(native, petersburg_key);
    glfwSetWindowFocusCallback(native, petersburg_window_focus);
    glfwSetScrollCallback(native, petersburg_scroll);
    glfwSetCursorPosCallback(native, petersburg_cursor_pos);
    glfwSetWindowRefreshCallback(native, petersburg_window_refresh);
    glfwSetFramebufferSizeCallback(native, petersburg_framebuffer_size);
    glfwMakeContextCurrent(native);
    glfwSwapInterval(1);
    out->type = USSR_INTEGER;
    out->data.integer = widget->id;
    return 1;
}

static int petersburg_reload_image(
    petersburg_widget_t *widget,
    const char *path
)
{
    petersburg_widget_t image = {0};

    if (!petersburg_read_ppm(&image, path))
        return 0;
    free(widget->pixels);
    widget->pixels = image.pixels;
    widget->image_width = image.image_width;
    widget->image_height = image.image_height;
    return 1;
}

static int petersburg_set_callback(
    const ussr_value_t *values,
    size_t value_count
)
{
    long id;
    const char *event_name;
    const char *callback;
    petersburg_widget_t *widget;
    char **slot;
    char *copy;

    if (!petersburg_arity("petersburg_on", value_count, 3) ||
        !petersburg_expect_integer(values, 0, &id) ||
        !petersburg_expect_string(values, 1, &event_name) ||
        !petersburg_expect_string(values, 2, &callback))
    {
        fprintf(stderr,
                "USSR: petersburg_on expects handle, event, callback name\n");
        return -1;
    }
    widget = petersburg_find(id);
    if (widget == NULL)
    {
        fprintf(stderr, "USSR: petersburg_on received an invalid widget\n");
        return -1;
    }
    if (strcmp(event_name, "click") == 0)
        slot = &widget->click_callback;
    else if (strcmp(event_name, "change") == 0)
        slot = &widget->change_callback;
    else if (strcmp(event_name, "pointer") == 0 &&
             widget->type == PETERSBURG_IMAGE)
        slot = &widget->click_callback;
    else if (strcmp(event_name, "pointer") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        slot = &widget->click_callback;
    else if (strcmp(event_name, "wheel") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        slot = &widget->wheel_callback;
    else if (strcmp(event_name, "menu") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        slot = &widget->menu_callback;
    else if (strcmp(event_name, "middle") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        slot = &widget->middle_callback;
    else if (strcmp(event_name, "double") == 0 &&
             (widget->type == PETERSBURG_CANVAS ||
              widget->type == PETERSBURG_LIST))
        slot = &widget->double_callback;
    else if (strcmp(event_name, "motion") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        slot = &widget->motion_callback;
    else if (strcmp(event_name, "select") == 0 &&
             widget->type == PETERSBURG_MENU)
        slot = &widget->select_callback;
    else if (strcmp(event_name, "key") == 0 &&
             widget->type == PETERSBURG_WINDOW)
        slot = &widget->key_callback;
    else if (strcmp(event_name, "keyup") == 0 &&
             widget->type == PETERSBURG_WINDOW)
        slot = &widget->keyup_callback;
    else if (strcmp(event_name, "focus") == 0 &&
             widget->type == PETERSBURG_WINDOW)
        slot = &widget->focus_callback;
    else if (strcmp(event_name, "close") == 0 &&
             widget->type == PETERSBURG_WINDOW)
        slot = &widget->close_callback;
    else if (strcmp(event_name, "char") == 0 &&
             widget->type == PETERSBURG_WINDOW)
        slot = &widget->char_callback;
    else
    {
        fprintf(stderr,
                "USSR: Petersburg event must be click/change on a widget, pointer on an image or canvas, wheel/menu/double on a canvas, or key/keyup/focus/char/close on a window\n");
        return -1;
    }
    copy = petersburg_strdup(callback);
    if (copy == NULL)
    {
        fprintf(stderr, "USSR: Petersburg could not copy callback name\n");
        return -1;
    }
    if (strlen(copy) >= sizeof(petersburg_events[0].callback))
    {
        free(copy);
        fprintf(stderr, "USSR: Petersburg callback name is too long\n");
        return -1;
    }
    free(*slot);
    *slot = copy;
    return 1;
}

static int petersburg_message_box(
    const ussr_value_t *values,
    size_t value_count
)
{
    const char *title;
    const char *message;
    GLFWwindow *window;

    if (!petersburg_arity("petersburg_message_box", value_count, 2) ||
        !petersburg_expect_string(values, 0, &title) ||
        !petersburg_expect_string(values, 1, &message))
    {
        fprintf(stderr, "USSR: petersburg_message_box expects title and text\n");
        return -1;
    }
    if (!petersburg_initialize())
        return -1;
    window = glfwCreateWindow(380, 150, title, NULL, NULL);
    if (window == NULL)
    {
        fprintf(stderr, "USSR: Petersburg could not create a message box\n");
        return -1;
    }
    glfwMakeContextCurrent(window);
    while (!glfwWindowShouldClose(window))
    {
        int width;
        int height;
        int key;
        glfwGetFramebufferSize(window, &width, &height);
        glViewport(0, 0, width, height);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0, width, height, 0, -1, 1);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glClearColor(0.12f, 0.14f, 0.18f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        petersburg_text(20, 30, message, 0.95f, 0.96f, 0.98f, width - 40);
        glColor3f(0.20f, 0.42f, 0.72f);
        petersburg_rect(width - 110, height - 48, 90, 30);
        petersburg_text(width - 82, height - 37, "OK",
                        1.0f, 1.0f, 1.0f, 64);
        glfwSwapBuffers(window);
        glfwPollEvents();
        key = glfwGetKey(window, GLFW_KEY_ENTER);
        if (key == GLFW_PRESS || glfwGetMouseButton(
                window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS)
            glfwSetWindowShouldClose(window, GLFW_TRUE);
    }
    glfwDestroyWindow(window);
    return 1;
}

static int petersburg_find_function(
    const ussr_sched_program_t *program,
    const char *name
)
{
    size_t i;
    if (program == NULL)
        return -1;
    for (i = 0; i < program->bc.function_count; ++i)
        if (strcmp(program->bc.functions[i].name, name) == 0)
            return (int)i;
    return -1;
}

static int petersburg_color_value(
    const ussr_value_t *values,
    size_t index,
    unsigned long *color
)
{
    long raw;

    if (!petersburg_expect_integer(values, index, &raw) ||
        raw < 0 || raw > 0xFFFFFF)
        return 0;
    *color = (unsigned long)raw;
    return 1;
}

/* petersburg_canvas_<shape>(canvas, numbers..., [text,] color) */
static int petersburg_canvas_shape(
    const char *name,
    petersburg_shape_kind_t kind,
    size_t number_count,
    int has_text,
    const ussr_value_t *values,
    size_t value_count,
    ussr_value_t *out
)
{
    petersburg_widget_t *canvas;
    petersburg_shape_t shape;
    const char *text = NULL;
    long id;
    size_t index;

    memset(&shape, 0, sizeof(shape));
    shape.kind = kind;
    if (!petersburg_arity(name, value_count,
                          2 + number_count + (has_text ? 1 : 0)) ||
        !petersburg_expect_integer(values, 0, &id) ||
        (canvas = petersburg_find(id)) == NULL ||
        canvas->type != PETERSBURG_CANVAS)
    {
        fprintf(stderr, "USSR: %s expects a canvas handle\n", name);
        return -1;
    }
    for (index = 0; index < number_count; ++index)
        if (!petersburg_expect_number(values, 1 + index, &shape.v[index]))
        {
            fprintf(stderr, "USSR: %s expects finite numeric coordinates\n",
                    name);
            return -1;
        }
    if (has_text &&
        !petersburg_expect_string(values, 1 + number_count, &text))
    {
        fprintf(stderr, "USSR: %s expects a text string\n", name);
        return -1;
    }
    if (!petersburg_color_value(values, value_count - 1, &shape.color))
    {
        fprintf(stderr, "USSR: %s expects a 0xRRGGBB color integer\n", name);
        return -1;
    }
    if ((kind == PETERSBURG_SHAPE_CIRCLE || kind == PETERSBURG_SHAPE_ARC) &&
        shape.v[2] < 0.0)
    {
        fprintf(stderr, "USSR: %s expects a non-negative radius\n", name);
        return -1;
    }
    if (canvas->shape_count >= PETERSBURG_MAX_SHAPES)
    {
        fprintf(stderr, "USSR: Petersburg canvas holds at most %d shapes\n",
                PETERSBURG_MAX_SHAPES);
        return -1;
    }
    if (canvas->shape_count == canvas->shape_capacity)
    {
        size_t capacity = canvas->shape_capacity == 0
                              ? 64 : canvas->shape_capacity * 2;
        petersburg_shape_t *grown = realloc(canvas->shapes,
                                            capacity * sizeof(*grown));
        if (grown == NULL)
        {
            fprintf(stderr, "USSR: Petersburg could not grow a canvas\n");
            return -1;
        }
        canvas->shapes = grown;
        canvas->shape_capacity = capacity;
    }
    if (text != NULL)
    {
        shape.text = petersburg_strdup(text);
        if (shape.text == NULL)
            return -1;
    }
    if (kind == PETERSBURG_SHAPE_LINE || kind == PETERSBURG_SHAPE_CIRCLE ||
        kind == PETERSBURG_SHAPE_ARC)
        shape.width = canvas->pen_width;
    canvas->shapes[canvas->shape_count++] = shape;
    *out = ussr_integer(0);
    return 1;
}

static int petersburg_list_mark(
    const char *name,
    const ussr_value_t *values,
    size_t value_count,
    ussr_value_t *out
)
{
    int setting = strcmp(name, "petersburg_set_mark") == 0;
    petersburg_widget_t *widget;
    long id;
    long index;
    int count;

    if (!petersburg_arity(name, value_count, setting ? 3 : 2) ||
        !petersburg_expect_integer(values, 0, &id) ||
        !petersburg_expect_integer(values, 1, &index) ||
        (widget = petersburg_find(id)) == NULL ||
        widget->type != PETERSBURG_LIST ||
        (setting && values[2].type != USSR_BOOLEAN))
    {
        fprintf(stderr, "USSR: %s expects a list, row index%s\n", name,
                setting ? ", and boolean" : "");
        return -1;
    }
    count = petersburg_item_count(widget->text);
    if (index < 0 || index >= count)
    {
        fprintf(stderr, "USSR: %s row index is out of range\n", name);
        return -1;
    }
    if (!setting)
    {
        *out = ussr_boolean((size_t)index < widget->mark_count &&
                            widget->marks[index]);
        return 1;
    }
    if (widget->mark_count < (size_t)count)
    {
        unsigned char *grown = realloc(widget->marks, (size_t)count);
        if (grown == NULL)
        {
            fprintf(stderr, "USSR: Petersburg could not grow list marks\n");
            return -1;
        }
        memset(grown + widget->mark_count, 0,
               (size_t)count - widget->mark_count);
        widget->marks = grown;
        widget->mark_count = (size_t)count;
    }
    widget->marks[index] = values[2].data.boolean ? 1 : 0;
    *out = ussr_integer(0);
    return 1;
}

/*
 * petersburg_inject(widget, event, a, b, c): feeds a synthetic event through
 * the same paths as real GLFW input, so GUI scripts can be tested without a
 * person at the keyboard. Unused values are ignored.
 */
static int petersburg_inject(
    const ussr_value_t *values,
    size_t value_count,
    ussr_value_t *out
)
{
    petersburg_widget_t *widget;
    const char *event_name;
    long id;
    long a;
    long b;
    long c;

    if (!petersburg_arity("petersburg_inject", value_count, 5) ||
        !petersburg_expect_integer(values, 0, &id) ||
        !petersburg_expect_string(values, 1, &event_name) ||
        !petersburg_expect_integer(values, 2, &a) ||
        !petersburg_expect_integer(values, 3, &b) ||
        !petersburg_expect_integer(values, 4, &c) ||
        (widget = petersburg_find(id)) == NULL)
    {
        fprintf(stderr,
                "USSR: petersburg_inject expects widget, event, and three integers\n");
        return -1;
    }
    if (strcmp(event_name, "close") == 0 &&
        widget->type == PETERSBURG_WINDOW)
        glfwSetWindowShouldClose(widget->native_window, GLFW_TRUE);
    else if ((strcmp(event_name, "key") == 0 ||
         strcmp(event_name, "keyup") == 0 ||
         strcmp(event_name, "keyrepeat") == 0) &&
        widget->type == PETERSBURG_WINDOW)
        petersburg_key(widget->native_window, (int)a, 0,
                       event_name[3] == 'u' ? GLFW_RELEASE :
                       event_name[3] == 'r' ? GLFW_REPEAT : GLFW_PRESS, (int)b);
    else if (strcmp(event_name, "focus") == 0 &&
             widget->type == PETERSBURG_WINDOW)
        petersburg_window_focus(widget->native_window, a != 0);
    else if (strcmp(event_name, "char") == 0 &&
             widget->type == PETERSBURG_WINDOW)
        petersburg_character(widget->native_window, (unsigned int)a);
    else if (strcmp(event_name, "pointer") == 0 &&
             (widget->type == PETERSBURG_CANVAS ||
              widget->type == PETERSBURG_IMAGE))
        petersburg_queue_pointer(widget, (int)a, (int)b);
    else if (strcmp(event_name, "wheel") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        petersburg_queue(widget, widget->wheel_callback, 3, a, b,
                         c > 0 ? 1 : -1);
    else if (strcmp(event_name, "menu") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        petersburg_queue(widget, widget->menu_callback, 2, a, b, 0);
    else if (strcmp(event_name, "middle") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        petersburg_queue(widget, widget->middle_callback, 2, a, b, 0);
    else if (strcmp(event_name, "double") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        petersburg_queue(widget, widget->double_callback, 2, a, b, 0);
    else if (strcmp(event_name, "double") == 0 &&
             widget->type == PETERSBURG_LIST)
        petersburg_queue(widget, widget->double_callback, 1, a, 0, 0);
    else if (strcmp(event_name, "motion") == 0 &&
             widget->type == PETERSBURG_CANVAS)
        petersburg_queue(widget, widget->motion_callback, 2, a, b, 0);
    else if (strcmp(event_name, "select") == 0 &&
             widget->type == PETERSBURG_MENU)
        petersburg_queue(widget, widget->select_callback, 1, a, 0, 0);
    else if (strcmp(event_name, "click") == 0 &&
             widget->type == PETERSBURG_MENU)
    {
        widget->checked = !widget->checked;
        widget->selected = -1;
    }
    else if (strcmp(event_name, "click") == 0 &&
             widget->type != PETERSBURG_WINDOW)
        petersburg_queue_event(widget, 0);
    else
    {
        fprintf(stderr,
                "USSR: petersburg_inject cannot send '%s' to this widget\n",
                event_name);
        return -1;
    }
    *out = ussr_integer(0);
    return petersburg_last_error ? -1 : 1;
}

#endif

#ifdef USSR_WITH_GLFW
/*
 * petersburg_take_events(v): for a program that runs USSR code of its
 * own (russia.su): from the first call on, queued events are no longer
 * spawned as callbacks of the running program but kept for this call,
 * which hands them over and empties the queue. v is a vector: 1 while a
 * Petersburg run is going (petersburg_run or show, and a window left)
 * else 0, then one vector per event, oldest first: the callback name,
 * the widget handle and the event's integer values.
 */
static int petersburg_events_delegated;

static int petersburg_take_events(size_t value_count, ussr_value_t *out)
{
    ussr_vector_t *all;
    size_t i;
    size_t j;

    if (!petersburg_arity("petersburg_take_events", value_count, 0))
        return -1;
    petersburg_events_delegated = 1;
    all = ussr_vector_create(NULL);
    if (all == NULL ||
        ussr_vector_push(all, ussr_integer(ussr_petersburg_running())) != 0)
    {
        if (all != NULL)
            ussr_vector_release(all);
        return -1;
    }
    for (i = 0; i < petersburg_event_count; ++i)
    {
        const petersburg_event_t *event = &petersburg_events[
            (petersburg_event_head + i) %
            (sizeof(petersburg_events) / sizeof(petersburg_events[0]))
        ];
        ussr_vector_t *one = ussr_vector_create(NULL);
        ussr_value_t name_value;
        int failed;

        if (one == NULL)
        {
            ussr_vector_release(all);
            return -1;
        }
        name_value = ussr_string(event->callback);
        failed = name_value.data.string == NULL ||
                 ussr_vector_push(one, name_value) != 0 ||
                 ussr_vector_push(one, ussr_integer(event->widget_id)) != 0;
        ussr_value_free(&name_value);
        for (j = 0; !failed && j < event->value_count; ++j)
            failed = ussr_vector_push(one, ussr_integer(event->values[j])) != 0;
        if (!failed)
            failed = ussr_vector_push(all, ussr_vector_value(one)) != 0;
        ussr_vector_release(one);
        if (failed)
        {
            ussr_vector_release(all);
            return -1;
        }
    }
    petersburg_event_head =
        (petersburg_event_head + petersburg_event_count) %
        (sizeof(petersburg_events) / sizeof(petersburg_events[0]));
    petersburg_event_count = 0;
    *out = ussr_vector_value(all);
    return 1;
}
#endif

int ussr_petersburg_dispatch(
    ussr_sched_program_t *program,
    const char *name,
    const ussr_value_t *values,
    size_t value_count,
    ussr_value_t *out
)
{
    (void)program;
#ifndef USSR_WITH_GLFW
    (void)values;
    (void)value_count;
    (void)out;
    if (name != NULL && strncmp(name, "petersburg_", 11) == 0)
    {
        fprintf(stderr,
                "USSR: Petersburg requires GLFW; rebuild with GLFW support\n");
        return -1;
    }
    return 0;
#else
    long id;
    const char *text;
    petersburg_widget_t *widget;
    int status;

    if (name == NULL || strncmp(name, "petersburg_", 11) != 0)
        return 0;
    if (strncmp(name, "petersburg_get_", 15) != 0 &&
        strncmp(name, "petersburg_font_", 16) != 0 &&
        strcmp(name, "petersburg_alive") != 0 &&
        strcmp(name, "petersburg_canvas_count") != 0 &&
        strcmp(name, "petersburg_canvas_keep") != 0 &&
        strcmp(name, "petersburg_mouse_held") != 0 &&
        strcmp(name, "petersburg_set_clipboard") != 0 &&
        strcmp(name, "petersburg_canvas_pen") != 0 &&
        strcmp(name, "petersburg_take_events") != 0 &&
        strcmp(name, "petersburg_on") != 0)
        petersburg_dirty = 1;
    if (strcmp(name, "petersburg_create_window") == 0)
        return petersburg_create_window(values, value_count, out);
    if (strcmp(name, "petersburg_maximize") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_WINDOW)
        {
            fprintf(stderr, "USSR: petersburg_maximize expects a window handle\n");
            return -1;
        }
        glfwMaximizeWindow(widget->native_window);
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_fullscreen") == 0)
    {
        /* A borderless window over the whole primary monitor; it stays an
         * ordinary window, so programs started from it open on top. 1 when
         * there is no monitor to cover and the window was maximized. */
        GLFWmonitor *monitor;
        const GLFWvidmode *mode;
        int mx = 0;
        int my = 0;
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_WINDOW)
        {
            fprintf(stderr, "USSR: petersburg_fullscreen expects a window handle\n");
            return -1;
        }
        monitor = glfwGetPrimaryMonitor();
        mode = monitor != NULL ? glfwGetVideoMode(monitor) : NULL;
        if (mode == NULL)
        {
            glfwMaximizeWindow(widget->native_window);
            *out = ussr_integer(1);
            return 1;
        }
        glfwGetMonitorPos(monitor, &mx, &my);
        widget->edge_to_edge = 1;
        /* started minimized (a shortcut set so): the desktop must show */
        glfwRestoreWindow(widget->native_window);
        glfwSetWindowAttrib(widget->native_window, GLFW_DECORATED, GLFW_FALSE);
        glfwSetWindowPos(widget->native_window, mx, my);
        /* One row taller than the monitor: Windows still treats it as full
         * screen (the taskbar hides), but an exact match is shown by
         * independent flip, which screenshots and recorders read stale. */
        glfwSetWindowSize(widget->native_window, mode->width, mode->height + 1);
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_create_label") == 0)
        return petersburg_create_widget(name, PETERSBURG_LABEL,
                                        values, value_count, out);
    if (strcmp(name, "petersburg_create_button") == 0)
        return petersburg_create_widget(name, PETERSBURG_BUTTON,
                                        values, value_count, out);
    if (strcmp(name, "petersburg_create_textbox") == 0)
        return petersburg_create_widget(name, PETERSBURG_TEXTBOX,
                                        values, value_count, out);
    if (strcmp(name, "petersburg_create_checkbox") == 0)
        return petersburg_create_widget(name, PETERSBURG_CHECKBOX,
                                        values, value_count, out);
    if (strcmp(name, "petersburg_create_list") == 0)
        return petersburg_create_widget(name, PETERSBURG_LIST,
                                        values, value_count, out);
    if (strcmp(name, "petersburg_create_combobox") == 0)
        return petersburg_create_widget(name, PETERSBURG_COMBOBOX,
                                        values, value_count, out);
    if (strcmp(name, "petersburg_create_toolbar") == 0)
        return petersburg_create_widget(name, PETERSBURG_TOOLBAR,
                                        values, value_count, out);
    if (strcmp(name, "petersburg_create_image") == 0)
        return petersburg_create_widget(name, PETERSBURG_IMAGE,
                                        values, value_count, out);
    if (strcmp(name, "petersburg_on") == 0)
    {
        status = petersburg_set_callback(values, value_count);
        if (status > 0)
            *out = ussr_integer(0);
        return status > 0 ? 1 : -1;
    }
    if (strcmp(name, "petersburg_pack") == 0)
    {
        if (value_count != 2 ||
            !petersburg_expect_integer(values, 0, &id) ||
            (values[1].type != USSR_INTEGER &&
             values[1].type != USSR_BOOLEAN) ||
            (values[1].type == USSR_INTEGER &&
             values[1].data.integer != 0 &&
             values[1].data.integer != 1) ||
            (widget = petersburg_find(id)) == NULL)
        {
            fprintf(stderr, "USSR: petersburg_pack expects handle and expand flag\n");
            return -1;
        }
        widget->expand = values[1].type == USSR_BOOLEAN
                             ? values[1].data.boolean
                             : (int)values[1].data.integer;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_grid") == 0)
    {
        long row;
        long column;
        long expand;

        if (value_count != 4 ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_integer(values, 1, &row) ||
            !petersburg_expect_integer(values, 2, &column) ||
            (values[3].type != USSR_INTEGER &&
             values[3].type != USSR_BOOLEAN) ||
            row < 0 || row >= 256 || column < 0 || column > 5 ||
            (values[3].type == USSR_INTEGER &&
             values[3].data.integer != 0 &&
             values[3].data.integer != 1) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type == PETERSBURG_WINDOW)
        {
            fprintf(stderr,
                    "USSR: petersburg_grid expects widget, row, column, expand\n");
            return -1;
        }
        expand = values[3].type == USSR_BOOLEAN
                     ? values[3].data.boolean
                     : (long)values[3].data.integer;
        widget->grid_row = (int)row;
        widget->grid_column = (int)column;
        widget->in_grid = 1;
        widget->expand = (int)expand;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_get_index") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            (widget->type != PETERSBURG_LIST &&
             widget->type != PETERSBURG_COMBOBOX))
        {
            fprintf(stderr,
                    "USSR: petersburg_get_index expects a list or combo box\n");
            return -1;
        }
        *out = ussr_integer(widget->selected);
        return 1;
    }
    if (strcmp(name, "petersburg_set_index") == 0)
    {
        long index;
        int item_count;

        if (value_count != 2 ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_integer(values, 1, &index) ||
            (widget = petersburg_find(id)) == NULL ||
            (widget->type != PETERSBURG_LIST &&
             widget->type != PETERSBURG_COMBOBOX))
        {
            fprintf(stderr,
                    "USSR: petersburg_set_index expects widget and index\n");
            return -1;
        }
        item_count = petersburg_item_count(widget->text);
        if (index < 0 || index >= item_count)
        {
            fprintf(stderr, "USSR: Petersburg selection index is out of range\n");
            return -1;
        }
        widget->selected = (int)index;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_set_focus") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            (widget->type != PETERSBURG_TEXTBOX &&
             widget->type != PETERSBURG_LIST))
        {
            fprintf(stderr,
                    "USSR: petersburg_set_focus expects a text box or list\n");
            return -1;
        }
        petersburg_focus = widget;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_set_text") == 0)
    {
        char *copy;
        if (value_count != 2 ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_string(values, 1, &text) ||
            (widget = petersburg_find(id)) == NULL)
        {
            fprintf(stderr, "USSR: petersburg_set_text expects handle and text\n");
            return -1;
        }
        copy = petersburg_strdup(text);
        if (copy == NULL)
        {
            fprintf(stderr, "USSR: Petersburg could not copy widget text\n");
            return -1;
        }
        free(widget->text);
        widget->text = copy;
        widget->text_offset = 0;
        widget->text_anchor = widget->text_caret = strlen(copy);
        if (widget->type == PETERSBURG_LIST ||
            widget->type == PETERSBURG_COMBOBOX)
        {
            widget->selected = 0;
            widget->scroll = 0;
            free(widget->marks);
            widget->marks = NULL;
            widget->mark_count = 0;
        }
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_reload_image") == 0)
    {
        if (value_count != 2 ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_string(values, 1, &text) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_IMAGE)
        {
            fprintf(stderr,
                    "USSR: petersburg_reload_image expects image handle and PPM path\n");
            return -1;
        }
        if (!petersburg_reload_image(widget, text))
            return -1;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_textbox_mode") == 0)
    {
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_string(values, 1, &text) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_TEXTBOX ||
            (strcmp(text, "multiline") != 0 && strcmp(text, "password") != 0))
        {
            fprintf(stderr, "USSR: %s expects a textbox and a textbox mode\n", name);
            return -1;
        }
        widget->multiline = strcmp(text, "multiline") == 0;
        widget->masked = !widget->multiline;
        widget->preferred_height = widget->multiline ? 132 : 34;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_get_text") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL)
        {
            fprintf(stderr, "USSR: petersburg_get_text received an invalid handle\n");
            return -1;
        }
        *out = ussr_string(widget->text);
        if (out->data.string == NULL)
        {
            fprintf(stderr, "USSR: Petersburg could not copy widget text\n");
            return -1;
        }
        return 1;
    }
    if (strcmp(name, "petersburg_get_selection") == 0)
    {
        char *item;
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            (widget->type != PETERSBURG_LIST &&
             widget->type != PETERSBURG_COMBOBOX))
        {
            fprintf(stderr,
                    "USSR: petersburg_get_selection expects a list or combo box\n");
            return -1;
        }
        item = petersburg_selected_item_copy(widget);
        if (item == NULL)
            return -1;
        *out = ussr_string(item);
        free(item);
        if (out->data.string == NULL)
            return -1;
        return 1;
    }
    if (strcmp(name, "petersburg_get_checked") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            (widget->type != PETERSBURG_CHECKBOX &&
             widget->type != PETERSBURG_BUTTON))
        {
            fprintf(stderr, "USSR: petersburg_get_checked expects a checkbox or button\n");
            return -1;
        }
        *out = ussr_boolean(widget->checked);
        return 1;
    }
    if (strcmp(name, "petersburg_set_checked") == 0)
    {
        if (value_count != 2 ||
            !petersburg_expect_integer(values, 0, &id) ||
            values[1].type != USSR_BOOLEAN ||
            (widget = petersburg_find(id)) == NULL ||
            (widget->type != PETERSBURG_CHECKBOX &&
             widget->type != PETERSBURG_BUTTON))
        {
            fprintf(stderr, "USSR: petersburg_set_checked expects checkbox or button and boolean\n");
            return -1;
        }
        widget->checked = values[1].data.boolean;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_destroy") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL)
        {
            fprintf(stderr, "USSR: %s expects a valid widget handle\n", name);
            return -1;
        }
        (void)petersburg_destroy(id);
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_show") == 0 ||
        strcmp(name, "petersburg_close") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_WINDOW)
        {
            fprintf(stderr, "USSR: %s expects a valid window handle\n", name);
            return -1;
        }
        if (strcmp(name, "petersburg_show") == 0)
        {
            if (glfwGetWindowAttrib(widget->native_window, GLFW_VISIBLE))
                glfwFocusWindow(widget->native_window);
            else
                glfwShowWindow(widget->native_window);
            petersburg_run_requested = 1;
        }
        else if (strcmp(name, "petersburg_close") == 0)
            glfwSetWindowShouldClose(widget->native_window, GLFW_TRUE);
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_take_events") == 0)
        return petersburg_take_events(value_count, out);
    if (strcmp(name, "petersburg_run") == 0)
    {
        if (!petersburg_arity(name, value_count, 0))
            return -1;
        petersburg_run_requested = 1;
        for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
            if (widget->type == PETERSBURG_WINDOW)
                glfwShowWindow(widget->native_window);
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_create_canvas") == 0)
    {
        petersburg_widget_t *parent;
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (parent = petersburg_find(id)) == NULL ||
            parent->type != PETERSBURG_WINDOW)
        {
            fprintf(stderr, "USSR: %s expects a window handle\n", name);
            return -1;
        }
        widget = petersburg_add(PETERSBURG_CANVAS, id, "");
        if (widget == NULL)
            return -1;
        widget->background = 0xFAFAFA;
        *out = ussr_integer(widget->id);
        return 1;
    }
    if (strcmp(name, "petersburg_get_canvas_pointer") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_CANVAS)
            return -1;
        /* Latest canvas-relative motion, independent of queued callbacks.
           Pack in one integer so both coordinates come from the same event. */
        *out = ussr_integer(widget->motion_inside
            ? ((ussr_int_t)widget->motion_x << 16) | widget->motion_y
            : -1);
        return 1;
    }
    if (strcmp(name, "petersburg_canvas_batch") == 0)
    {
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_CANVAS ||
            values[1].type != USSR_BOOLEAN)
        {
            fprintf(stderr, "USSR: %s expects a canvas and a boolean\n", name);
            return -1;
        }
        widget->canvas_batch = values[1].data.boolean;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_canvas_clear") == 0)
    {
        unsigned long color;
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_CANVAS ||
            !petersburg_color_value(values, 1, &color))
        {
            fprintf(stderr,
                    "USSR: %s expects a canvas and 0xRRGGBB background\n", name);
            return -1;
        }
        petersburg_canvas_reset(widget);
        widget->background = color;
        *out = ussr_integer(0);
        return 1;
    }
#ifndef MOSCOW_GUI_SHIM_H
    if (strcmp(name, "petersburg_bitmap_open") == 0)
    {
        unsigned char *bytes;
        size_t i, size;
        int result;
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            values[1].type != USSR_VECTOR)
            return -1;
        size = ussr_vector_length(values[1].data.vector);
        *out = ussr_null();
        if (size == 0 || size > 4 * 1024 * 1024 || (bytes = malloc(size)) == NULL)
            return 1;
        for (i = 0; i < size; ++i)
        {
            ussr_value_t value;
            if (!ussr_vector_get(values[1].data.vector, i, &value) ||
                value.type != USSR_INTEGER || value.data.integer < 0 ||
                value.data.integer > 255)
            {
                free(bytes);
                return 1;
            }
            bytes[i] = (unsigned char)value.data.integer;
        }
        result = petersburg_bitmap_open(id, bytes, size, out);
        free(bytes);
        return result;
    }
#endif
    if (strcmp(name, "petersburg_bitmap_clear") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL || widget->type != PETERSBURG_CANVAS)
            return -1;
        if (widget->bitmaps != NULL)
        {
            petersburg_canvas_reset(widget);
            petersburg_bitmap_clear(widget);
        }
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_canvas_image") == 0)
    {
        long handle;
        double x, y, width, height, offset, strip;
        petersburg_bitmap_t *bitmap;
        petersburg_shape_t shape = {0};
        if (!petersburg_arity(name, value_count, 8) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL || widget->type != PETERSBURG_CANVAS ||
            !petersburg_expect_integer(values, 1, &handle) ||
            !petersburg_expect_number(values, 2, &x) || !petersburg_expect_number(values, 3, &y) ||
            !petersburg_expect_number(values, 4, &width) || !petersburg_expect_number(values, 5, &height) ||
            !petersburg_expect_number(values, 6, &offset) || !petersburg_expect_number(values, 7, &strip))
            return -1;
        for (bitmap = widget->bitmaps; bitmap != NULL; bitmap = bitmap->next)
            if ((long)bitmap->texture == handle)
                break;
        if (bitmap == NULL || !(width > 0 && height > 0 && offset >= 0 &&
                               offset < height && strip > 0))
            return -1;
        if (strip > height - offset)
            strip = height - offset;
        shape.kind = PETERSBURG_SHAPE_IMAGE;
        shape.texture = bitmap->texture;
        shape.color = 0xffffff;
        shape.v[0] = x;
        shape.v[1] = y;
        shape.v[2] = width;
        shape.v[3] = strip;
        shape.v[4] = offset / height;
        shape.v[5] = (offset + strip) / height;
        if (petersburg_shape_push(widget, &shape) != 0)
            return -1;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_canvas_line") == 0)
        return petersburg_canvas_shape(name, PETERSBURG_SHAPE_LINE, 4, 0,
                                       values, value_count, out);
    if (strcmp(name, "petersburg_canvas_circle") == 0)
        return petersburg_canvas_shape(name, PETERSBURG_SHAPE_CIRCLE, 3, 0,
                                       values, value_count, out);
    if (strcmp(name, "petersburg_canvas_arc") == 0)
        return petersburg_canvas_shape(name, PETERSBURG_SHAPE_ARC, 5, 0,
                                       values, value_count, out);
    if (strcmp(name, "petersburg_canvas_rect") == 0)
        return petersburg_canvas_shape(name, PETERSBURG_SHAPE_RECT, 4, 0,
                                       values, value_count, out);
    if (strcmp(name, "petersburg_canvas_fill") == 0)
        return petersburg_canvas_shape(name, PETERSBURG_SHAPE_FILL, 4, 0,
                                       values, value_count, out);
    if (strcmp(name, "petersburg_canvas_text") == 0)
        return petersburg_canvas_shape(name, PETERSBURG_SHAPE_TEXT, 2, 1,
                                       values, value_count, out);
    if (strcmp(name, "petersburg_canvas_text_scaled") == 0)
    {
        /* canvas x y text color scale: text whose font pixels are scale
         * pixels square; the scale is kept in the shape's v[2] */
        long scale;
        int status;
        if (!petersburg_arity(name, value_count, 6) ||
            !petersburg_expect_integer(values, 5, &scale) ||
            scale < 1 || scale > 16)
        {
            fprintf(stderr,
                    "USSR: %s expects canvas, x, y, text, color, scale 1..16\n",
                    name);
            return -1;
        }
        status = petersburg_canvas_shape(name, PETERSBURG_SHAPE_TEXT, 2, 1,
                                         values, 5, out);
        if (status > 0 && petersburg_expect_integer(values, 0, &id) &&
            (widget = petersburg_find(id)) != NULL &&
            widget->shape_count > 0)
            widget->shapes[widget->shape_count - 1].v[2] = (double)scale;
        return status;
    }
    if (strcmp(name, "petersburg_font_info") == 0)
    {
        /* path -> "Family|Style", or "" when it is not a usable font */
        char family[256], style[128], info[400];
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_string(values, 0, &text))
        {
            fprintf(stderr, "USSR: %s expects a font file path\n", name);
            return -1;
        }
        info[0] = '\0';
        if (ttf_file_info(text, family, sizeof(family), style, sizeof(style)))
            snprintf(info, sizeof(info), "%s|%s", family, style);
        *out = ussr_string(info);
        return 1;
    }
    if (strcmp(name, "petersburg_font_load") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_string(values, 0, &text))
        {
            fprintf(stderr, "USSR: %s expects a font file path\n", name);
            return -1;
        }
        *out = ussr_integer(petersburg_font_load(text));
        return 1;
    }
    if (strcmp(name, "petersburg_font_width") == 0 ||
        strcmp(name, "petersburg_font_height") == 0)
    {
        /* font size [text]: the advance of text, or the line height, in
         * pixels at size pixels per em (rounded as drawing rounds it) */
        int width = name[16] == 'w';
        long font_handle;
        double size;
        ttf_font_t *font;
        if (!petersburg_arity(name, value_count, width ? 3 : 2) ||
            !petersburg_expect_integer(values, 0, &font_handle) ||
            (font = petersburg_font(font_handle)) == NULL ||
            !petersburg_expect_number(values, 1, &size) ||
            size < 1 || size > 1000 ||
            (width && !petersburg_expect_string(values, 2, &text)))
        {
            fprintf(stderr, "USSR: %s expects a font handle, a size 1..1000%s\n",
                    name, width ? " and text" : "");
            return -1;
        }
        size = floor(size + 0.5);
        if (width)
            *out = ussr_real(petersburg_font_width(font, size, text));
        else
            *out = ussr_integer((long)ceil(
                (font->ascent - font->descent + font->line_gap) *
                petersburg_font_scale(font, size)));
        return 1;
    }
    if (strcmp(name, "petersburg_canvas_font_text") == 0)
    {
        /* canvas x y text color font size */
        long font_handle;
        double size;
        if (!petersburg_arity(name, value_count, 7) ||
            !petersburg_expect_integer(values, 5, &font_handle) ||
            petersburg_font(font_handle) == NULL ||
            !petersburg_expect_number(values, 6, &size) ||
            size < 1 || size > 1000)
        {
            fprintf(stderr,
                    "USSR: %s expects canvas, x, y, text, color, font, size 1..1000\n",
                    name);
            return -1;
        }
        status = petersburg_canvas_shape(name, PETERSBURG_SHAPE_FONT_TEXT, 2, 1,
                                         values, 5, out);
        if (status > 0 && petersburg_expect_integer(values, 0, &id) &&
            (widget = petersburg_find(id)) != NULL &&
            widget->shape_count > 0)
        {
            widget->shapes[widget->shape_count - 1].v[2] = size;
            widget->shapes[widget->shape_count - 1].v[3] = (double)font_handle;
        }
        return status;
    }
    if (strcmp(name, "petersburg_canvas_count") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_CANVAS)
        {
            fprintf(stderr, "USSR: %s expects a canvas handle\n", name);
            return -1;
        }
        *out = ussr_integer((long)widget->shape_count);
        return 1;
    }
    if (strcmp(name, "petersburg_get_width") == 0 ||
        strcmp(name, "petersburg_get_height") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL)
        {
            fprintf(stderr, "USSR: %s expects a widget handle\n", name);
            return -1;
        }
        /* Zero until the first render has laid the widget out. */
        if (!widget->laid_out && widget->type != PETERSBURG_WINDOW)
            *out = ussr_integer(0);
        else
            *out = ussr_integer(name[15] == 'w' ? widget->width
                                                : widget->height);
        return 1;
    }
    if (strcmp(name, "petersburg_set_mark") == 0 ||
        strcmp(name, "petersburg_get_mark") == 0)
        return petersburg_list_mark(name, values, value_count, out);
    if (strcmp(name, "petersburg_get_focus") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_WINDOW)
        {
            fprintf(stderr, "USSR: %s expects a window handle\n", name);
            return -1;
        }
        /* Handle of the window's focused text box or list, or 0. */
        *out = ussr_integer(petersburg_focus != NULL &&
                            petersburg_focus->parent_id == id
                                ? petersburg_focus->id : 0);
        return 1;
    }
    if (strcmp(name, "petersburg_create_menu") == 0 ||
        strcmp(name, "petersburg_set_items") == 0)
    {
        const char *items;
        char *copy;
        int create = name[11] == 'c';
        /* menu(toolbar, label, items) / setitems(menu, items) */
        if (!petersburg_arity(name, value_count, create ? 3 : 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (create && !petersburg_expect_string(values, 1, &text)) ||
            !petersburg_expect_string(values, create ? 2 : 1, &items) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != (create ? PETERSBURG_TOOLBAR : PETERSBURG_MENU))
        {
            fprintf(stderr, create ? "USSR: %s expects a toolbar, a label and items\n"
                                   : "USSR: %s expects a menu and items\n", name);
            return -1;
        }
        copy = petersburg_strdup(items);
        if (copy == NULL)
            return -1;
        if (create)
        {
            widget = petersburg_add(PETERSBURG_MENU, id, text);
            if (widget == NULL)
            {
                free(copy);
                return -1;
            }
            widget->selected = -1;
            *out = ussr_integer(widget->id);
        }
        else
            *out = ussr_integer(0);
        free(widget->menu_items);
        widget->menu_items = copy;
        return 1;
    }
    if (strcmp(name, "petersburg_canvas_pen") == 0)
    {
        double width;
        /* canvaspen(canvas, width): lines, circles and arcs drawn after
           it are width pixels wide (1: thin); canvasclear sets it back */
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_number(values, 1, &width) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_CANVAS || width < 0.0 || width > 64.0)
        {
            fprintf(stderr, "USSR: %s expects a canvas and a width of 0..64\n",
                    name);
            return -1;
        }
        widget->pen_width = width;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_set_clipboard") == 0)
    {
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_string(values, 1, &text) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_WINDOW)
        {
            fprintf(stderr, "USSR: %s expects a window and text\n", name);
            return -1;
        }
        *out = ussr_integer(petersburg_clipboard_write(widget->native_window, text));
        return 1;
    }
    if (strcmp(name, "petersburg_mouse_held") == 0)
    {
        petersburg_widget_t *window;
        /* mouseheld(widget): 1 while the left button is down in the
           widget's window (a drag), else 0 */
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL)
        {
            fprintf(stderr, "USSR: %s expects a widget handle\n", name);
            return -1;
        }
        window = petersburg_find(petersburg_window_of(widget));
        *out = ussr_integer(window != NULL && window->native_window != NULL &&
                            glfwGetMouseButton(window->native_window,
                                               GLFW_MOUSE_BUTTON_LEFT) ==
                                GLFW_PRESS);
        return 1;
    }
    if (strcmp(name, "petersburg_set_modal") == 0)
    {
        long on;
        /* setmodal(window, true): only this window takes input until it
           closes or setmodal(window, false) */
        if (value_count != 2 ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_WINDOW ||
            (values[1].type != USSR_BOOLEAN && values[1].type != USSR_INTEGER))
        {
            fprintf(stderr, "USSR: %s expects a window and true or false\n", name);
            return -1;
        }
        on = values[1].type == USSR_BOOLEAN ? values[1].data.boolean
                                             : (long)values[1].data.integer;
        if (on)
        {
            petersburg_modal_id = id;
            if (widget->native_window != NULL)
                glfwFocusWindow(widget->native_window);
        }
        else if (petersburg_modal_id == id)
            petersburg_modal_id = 0;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_button_icon") == 0)
    {
        unsigned char *pixels;
        int w = 0;
        int h = 0;
        /* buttonicon(button, builtin name or "picture.ppm") */
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_string(values, 1, &text) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_BUTTON)
        {
            fprintf(stderr, "USSR: %s expects a button and a picture\n", name);
            return -1;
        }
        pixels = petersburg_builtin_icon(text, &w, &h);
        if (pixels == NULL)
        {
            /* a PPM file: magenta (255, 0, 255) is transparent */
            petersburg_widget_t image = {0};
            size_t i;
            if (!petersburg_read_ppm(&image, text))
                return -1;
            w = image.image_width;
            h = image.image_height;
            pixels = malloc((size_t)w * h * 4);
            if (pixels == NULL)
            {
                free(image.pixels);
                return -1;
            }
            for (i = 0; i < (size_t)w * h; ++i)
            {
                unsigned char *s = image.pixels + i * 3;
                pixels[i * 4] = s[0];
                pixels[i * 4 + 1] = s[1];
                pixels[i * 4 + 2] = s[2];
                pixels[i * 4 + 3] = (s[0] == 255 && s[1] == 0 && s[2] == 255)
                                        ? 0 : 255;
            }
            free(image.pixels);
        }
        free(widget->icon);
        widget->icon = pixels;
        widget->icon_width = w;
        widget->icon_height = h;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_button_hint") == 0)
    {
        char *copy;
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_string(values, 1, &text) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_BUTTON)
        {
            fprintf(stderr, "USSR: %s expects a button and tooltip text\n", name);
            return -1;
        }
        copy = petersburg_strdup(text);
        if (copy == NULL)
            return -1;
        free(widget->hint);
        widget->hint = copy;
        petersburg_dirty = 1;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_set_visible") == 0)
    {
        if (value_count != 2 ||
            !petersburg_expect_integer(values, 0, &id) ||
            values[1].type != USSR_BOOLEAN ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_TOOLBAR)
        {
            fprintf(stderr, "USSR: %s expects a toolbar and boolean\n", name);
            return -1;
        }
        widget->visible = values[1].data.boolean;
        if (!widget->visible)
            widget->toolbar_dragging = 0;
        if (!widget->visible && petersburg_dragging_toolbar == id)
            petersburg_dragging_toolbar = 0;
        if (!widget->visible &&
            petersburg_find(petersburg_hovered_button) != NULL &&
            petersburg_find(petersburg_hovered_button)->parent_id == id)
            petersburg_hovered_button = 0;
        petersburg_dirty = 1;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_set_movable") == 0)
    {
        if (value_count != 2 ||
            !petersburg_expect_integer(values, 0, &id) ||
            values[1].type != USSR_BOOLEAN ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_TOOLBAR)
        {
            fprintf(stderr, "USSR: %s expects a toolbar and boolean\n", name);
            return -1;
        }
        widget->movable = values[1].data.boolean;
        petersburg_dirty = 1;
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_canvas_dash") == 0)
        return petersburg_canvas_dash(name, values, value_count, 0, out);
    if (strcmp(name, "petersburg_canvas_dash_circle") == 0)
        return petersburg_canvas_dash(name, values, value_count, 1, out);
    if (strcmp(name, "petersburg_canvas_keep") == 0 ||
        strcmp(name, "petersburg_canvas_back") == 0)
    {
        /* canvaskeep: the shapes so far stay; canvasback: the ones added
           after canvaskeep go (an overlay redrawn without the rest) */
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id) ||
            (widget = petersburg_find(id)) == NULL ||
            widget->type != PETERSBURG_CANVAS)
        {
            fprintf(stderr, "USSR: %s expects a canvas handle\n", name);
            return -1;
        }
        if (name[18] == 'k')
            widget->keep_count = widget->shape_count;
        else if (widget->keep_count <= widget->shape_count)
        {
            size_t index;
            for (index = widget->keep_count; index < widget->shape_count; ++index)
                free(widget->shapes[index].text);
            widget->shape_count = widget->keep_count;
        }
        *out = ussr_integer((long)widget->shape_count);
        return 1;
    }
    if (strcmp(name, "petersburg_canvas_cursor") == 0)
    {
        const char *mode;
        /* canvascursor(canvas, "hidden" | "normal" | "hresize") */
        if (!petersburg_arity(name, value_count, 2) ||
            !petersburg_expect_integer(values, 0, &id) ||
            !petersburg_expect_string(values, 1, &mode))
        {
            fprintf(stderr, "USSR: %s expects a canvas and \"hidden\", \"normal\" or \"hresize\"\n", name);
            return -1;
        }
        widget = petersburg_find(id);
        if (widget == NULL || widget->type != PETERSBURG_CANVAS)
        {
            fprintf(stderr, "USSR: %s expects a canvas\n", name);
            return -1;
        }
        widget->hide_cursor = strcmp(mode, "hidden") == 0;
        widget->resize_cursor = strcmp(mode, "hresize") == 0;
        if (widget->motion_inside)
        {
            petersburg_widget_t *window = petersburg_find(petersburg_window_of(widget));
            if (window != NULL && window->native_window != NULL)
                petersburg_apply_cursor(window, window->native_window,
                                        widget->hide_cursor, widget->resize_cursor);
        }
        *out = ussr_integer(0);
        return 1;
    }
    if (strcmp(name, "petersburg_alive") == 0)
    {
        if (!petersburg_arity(name, value_count, 1) ||
            !petersburg_expect_integer(values, 0, &id))
        {
            fprintf(stderr, "USSR: %s expects a widget handle\n", name);
            return -1;
        }
        widget = petersburg_find(id);
        *out = ussr_boolean(widget != NULL &&
                            (widget->type != PETERSBURG_WINDOW ||
                             !glfwWindowShouldClose(widget->native_window)));
        return 1;
    }
    if (strcmp(name, "petersburg_inject") == 0)
        return petersburg_inject(values, value_count, out);
    if (strcmp(name, "petersburg_message_box") == 0)
    {
        status = petersburg_message_box(values, value_count);
        if (status > 0)
            *out = ussr_integer(0);
        return status > 0 ? 1 : -1;
    }
    fprintf(stderr, "USSR: unknown Petersburg native command '%s'\n", name);
    return -1;
#endif
}

int ussr_petersburg_pump(
    ussr_sched_program_t *program,
    ussr_proc_t *parent,
    int wait_for_events
)
{
#ifndef USSR_WITH_GLFW
    (void)program;
    (void)parent;
    (void)wait_for_events;
    return 0;
#else
    petersburg_widget_t *widget;
    size_t i;

    if (!petersburg_initialized)
        return 0;
    if (wait_for_events && petersburg_run_requested)
    {
        /* Never sleep past the next scheduler timer. */
        long timer = ussr_eq_next_timeout_ms();
        double wait = timer > 0 && timer < 50 ? (double)timer / 1000.0 : 0.05;
        if (petersburg_dirty)
        {
            double owed = petersburg_last_render + PETERSBURG_FRAME -
                          glfwGetTime();
            if (owed < wait)
                wait = owed;
        }
        if (timer == 0 || wait <= 0.0)
            glfwPollEvents();
        else
            glfwWaitEventsTimeout(wait);
    }
    else
        glfwPollEvents();
    if (petersburg_last_error)
        return -1;
    petersburg_flush_motion();

    for (;;)
    {
        long closing_id = 0;
        for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
            if (widget->type == PETERSBURG_WINDOW &&
                petersburg_handle_close(widget))
            {
                closing_id = widget->id;
                break;
            }
        if (closing_id == 0)
            break;
        (void)petersburg_destroy(closing_id);
    }

    {
        double now = glfwGetTime();
        int render = petersburg_dirty &&
                     (petersburg_last_render < 0.0 ||
                      now - petersburg_last_render >= PETERSBURG_FRAME);
        for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
        {
            if (widget->type == PETERSBURG_WINDOW && petersburg_run_requested)
            {
                if (render)
                    petersburg_render_window(widget);
                if (!glfwGetWindowAttrib(widget->native_window, GLFW_VISIBLE))
                    glfwShowWindow(widget->native_window);
            }
        }
        if (render && petersburg_run_requested)
        {
            petersburg_dirty = 0;
            petersburg_last_render = now;
        }
    }
    if (petersburg_last_error)
        return -1;

    /* petersburg_take_events collects them instead */
    for (i = 0; !petersburg_events_delegated && i < petersburg_event_count; ++i)
    {
        petersburg_event_t *event = &petersburg_events[
            (petersburg_event_head + i) %
            (sizeof(petersburg_events) / sizeof(petersburg_events[0]))
        ];
        int function = petersburg_find_function(program, event->callback);
        ussr_value_t arguments[4];
        size_t argument_count;
        size_t value_index;
        if (function < 0)
        {
            fprintf(stderr,
                    "USSR: Petersburg callback '%s' is not a definition\n",
                    event->callback);
            petersburg_last_error = 1;
            return -1;
        }
        arguments[0] = ussr_integer(event->widget_id);
        argument_count = 1;
        for (value_index = 0; value_index < event->value_count; ++value_index)
            arguments[argument_count++] =
                ussr_integer(event->values[value_index]);
        if (ussr_sched_spawn_func(parent, program, (size_t)function,
                                  arguments, argument_count,
                                  event->callback, 1) < 0)
        {
            petersburg_last_error = 1;
            return -1;
        }
    }
    if (!petersburg_events_delegated)
    {
        petersburg_event_head =
            (petersburg_event_head + petersburg_event_count) %
            (sizeof(petersburg_events) / sizeof(petersburg_events[0]));
        petersburg_event_count = 0;
    }
    if (petersburg_run_requested)
    {
        for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
            if (widget->type == PETERSBURG_WINDOW)
                return 0;
        petersburg_run_requested = 0;
    }
    return 0;
#endif
}

int ussr_petersburg_running(void)
{
#ifdef USSR_WITH_GLFW
    petersburg_widget_t *widget;
    if (!petersburg_run_requested)
        return 0;
    for (widget = petersburg_widgets; widget != NULL; widget = widget->next)
        if (widget->type == PETERSBURG_WINDOW)
            return 1;
#endif
    return 0;
}

void ussr_petersburg_cleanup(void)
{
#ifdef USSR_WITH_GLFW
    while (petersburg_widgets != NULL)
        (void)petersburg_destroy(petersburg_widgets->id);
    while (petersburg_font_count > 0)
    {
        --petersburg_font_count;
        free(petersburg_fonts[petersburg_font_count].data);
        free(petersburg_font_paths[petersburg_font_count]);
    }
#ifndef MOSCOW_GUI_SHIM_H
    if (petersburg_hresize_cursor != NULL)
    {
        glfwDestroyCursor(petersburg_hresize_cursor);
        petersburg_hresize_cursor = NULL;
    }
#endif
    if (petersburg_initialized)
        glfwTerminate();
    petersburg_initialized = 0;
    petersburg_run_requested = 0;
    petersburg_event_head = 0;
    petersburg_event_count = 0;
    petersburg_focus = NULL;
    petersburg_last_error = 0;
    petersburg_events_delegated = 0;
#endif
}

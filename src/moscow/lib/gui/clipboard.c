/* One clipboard for the desktop, independent of window and task ownership. */
static char *desktop_clip_format;
static char *desktop_clip_data;
static char *desktop_clip_text;

static char *desktop_clip_dup(const char *text)
{
    size_t n = strlen(text) + 1;
    char *copy = malloc(n);
    if (copy)
        memcpy(copy, text, n);
    return copy;
}

static int desktop_clip_write(const char *format, const char *data, const char *text)
{
    char *kind, *payload, *plain;
    if (strlen(format) > 64 || strlen(data) > 1048576 || strlen(text) > 1048576)
        return 1;
    kind = desktop_clip_dup(format);
    payload = desktop_clip_dup(data);
    plain = desktop_clip_dup(text);
    if (!kind || !payload || !plain)
    {
        free(kind);
        free(payload);
        free(plain);
        return 1;
    }
    free(desktop_clip_format);
    free(desktop_clip_data);
    free(desktop_clip_text);
    desktop_clip_format = kind;
    desktop_clip_data = payload;
    desktop_clip_text = plain;
    return 0;
}

static const char *desktop_clip_read(const char *format)
{
    if (strcmp(format, "text") == 0)
        return desktop_clip_text;
    if (desktop_clip_format && strcmp(format, desktop_clip_format) == 0)
        return desktop_clip_data;
    return NULL;
}

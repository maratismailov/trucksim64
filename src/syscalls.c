#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

void *memset(void *dst, int c, size_t n) {
    unsigned char *p = (unsigned char *)dst;
    unsigned char v = (unsigned char)c;
    while (n--) *p++ = v;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) *d++ = *s++;
    return dst;
}

typedef struct {
    char  *buf;
    size_t cap;
    size_t pos;
} OutBuf;

static void out_ch(OutBuf *o, char c) {
    if (o->cap > 0u && o->pos + 1u < o->cap) {
        o->buf[o->pos] = c;
    }
    o->pos++;
}

static void out_padded(OutBuf *o, const char *s, int len, int width, bool left, char pad) {
    int pad_n = (width > len) ? (width - len) : 0;
    if (!left) {
        for (int i = 0; i < pad_n; i++) out_ch(o, pad);
    }
    for (int i = 0; i < len; i++) out_ch(o, s[i]);
    if (left) {
        for (int i = 0; i < pad_n; i++) out_ch(o, ' ');
    }
}

static int u32_to_str(uint32_t v, char *tmp) {
    char rev[16];
    int n = 0;
    if (v == 0u) {
        rev[n++] = '0';
    } else {
        while (v > 0u) {
            rev[n++] = (char)('0' + (v % 10u));
            v /= 10u;
        }
    }
    for (int i = 0; i < n; i++) tmp[i] = rev[n - 1 - i];
    return n;
}

int vsnprintf(char *buf, size_t cap, const char *fmt, va_list ap) {
    OutBuf o = { buf, cap, 0u };

    for (const char *p = fmt; *p != '\0'; p++) {
        if (*p != '%') {
            out_ch(&o, *p);
            continue;
        }
        p++;
        if (*p == '%') {
            out_ch(&o, '%');
            continue;
        }

        bool left = false;
        char pad  = ' ';
        while (*p == '-' || *p == '0') {
            if (*p == '-') left = true;
            if (*p == '0' && !left) pad = '0';
            p++;
        }

        int width = 0;
        while (*p >= '0' && *p <= '9') {
            width = width * 10 + (*p - '0');
            p++;
        }

        int prec = -1;
        if (*p == '.') {
            p++;
            prec = 0;
            while (*p >= '0' && *p <= '9') {
                prec = prec * 10 + (*p - '0');
                p++;
            }
        }

        bool is_long = false;
        if (*p == 'l') {
            is_long = true;
            p++;
        }

        char spec = *p;
        if (spec == '\0') break;

        if (spec == 's') {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            int len = 0;
            while (s[len] != '\0') len++;
            if (prec >= 0 && len > prec) len = prec;
            out_padded(&o, s, len, width, left, ' ');
        } else if (spec == 'd' || spec == 'i') {
            int32_t v = is_long ? (int32_t)va_arg(ap, long) : (int32_t)va_arg(ap, int);
            char tmp[20];
            int idx = 0;
            uint32_t uv;
            if (v < 0) {
                tmp[idx++] = '-';
                uv = (uint32_t)(-(v + 1)) + 1u;
            } else {
                uv = (uint32_t)v;
            }
            idx += u32_to_str(uv, &tmp[idx]);
            out_padded(&o, tmp, idx, width, left, pad);
        } else if (spec == 'u') {
            uint32_t uv = is_long ? (uint32_t)va_arg(ap, unsigned long) : (uint32_t)va_arg(ap, unsigned int);
            char tmp[16];
            int len = u32_to_str(uv, tmp);
            out_padded(&o, tmp, len, width, left, pad);
        } else if (spec == 'f') {
            double dv = va_arg(ap, double);
            int p_digits = (prec >= 0) ? prec : 1;
            if (p_digits > 4) p_digits = 4;

            char tmp[32];
            int idx = 0;
            if (dv < 0.0) {
                tmp[idx++] = '-';
                dv = -dv;
            }

            uint32_t scale = 1u;
            for (int i = 0; i < p_digits; i++) scale *= 10u;

            uint32_t scaled = (uint32_t)(dv * (double)scale + 0.5);
            uint32_t ipart  = scaled / scale;
            uint32_t fpart  = scaled % scale;

            idx += u32_to_str(ipart, &tmp[idx]);
            if (p_digits > 0) {
                tmp[idx++] = '.';
                char fbuf[8];
                for (int i = p_digits - 1; i >= 0; i--) {
                    fbuf[i] = (char)('0' + (fpart % 10u));
                    fpart /= 10u;
                }
                for (int i = 0; i < p_digits; i++) {
                    tmp[idx++] = fbuf[i];
                }
            }
            out_padded(&o, tmp, idx, width, left, pad);
        } else {
            out_ch(&o, spec);
        }
    }

    if (o.cap > 0u) {
        size_t end = (o.pos < o.cap) ? o.pos : (o.cap - 1u);
        o.buf[end] = '\0';
    }
    return (int)o.pos;
}

int snprintf(char *buf, size_t cap, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(buf, cap, fmt, ap);
    va_end(ap);
    return r;
}

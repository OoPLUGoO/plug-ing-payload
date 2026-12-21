#include "json_util.h"
#include "common.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *p;
} jparser_t;

static void skip_ws(jparser_t *jp) {
    while (*jp->p == ' ' || *jp->p == '\t' || *jp->p == '\r' || *jp->p == '\n') {
        jp->p++;
    }
}

static jval_t *jval_new(jtype_t t) {
    jval_t *v = (jval_t *)calloc(1, sizeof(jval_t));
    if (v) v->type = t;
    return v;
}

static jval_t *parse_value(jparser_t *jp, int depth);

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static void append_utf8(strbuf_t *sb, uint32_t cp) {
    char buf[4];
    if (cp < 0x80) {
        buf[0] = (char)cp;
        sb_append_n(sb, buf, 1);
    } else if (cp < 0x800) {
        buf[0] = (char)(0xC0 | (cp >> 6));
        buf[1] = (char)(0x80 | (cp & 0x3F));
        sb_append_n(sb, buf, 2);
    } else if (cp < 0x10000) {
        buf[0] = (char)(0xE0 | (cp >> 12));
        buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (cp & 0x3F));
        sb_append_n(sb, buf, 3);
    } else {
        buf[0] = (char)(0xF0 | (cp >> 18));
        buf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        buf[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[3] = (char)(0x80 | (cp & 0x3F));
        sb_append_n(sb, buf, 4);
    }
}

static char *parse_string_raw(jparser_t *jp) {
    if (*jp->p != '"') return NULL;
    jp->p++;
    strbuf_t sb;
    sb_init(&sb, 64);

    while (*jp->p) {
        char c = *jp->p++;
        if (c == '"') {
            return sb.data;
        }
        if (c == '\\') {
            char esc = *jp->p++;
            if (!esc) {
                sb_free(&sb);
                return NULL;
            }
            switch (esc) {
                case '"':  sb_append_char(&sb, '"'); break;
                case '\\': sb_append_char(&sb, '\\'); break;
                case '/':  sb_append_char(&sb, '/'); break;
                case 'b':  sb_append_char(&sb, '\b'); break;
                case 'f':  sb_append_char(&sb, '\f'); break;
                case 'n':  sb_append_char(&sb, '\n'); break;
                case 'r':  sb_append_char(&sb, '\r'); break;
                case 't':  sb_append_char(&sb, '\t'); break;
                case 'u': {
                    int h0 = hex_val(jp->p[0]);
                    int h1 = h0 >= 0 ? hex_val(jp->p[1]) : -1;
                    int h2 = h1 >= 0 ? hex_val(jp->p[2]) : -1;
                    int h3 = h2 >= 0 ? hex_val(jp->p[3]) : -1;
                    if (h3 < 0) {
                        sb_free(&sb);
                        return NULL;
                    }
                    uint32_t cp = ((uint32_t)h0 << 12) | ((uint32_t)h1 << 8) | ((uint32_t)h2 << 4) | (uint32_t)h3;
                    jp->p += 4;
                    append_utf8(&sb, cp);
                    break;
                }
                default:
                    sb_append_char(&sb, esc);
                    break;
            }
        } else {
            sb_append_char(&sb, c);
        }
    }
    sb_free(&sb);
    return NULL;
}

static jval_t *parse_array(jparser_t *jp, int depth) {
    jp->p++; /* '[' */
    jval_t *arr = jval_new(JVAL_ARRAY);
    if (!arr) return NULL;
    skip_ws(jp);
    if (*jp->p == ']') {
        jp->p++;
        return arr;
    }
    while (*jp->p) {
        skip_ws(jp);
        jval_t *item = parse_value(jp, depth + 1);
        if (!item) {
            jval_free(arr);
            return NULL;
        }
        if (arr->u.arr.len == arr->u.arr.cap) {
            size_t nc = arr->u.arr.cap ? arr->u.arr.cap * 2 : 8;
            jval_t **ni = (jval_t **)realloc(arr->u.arr.items, nc * sizeof(jval_t *));
            if (!ni) {
                jval_free(item);
                jval_free(arr);
                return NULL;
            }
            arr->u.arr.items = ni;
            arr->u.arr.cap = nc;
        }
        arr->u.arr.items[arr->u.arr.len++] = item;
        skip_ws(jp);
        if (*jp->p == ',') {
            jp->p++;
        } else if (*jp->p == ']') {
            jp->p++;
            return arr;
        } else {
            jval_free(arr);
            return NULL;
        }
    }
    jval_free(arr);
    return NULL;
}

static jval_t *parse_object(jparser_t *jp, int depth) {
    jp->p++; /* '{' */
    jval_t *obj = jval_new(JVAL_OBJECT);
    if (!obj) return NULL;
    skip_ws(jp);
    if (*jp->p == '}') {
        jp->p++;
        return obj;
    }
    while (*jp->p) {
        skip_ws(jp);
        char *key = parse_string_raw(jp);
        if (!key) {
            jval_free(obj);
            return NULL;
        }
        skip_ws(jp);
        if (*jp->p != ':') {
            free(key);
            jval_free(obj);
            return NULL;
        }
        jp->p++;
        skip_ws(jp);
        jval_t *val = parse_value(jp, depth + 1);
        if (!val) {
            free(key);
            jval_free(obj);
            return NULL;
        }
        if (obj->u.obj.len == obj->u.obj.cap) {
            size_t nc = obj->u.obj.cap ? obj->u.obj.cap * 2 : 8;
            jkv_t *np = (jkv_t *)realloc(obj->u.obj.pairs, nc * sizeof(jkv_t));
            if (!np) {
                free(key);
                jval_free(val);
                jval_free(obj);
                return NULL;
            }
            obj->u.obj.pairs = np;
            obj->u.obj.cap = nc;
        }
        obj->u.obj.pairs[obj->u.obj.len].key = key;
        obj->u.obj.pairs[obj->u.obj.len].val = val;
        obj->u.obj.len++;

        skip_ws(jp);
        if (*jp->p == ',') {
            jp->p++;
        } else if (*jp->p == '}') {
            jp->p++;
            return obj;
        } else {
            jval_free(obj);
            return NULL;
        }
    }
    jval_free(obj);
    return NULL;
}

static jval_t *parse_value(jparser_t *jp, int depth) {
    if (depth > 32) return NULL;
    skip_ws(jp);
    char c = *jp->p;
    if (!c) return NULL;

    if (c == '{') return parse_object(jp, depth);
    if (c == '[') return parse_array(jp, depth);
    if (c == '"') {
        char *s = parse_string_raw(jp);
        if (!s) return NULL;
        jval_t *v = jval_new(JVAL_STR);
        if (!v) {
            free(s);
            return NULL;
        }
        v->u.str = s;
        return v;
    }
    if (strncmp(jp->p, "true", 4) == 0) {
        jp->p += 4;
        jval_t *v = jval_new(JVAL_BOOL);
        if (v) v->u.b = true;
        return v;
    }
    if (strncmp(jp->p, "false", 5) == 0) {
        jp->p += 5;
        jval_t *v = jval_new(JVAL_BOOL);
        if (v) v->u.b = false;
        return v;
    }
    if (strncmp(jp->p, "null", 4) == 0) {
        jp->p += 4;
        return jval_new(JVAL_NULL);
    }
    if (c == '-' || isdigit((unsigned char)c)) {
        char *end = NULL;
        double num = strtod(jp->p, &end);
        if (end == jp->p) return NULL;
        jp->p = end;
        jval_t *v = jval_new(JVAL_NUM);
        if (v) v->u.num = num;
        return v;
    }
    return NULL;
}

jval_t *jval_parse(const char *src) {
    if (!src) return NULL;
    jparser_t jp = { src };
    jval_t *v = parse_value(&jp, 0);
    if (!v) return NULL;
    skip_ws(&jp);
    if (*jp.p != '\0') {
        jval_free(v);
        return NULL;
    }
    return v;
}

void jval_free(jval_t *v) {
    if (!v) return;
    switch (v->type) {
        case JVAL_STR:
            free(v->u.str);
            break;
        case JVAL_ARRAY:
            for (size_t i = 0; i < v->u.arr.len; ++i) {
                jval_free(v->u.arr.items[i]);
            }
            free(v->u.arr.items);
            break;
        case JVAL_OBJECT:
            for (size_t i = 0; i < v->u.obj.len; ++i) {
                free(v->u.obj.pairs[i].key);
                jval_free(v->u.obj.pairs[i].val);
            }
            free(v->u.obj.pairs);
            break;
        default:
            break;
    }
    free(v);
}

const jval_t *jval_get(const jval_t *obj, const char *key) {
    if (!obj || obj->type != JVAL_OBJECT || !key) return NULL;
    for (size_t i = 0; i < obj->u.obj.len; ++i) {
        if (strcmp(obj->u.obj.pairs[i].key, key) == 0) {
            return obj->u.obj.pairs[i].val;
        }
    }
    return NULL;
}

const char *jval_str(const jval_t *v, const char *def) {
    if (!v || v->type != JVAL_STR || !v->u.str) return def;
    return v->u.str;
}

int64_t jval_int(const jval_t *v, int64_t def) {
    if (!v || v->type != JVAL_NUM) return def;
    return (int64_t)v->u.num;
}

bool jval_bool(const jval_t *v, bool def) {
    if (!v || v->type != JVAL_BOOL) return def;
    return v->u.b;
}

void sb_append_json_str(strbuf_t *sb, const char *s) {
    sb_append_char(sb, '"');
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
            unsigned char c = *p;
            if (c == '"') sb_append(sb, "\\\"");
            else if (c == '\\') sb_append(sb, "\\\\");
            else if (c == '\b') sb_append(sb, "\\b");
            else if (c == '\f') sb_append(sb, "\\f");
            else if (c == '\n') sb_append(sb, "\\n");
            else if (c == '\r') sb_append(sb, "\\r");
            else if (c == '\t') sb_append(sb, "\\t");
            else if (c < 0x20) {
                char esc[8];
                snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
                sb_append(sb, esc);
            } else {
                sb_append_char(sb, (char)c);
            }
        }
    }
    sb_append_char(sb, '"');
}

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    JVAL_NULL = 0,
    JVAL_BOOL,
    JVAL_NUM,
    JVAL_STR,
    JVAL_ARRAY,
    JVAL_OBJECT
} jtype_t;

typedef struct jval jval_t;

typedef struct {
    char   *key;
    jval_t *val;
} jkv_t;

struct jval {
    jtype_t type;
    union {
        bool    b;
        double  num;
        char   *str;
        struct {
            jval_t **items;
            size_t   len;
            size_t   cap;
        } arr;
        struct {
            jkv_t  *pairs;
            size_t  len;
            size_t  cap;
        } obj;
    } u;
};

jval_t *jval_parse(const char *src);
void    jval_free(jval_t *v);

const jval_t *jval_get(const jval_t *obj, const char *key);
const char   *jval_str(const jval_t *v, const char *def);
int64_t       jval_int(const jval_t *v, int64_t def);
bool          jval_bool(const jval_t *v, bool def);

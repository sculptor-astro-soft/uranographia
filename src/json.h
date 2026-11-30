/* Minimal JSON reader: enough for the styles, GeoJSON and outline files. */
#ifndef URA_JSON_H
#define URA_JSON_H

typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } JType;

typedef struct JVal {
    JType type;
    double num;          /* J_NUM, J_BOOL (0/1) */
    char *str;           /* J_STR */
    int n;               /* J_ARR, J_OBJ: number of items */
    struct JVal **items; /* J_ARR, J_OBJ values */
    char **keys;         /* J_OBJ keys */
} JVal;

JVal *json_parse(const char *text);
JVal *json_load(const char *path);
void json_free(JVal *v);

JVal *json_get(const JVal *obj, const char *key);
JVal *json_at(const JVal *arr, int i);
int json_len(const JVal *v);
double json_num(const JVal *v, double def);
int json_bool(const JVal *v, int def);
const char *json_str(const JVal *v, const char *def);
int json_is(const JVal *v, JType t);

#endif

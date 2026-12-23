/*
 * Test: clases.txt has one class name of the game per line; their fields
 * (with offsets) and methods (with addresses and parameters) go to the log.
 */
#include "na_dump.h"
#include "na_modules.h"
#include "utils/logger.h"

#include <stdio.h>
#include <string.h>

#ifndef NA_RELEASE
#define API(ret, name, ...) ret (*name)(__VA_ARGS__) = (void *)na_module_symbol(NA_LIB_IL2CPP, "il2cpp_" #name)

void na_dump_classes(void) {
    FILE *f = fopen(DATA_PATH "clases.txt", "r");
    if (!f) return;
    API(void *, domain_get, void);
    API(void **, domain_get_assemblies, void *, size_t *);
    API(void *, assembly_get_image, void *);
    API(void *, class_from_name, void *, const char *, const char *);
    API(void *, class_get_parent, void *);
    API(const char *, class_get_name, void *);
    API(void *, class_get_fields, void *, void **);
    API(const char *, field_get_name, void *);
    API(size_t, field_get_offset, void *);
    API(int, field_get_flags, void *);
    API(void *, field_get_type, void *);
    API(char *, type_get_name, void *);
    API(void *, class_get_methods, void *, void **);
    API(const char *, method_get_name, void *);
    API(uint32_t, method_get_param_count, void *);
    API(void *, method_get_param, void *, uint32_t);
    API(void *, method_get_return_type, void *);
    size_t n = 0;
    void **as = domain_get_assemblies(domain_get(), &n);
    char name[128];
    while (fscanf(f, "%127s", name) == 1) {
        void *c = NULL;
        for (size_t i = 0; i < n && !c; i++) c = class_from_name(assembly_get_image(as[i]), "", name);
        if (!c) {
            l_info("[CLASS] %s: not found", name);
            continue;
        }
        void *parent = class_get_parent(c);
        l_info("[CLASS] %s : %s", name, parent ? class_get_name(parent) : "-");
        void *it = NULL, *x;
        while ((x = class_get_fields(c, &it)))
            l_info("[CLASS]   %s%s %s @0x%x", field_get_flags(x) & 0x10 ? "static " : "",
                   type_get_name(field_get_type(x)), field_get_name(x), (unsigned)field_get_offset(x));
        it = NULL;
        while ((x = class_get_methods(c, &it))) {
            char params[256] = "";
            for (uint32_t i = 0; i < method_get_param_count(x); i++) {
                strncat(params, i ? ", " : "", sizeof(params) - strlen(params) - 1);
                strncat(params, type_get_name(method_get_param(x, i)), sizeof(params) - strlen(params) - 1);
            }
            l_info("[CLASS]   I+%x %s %s(%s)", *(uint32_t *)x - (unsigned)na_libs[NA_LIB_IL2CPP].load_addr,
                   type_get_name(method_get_return_type(x)), method_get_name(x), params);
        }
    }
    fclose(f);
}
#else
void na_dump_classes(void) {}
#endif

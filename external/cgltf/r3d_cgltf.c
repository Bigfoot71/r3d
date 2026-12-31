/* r3d_cgltf.c -- cgltf implementation with prefixed symbols */

#ifdef _MSC_VER
#   pragma warning(push, 0)
#endif

// atof() depends on the locale of the program, a comma can be expected instead of the dot
double r3d_loader_atof(const char* text);
#define CGLTF_ATOF(text) r3d_loader_atof(text)

#define CGLTF_IMPLEMENTATION
#include "./r3d_cgltf.h"

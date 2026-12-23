/* crt.h: as funções de C que o TG98.C usa no Windows NT PowerPC (crt.c). Os cabeçalhos padrão levam todos para cá. */
#ifndef CRT_H
#define CRT_H
#include <stddef.h>
#include <stdarg.h>
int sprintf(char *out, const char *format, ...);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
int stricmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
char *strcpy(char *to, const char *from);
char *strncpy(char *to, const char *from, size_t n);
char *strcat(char *to, const char *from);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strpbrk(const char *s, const char *set);
char *strstr(const char *s, const char *find);
void *memcpy(void *to, const void *from, size_t n);
void *memmove(void *to, const void *from, size_t n);
void *memset(void *to, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
int atoi(const char *s);
double atof(const char *s);
void *malloc(size_t n);
void *calloc(size_t n, size_t size);
void *realloc(void *p, size_t n);
void free(void *p);
void qsort(void *base, size_t n, size_t size, int (*compare)(const void *, const void *));
int abs(int v);
double fabs(double v);
double floor(double v);
double fmod(double a, double b);
double sin(double v);
double cos(double v);
#endif

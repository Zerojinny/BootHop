#pragma once
#include <cstdio>
extern int failures;
#define CHECK(x) do { if (!(x)) { failures++; printf("FAILED %s(%d): %s\n", __FILE__, __LINE__, #x); } } while (0)

/* Mini-outil de test : un compilateur C suffit. */
#ifndef CHECK_H
#define CHECK_H
#include <stdio.h>
static int g_checks, g_failed;
#define CHECK(cond)                                                    \
  do {                                                                 \
    g_checks++;                                                        \
    if (!(cond)) {                                                     \
      g_failed++;                                                      \
      printf("ECHEC %s:%d %s : %s\n", __FILE__, __LINE__, __func__, #cond); \
    }                                                                  \
  } while (0)
#define REPORT()                                                       \
  (printf("%s : %d verifications, %d echec(s)\n", __FILE__, g_checks, g_failed), g_failed ? 1 : 0)
#endif

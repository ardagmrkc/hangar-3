/*
 * olcum_host.h - PC'de BFS sayaclari (olcum_host.c)
 */
#ifndef OLCUM_HOST_H
#define OLCUM_HOST_H

#include <stdint.h>

typedef struct
{
    uint32_t bfs;           /* bfs_olcum_bitir cagrisi */
    uint32_t is;            /* bfs_olcum_is cagrisi    */
    uint32_t is_bfs_max;
    uint32_t an_us;         /* simulasyon saati (dunya_adim ilerletir) */
} olcum_host_t;

extern olcum_host_t g_olcum_host;

#endif /* OLCUM_HOST_H */

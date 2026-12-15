/*
 * bfs_olcum.h - F8: yol planlama (BFS) olcumu
 *
 * Davranis kodu (kartta robot gorevi, PC'de testler ve simulator) her BFS'i
 * bfs_olcum_basla / bfs_olcum_bitir arasina alir. Kartta (wcet.c) sure
 * gorevin kendi calisma suresidir: wcet'in suren is icin topladigi C'nin iki
 * okumasi arasindaki fark; ust oncelikli gorevlerin ve kesmelerin girisimi
 * sayilmaz. PC'de (tests/host/olcum_host.c) yalnizca cagrilar sayilir.
 *
 * bfs_olcum_is: bir planlayici isinde (robotun bir yol istegi) yapilan
 * BFS sayisi.
 *
 * bfs_olcum_an / bfs_olcum_us: planlayici bekleme suresi (istekten sonuca)
 * icin serbest kosan sayac ve farkin mikrosaniyesi. Kartta DWT dongu
 * sayaci (400 MHz'de 10,7 s'de doner; fark dogru kalir), PC'de simulasyon
 * saati (us).
 */
#ifndef BFS_OLCUM_H
#define BFS_OLCUM_H

#include <stdint.h>

uint32_t bfs_olcum_basla(void);
void bfs_olcum_bitir(uint32_t baslangic);
void bfs_olcum_is(uint32_t n);
uint32_t bfs_olcum_an(void);
uint32_t bfs_olcum_us(uint32_t fark);

#endif /* BFS_OLCUM_H */

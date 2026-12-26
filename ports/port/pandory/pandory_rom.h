/* pandory_rom.h  Reading the songs from the card ahead of the game (pandory_rom.c) */
#ifndef PANDORY_ROM_H
#define PANDORY_ROM_H
#include <stdint.h>

#define PANDORY_SONG_KEPT 0x40000u      /* a song's start kept in memory: about 6 s of it */
#define PANDORY_SONG_AHEAD 0x40000u     /* and what is read ahead of where it plays */

void pandory_rom_opened(int fd, const uint8_t* map, uint32_t size);
void pandory_rom_closing(void);         /* before the image is unmapped and closed */
void pandory_rom_ahead(uint32_t at, uint32_t size);
uint32_t s3l_song_at(uint32_t i);       /* snd/s3l.c: where song i is in the ROM, 0 past the last */
#endif

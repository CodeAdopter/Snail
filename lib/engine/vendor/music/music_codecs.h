/* The declarations of stb_vorbis and dr_mp3 for audio/music_codecs.snail. Their code is in
   lib/music_codecs.lib, built from music_codecs.c as README.md shows. */
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"

/* Both decoders in one object, built into lib/music_codecs.lib as README.md shows. Kept out of the
   program's own C so their many short static names never meet a Snail name. */
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#define DR_MP3_NO_STDIO
#define DR_MP3_FLOAT_OUTPUT
#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"

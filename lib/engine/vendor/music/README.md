# Music decoders

`stb_vorbis.c` (v1.22, https://github.com/nothings/stb) decodes Ogg Vorbis and `dr_mp3.h`
(v0.7.4, https://github.com/mackron/dr_libs) decodes MP3. Both are public domain or MIT; their
terms are in `LICENSE.txt` and at the end of each file. `audio/music_codecs.snail` binds the parts
the music streams use, declared in `music_codecs.h`.

They are compiled once into `lib/music_codecs.lib` rather than into each program's C, so their
many short static names never meet a Snail name and no build pays for them again. Built for any
x86-64 CPU, with floats rounded where they are written, from this folder with clang and llvm-lib
(LLVM 19 or later):

```
clang -O2 -std=gnu17 -ffp-contract=off -fno-asynchronous-unwind-tables -DNDEBUG -w -c music_codecs.c -o music_codecs.o
llvm-lib /out:lib/music_codecs.lib music_codecs.o
```

The library is for Windows; `lib/engine` does not yet build on Linux.

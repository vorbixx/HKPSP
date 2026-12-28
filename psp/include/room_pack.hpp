#pragma once
#include <string>

namespace hkpsp::room_pack {
// scenes/<room>/room.pack (tools/psp/room_packs.py): the room's small files and the heads of its picture pages in
// one file. Every open costs 30-40 ms on the memory stick and a room change made 60-90 of them (PSP-1000,
// 2026-12-28: 28 files of 8-400 bytes took 1.2 s). Between open and close, fopen of the calling thread answers
// from the pack: a packed file from memory, a name the room folder does not have with "no such file".
// Without a pack every file is opened from the card as before.
#ifdef __PSP__
void open(const std::string& sceneRoot,const char* scene);
void close();
// While set, a packed page head (size, palette) answers for the whole page file.
extern bool headsOnly;
struct HeadsOnly {bool before;explicit HeadsOnly(bool on):before(headsOnly){headsOnly=on;}~HeadsOnly(){headsOnly=before;}};
#else
inline void open(const std::string&,const char*){}
inline void close(){}
struct HeadsOnly {explicit HeadsOnly(bool){}};
#endif
struct Session {
    Session(const std::string& sceneRoot,const char* scene){open(sceneRoot,scene);}
    ~Session(){close();}
};
}

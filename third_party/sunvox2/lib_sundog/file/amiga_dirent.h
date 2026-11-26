// Selecta port (I1503A-TP-sunvox): libnix has no <dirent.h>. Directory listing is not used when SunVox only loads
// songs through a file name or memory block, so these stubs report an empty directory.
#pragma once
struct dirent { char d_name[ 256 ]; };
typedef struct { int unused; } DIR;
static inline DIR* opendir( const char* ) { return 0; }
static inline struct dirent* readdir( DIR* ) { return 0; }
static inline int closedir( DIR* ) { return 0; }

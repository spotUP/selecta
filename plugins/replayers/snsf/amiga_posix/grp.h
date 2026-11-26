#pragma once
struct group { char* gr_name; unsigned gr_gid; };
#ifdef __cplusplus
extern "C" {
#endif
struct group* getgrgid(unsigned);
struct group* getgrnam(const char*);
#ifdef __cplusplus
}
#endif

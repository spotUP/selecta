#pragma once
struct passwd { char* pw_name; char* pw_dir; unsigned pw_uid; unsigned pw_gid; };
#ifdef __cplusplus
extern "C" {
#endif
struct passwd* getpwuid(unsigned);
struct passwd* getpwnam(const char*);
#ifdef __cplusplus
}
#endif

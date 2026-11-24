Declaration-only POSIX headers for compiling the vendored bsnes nall headers with the Amiga toolchain (I1503A).
nall/platform.hpp includes them unconditionally; the functions that use them are inline and never emitted or called by the SNSF
core (no sockets, dl, passwd lookups), so nothing here is linked.

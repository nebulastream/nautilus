/* Preloaded into a test (LD_PRELOAD): a system that gives the process no executable memory once it is loaded. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <sys/mman.h>

typedef void* (*Mmap)(void*, size_t, int, int, int, off_t);
typedef int (*Mprotect)(void*, size_t, int);

void* mmap(void* address, size_t length, int protection, int flags, int fd, off_t offset) {
	if ((protection & PROT_EXEC) != 0) {
		errno = EPERM;
		return MAP_FAILED;
	}
	return ((Mmap) dlsym(RTLD_NEXT, "mmap"))(address, length, protection, flags, fd, offset);
}

/* glibc's name of mmap() in a file compiled for 64-bit offsets, as AsmJit's is. */
void* mmap64(void* address, size_t length, int protection, int flags, int fd, off_t offset) {
	if ((protection & PROT_EXEC) != 0) {
		errno = EPERM;
		return MAP_FAILED;
	}
	return ((Mmap) dlsym(RTLD_NEXT, "mmap64"))(address, length, protection, flags, fd, offset);
}

int mprotect(void* address, size_t length, int protection) {
	if ((protection & PROT_EXEC) != 0) {
		errno = EPERM;
		return -1;
	}
	return ((Mprotect) dlsym(RTLD_NEXT, "mprotect"))(address, length, protection);
}

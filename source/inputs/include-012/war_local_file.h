#ifndef WAR_LOCAL_FILE_H
#define WAR_LOCAL_FILE_H
#include <stdbool.h>
#include <stddef.h>
/* Fixed-size owned buffers, local controlled directories, transactional writes.
   A missing file returns success with zero bytes. No parent is created. */
bool war_local_read(const char *path,void *out,size_t capacity,size_t *bytes);
bool war_local_write(const char *path,const void *data,size_t bytes);
#endif

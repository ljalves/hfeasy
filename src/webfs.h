#ifndef _WEBFS_H_
#define _WEBFS_H_

#include "hfeasy.h"

typedef struct {
    uint32_t data_off;
    uint32_t size;
} webfs_file_t;


void USER_FUNC webfs_init(void);
int webfs_open(char *name, webfs_file_t *f);
int webfs_read(webfs_file_t *f, uint32_t pos, void *buf, uint32_t n);

#endif  /* _WEBFS_H_ */

#ifndef MIKUPAN_FILE_LOADING_H
#define MIKUPAN_FILE_LOADING_H

#include <string>

/* The file-I/O C interface and its directory-entry types have a single
   definition in mikupan_file_c.h; include it instead of duplicating them. */
#include "mikupan_file_c.h"

#ifdef __cplusplus
extern "C" {
#endif
/// Directory that contains the bundled `resources/` folder, with a trailing
/// separator. Wraps SDL_GetBasePath() and corrects it on platforms where that
/// does not point at the executable's own directory (see the implementation
/// for the macOS case). Never returns NULL.
const char *MikuPan_GetBaseDirectory(void);
#ifdef __cplusplus
}
#endif

std::string MikuPan_GetRelativePath(const char* path);

#endif//MIKUPAN_FILE_LOADING_H

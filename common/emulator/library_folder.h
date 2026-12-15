/* Directory source shared by all console frontends. GPL-2.0-or-later. */
#include "../pxa_directory_grant.h"

enum { ROM_LIBRARY_PRIVATE, ROM_LIBRARY_MEDIA, ROM_LIBRARY_FOLDER, ROM_LIBRARY_SOURCES };
static pxa_directory_grant_t library_folder;
static bool library_folder_fresh, library_folder_waiting;

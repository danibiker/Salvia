/* Ver coredll_compat.h. Igual que en libcurl: nombre vacio. */
#include "coredll_compat.h"

int WSAAPI gethostname(char *name, int namelen)
{
	if (name && namelen > 0)
		name[0] = '\0';
	return 0;
}

/* Ver coredll_compat.h. in_addr -> "a.b.c.d" (buffer estatico, como el original). */
#include "coredll_compat.h"
#include <stdio.h>

char *inet_ntoa(struct in_addr in)
{
	static char buffer[32];

	sprintf_s(buffer, sizeof(buffer), "%d.%d.%d.%d",
		in.S_un.S_un_b.s_b1, in.S_un.S_un_b.s_b2,
		in.S_un.S_un_b.s_b3, in.S_un.S_un_b.s_b4);
	return buffer;
}

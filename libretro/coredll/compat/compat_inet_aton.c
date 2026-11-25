/* Ver coredll_compat.h. "a.b.c.d" -> in_addr; 0 si no es una IPv4. */
#include "coredll_compat.h"
#include <stdio.h>

int inet_aton(const char *cp, struct in_addr *inp)
{
	unsigned int b1, b2, b3, b4;

	if (!cp || !inp || sscanf_s(cp, "%u.%u.%u.%u", &b1, &b2, &b3, &b4) != 4)
		return 0;
	if (b1 > 255 || b2 > 255 || b3 > 255 || b4 > 255)
		return 0;
	inp->S_un.S_un_b.s_b1 = (unsigned char)b1;
	inp->S_un.S_un_b.s_b2 = (unsigned char)b2;
	inp->S_un.S_un_b.s_b3 = (unsigned char)b3;
	inp->S_un.S_un_b.s_b4 = (unsigned char)b4;
	return 1;
}

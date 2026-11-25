/* Ver coredll_compat.h. Solo IPv4: la 360 no tiene AF_INET6 aqui. */
#include "coredll_compat.h"

int inet_pton(int af, const char *src, void *dst)
{
	if (af != AF_INET)
		return -1;
	if (!src || !dst)
		return 0;
	return inet_aton(src, (struct in_addr *)dst);
}

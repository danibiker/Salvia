/* Ver coredll_compat.h. Sin DNS inverso en la 360: el nombre es la propia IP
   (la de Salvia pregunta con curl, que una DLL de core no tiene). */
#include "coredll_compat.h"
#include <stdio.h>

struct hostent *gethostbyaddr(const char *addr, int len, int type)
{
	static struct hostent h;
	static char name[32];
	static unsigned long address;
	static char *addr_list[2];
	static char *aliases[1] = { NULL };
	const struct in_addr *in = (const struct in_addr *)addr;

	if (!addr || type != AF_INET || len != sizeof(struct in_addr))
		return NULL;

	sprintf_s(name, sizeof(name), "%d.%d.%d.%d",
		in->S_un.S_un_b.s_b1, in->S_un.S_un_b.s_b2,
		in->S_un.S_un_b.s_b3, in->S_un.S_un_b.s_b4);
	address = in->s_addr;
	addr_list[0] = (char *)&address;
	addr_list[1] = NULL;

	h.h_name = name;
	h.h_aliases = aliases;
	h.h_addrtype = AF_INET;
	h.h_length = sizeof(struct in_addr);
	h.h_addr_list = addr_list;
	return &h;
}

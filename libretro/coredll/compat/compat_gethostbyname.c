/* Ver coredll_compat.h. DNS con XNetDnsLookup, como el de libcurl
   (libs/curl/lib/xbox360_compat.c). */
#include "coredll_compat.h"
#include <string.h>

static struct hostent s_he;
static char s_name[256];
static char *s_aliases[1] = { NULL };
static IN_ADDR s_hostAddr;
static char *s_addr_list[2];

static int dnsLookup(const char *host, IN_ADDR *out)
{
	XNDNS *dns = NULL;
	WSAEVENT ev = WSACreateEvent();
	int ok;

	if (ev == WSA_INVALID_EVENT)
		return -1;
	if (XNetDnsLookup(host, ev, &dns) != 0) {
		WSACloseEvent(ev);
		return -1;
	}
	while (dns->iStatus == WSAEINPROGRESS)
		WSAWaitForMultipleEvents(1, &ev, FALSE, 100, FALSE);
	WSACloseEvent(ev);

	ok = dns->iStatus == 0 && dns->cina > 0;
	if (ok)
		*out = dns->aina[0];
	XNetDnsRelease(dns);
	return ok ? 0 : -1;
}

struct hostent *gethostbyname(const char *name)
{
	IN_ADDR addr;

	if (!name)
		return NULL;
	/* Una IP no pasa por el DNS */
	if (!inet_aton(name, &addr) && dnsLookup(name, &addr) != 0)
		return NULL;

	strncpy(s_name, name, sizeof(s_name) - 1);
	s_name[sizeof(s_name) - 1] = '\0';
	s_hostAddr = addr;
	s_addr_list[0] = (char *)&s_hostAddr;
	s_addr_list[1] = NULL;

	s_he.h_name = s_name;
	s_he.h_aliases = s_aliases;
	s_he.h_addrtype = AF_INET;
	s_he.h_length = sizeof(IN_ADDR);
	s_he.h_addr_list = s_addr_list;
	return &s_he;
}

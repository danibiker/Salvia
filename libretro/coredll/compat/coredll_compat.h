/* Funciones que el XDK no trae y que algunos cores usan en la 360.

   En las configuraciones de un solo core las da Salvia (src/http/httputil.cpp)
   o libcurl (libs/curl/lib/xbox360_compat.c), enlazadas en el mismo
   ejecutable. Un core en DLL no ve los simbolos del ejecutable, asi que las
   lleva coredll_compat.lib: una funcion por fichero, para que el enlazador
   solo meta en cada DLL las que le falten y no choque con las que el core
   ya defina. */
#ifndef COREDLL_COMPAT_H
#define COREDLL_COMPAT_H

#include <xtl.h>
#include <winsockx.h>

/* winsockx.h no declara struct hostent */
#ifndef _HOSTENT_DEFINED
#define _HOSTENT_DEFINED
struct hostent {
	char  *h_name;
	char **h_aliases;
	short  h_addrtype;
	short  h_length;
	char **h_addr_list;
};
#define h_addr h_addr_list[0]
#endif

int inet_aton(const char *cp, struct in_addr *inp);


#endif

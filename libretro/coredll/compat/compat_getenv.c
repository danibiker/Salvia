/* La 360 no tiene variables de entorno (ver coredll_compat.h). Sin stdlib.h:
   alli getenv esta marcada como no soportada en el XDK. */
char *getenv(const char *name)
{
	(void)name;
	return 0;
}

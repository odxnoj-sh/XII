#ifndef XII_PORT_LIBINTL_H
#define XII_PORT_LIBINTL_H
#define gettext(text) ((char *)(text))
#define textdomain(name) ((char *)(name))
#define bindtextdomain(name,where) ((char *)(where))
#endif

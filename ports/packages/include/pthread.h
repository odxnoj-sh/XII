#ifndef XII_PORT_PTHREAD_H
#define XII_PORT_PTHREAD_H
#include <errno.h>
#include <stddef.h>
typedef void *pthread_t;
typedef int pthread_attr_t,pthread_mutex_t,pthread_mutexattr_t,pthread_once_t,pthread_cond_t;
typedef struct { const void *value; } *pthread_key_t;
#define PTHREAD_MUTEX_INITIALIZER 0
#define PTHREAD_ONCE_INIT 0
void *calloc(size_t,size_t);
void free(void *);
static inline int pthread_create(pthread_t *t,const pthread_attr_t *a,void *(*run)(void *),void *arg)
{
	(void)a;
	*t=run(arg);
	return 0;
}
static inline int pthread_join(pthread_t t,void **result) { if (result) *result=t; return 0; }
static inline int pthread_mutex_init(pthread_mutex_t *m,const pthread_mutexattr_t *a) { (void)a; *m=0; return 0; }
static inline int pthread_mutex_destroy(pthread_mutex_t *m) { (void)m; return 0; }
static inline int pthread_mutex_lock(pthread_mutex_t *m) { (void)m; return 0; }
static inline int pthread_mutex_unlock(pthread_mutex_t *m) { (void)m; return 0; }
static inline int pthread_once(pthread_once_t *once,void (*run)(void))
{
	if (!*once) { *once=1; run(); }
	return 0;
}
static inline int pthread_key_create(pthread_key_t *key,void (*end)(void *))
{
	(void)end;
	*key=calloc(1,sizeof(**key));
	return *key ? 0 : ENOMEM;
}
static inline int pthread_key_delete(pthread_key_t key) { free(key); return 0; }
static inline int pthread_setspecific(pthread_key_t key,const void *value) { key->value=value; return 0; }
static inline void *pthread_getspecific(pthread_key_t key) { return (void *)key->value; }
#endif

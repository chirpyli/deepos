#ifndef _STRING_H_
#define _STRING_H_

#ifndef NULL
#define NULL ((void *) 0)
#endif

#ifndef _SIZE_T
#define _SIZE_T
typedef unsigned int size_t;
#endif

/*
 * 这些函数原来用内联汇编 + rep 串指令实现，指令会改写 esi/edi/ecx，
 * 但 0.11 把它们只声明为输入操作数。现代 GCC 据此认为寄存器不变，
 * 在循环/连续调用中不会重新装载，导致拷贝或比较用错地址
 * （实测覆盖 task_struct、目录项匹配失败、页表被写坏）。
 * 这里全部改成纯 C 实现：正确性优先，这些路径不是性能瓶颈。
 */

extern inline char * strcpy(char * dest,const char *src)
{
	char * tmp = dest;

	while ((*dest++ = *src++) != '\0')
		;
	return tmp;
}

extern inline char * strncpy(char * dest,const char *src,int count)
{
	char * tmp = dest;

	while (count-- > 0) {
		if ((*dest++ = *src++) == '\0')
			break;
	}
	while (count-- > 0)
		*dest++ = '\0';
	return tmp;
}

extern inline char * strcat(char * dest,const char * src)
{
	char * tmp = dest;

	while (*dest)
		dest++;
	while ((*dest++ = *src++) != '\0')
		;
	return tmp;
}

extern inline char * strncat(char * dest,const char * src,int count)
{
	char * tmp = dest;

	while (*dest)
		dest++;
	while (count-- > 0) {
		if ((*dest++ = *src++) == '\0')
			break;
	}
	*dest = '\0';
	return tmp;
}

extern inline int strcmp(const char * cs,const char * ct)
{
	register unsigned char c1, c2;

	while (1) {
		c1 = (unsigned char) *cs++;
		c2 = (unsigned char) *ct++;
		if (c1 != c2)
			return c1 - c2;
		if (!c1)
			return 0;
	}
}

extern inline int strncmp(const char * cs,const char * ct,int count)
{
	register unsigned char c1, c2;

	while (count-- > 0) {
		c1 = (unsigned char) *cs++;
		c2 = (unsigned char) *ct++;
		if (c1 != c2)
			return c1 - c2;
		if (!c1)
			break;
	}
	return 0;
}

extern inline char * strchr(const char * s,char c)
{
	for (; *s ; s++)
		if (*s == c)
			return (char *) s;
	return NULL;
}

extern inline char * strrchr(const char * s,char c)
{
	const char * found = NULL;

	for (; *s ; s++)
		if (*s == c)
			found = s;
	return (char *) found;
}

extern inline int strspn(const char * cs, const char * ct)
{
	int res = 0;
	const char * p;

	for (; *cs ; cs++, res++) {
		for (p = ct ; *p ; p++)
			if (*p == *cs)
				break;
		if (!*p)
			break;
	}
	return res;
}

extern inline int strcspn(const char * cs, const char * ct)
{
	int res = 0;
	const char * p;

	for (; *cs ; cs++, res++) {
		for (p = ct ; *p ; p++)
			if (*p == *cs)
				break;
		if (*p)
			break;
	}
	return res;
}

extern inline char * strpbrk(const char * cs,const char * ct)
{
	const char * p;

	for (; *cs ; cs++)
		for (p = ct ; *p ; p++)
			if (*p == *cs)
				return (char *) cs;
	return NULL;
}

extern inline char * strstr(const char * cs,const char * ct)
{
	const char * s, * c;

	if (!*ct)
		return (char *) cs;
	for (; *cs ; cs++) {
		for (s = cs, c = ct ; *c ; s++, c++)
			if (*s != *c)
				break;
		if (!*c)
			return (char *) cs;
	}
	return NULL;
}

extern inline int strlen(const char * s)
{
	const char * p = s;

	while (*p)
		p++;
	return p - s;
}

extern inline char * strtok(char * s,const char * ct)
{
	static char * ___strtok = NULL;
	char * start;

	if (!s)
		s = ___strtok;
	if (!s)
		return NULL;
	while (*s && strchr(ct, *s))
		s++;
	if (!*s) {
		___strtok = NULL;
		return NULL;
	}
	start = s;
	while (*s && !strchr(ct, *s))
		s++;
	if (*s) {
		*s++ = '\0';
		___strtok = s;
	} else
		___strtok = NULL;
	return start;
}

extern inline void * memcpy(void * dest,const void * src, int n)
{
	char * d = (char *) dest;
	const char * s = (const char *) src;

	while (n-- > 0)
		*d++ = *s++;
	return dest;
}

extern inline void * memmove(void * dest,const void * src, int n)
{
	char * d = (char *) dest;
	const char * s = (const char *) src;

	if (d < s)
		while (n-- > 0)
			*d++ = *s++;
	else {
		d += n;
		s += n;
		while (n-- > 0)
			*--d = *--s;
	}
	return dest;
}

extern inline int memcmp(const void * cs,const void * ct,int count)
{
	const unsigned char * s1 = (const unsigned char *) cs;
	const unsigned char * s2 = (const unsigned char *) ct;

	while (count-- > 0) {
		if (*s1 != *s2)
			return *s1 - *s2;
		s1++;
		s2++;
	}
	return 0;
}

extern inline void * memchr(const void * cs,char c,int count)
{
	const char * s = (const char *) cs;

	while (count-- > 0) {
		if (*s == c)
			return (void *) s;
		s++;
	}
	return NULL;
}

extern inline void * memset(void * s,char c,int count)
{
	char * p = (char *) s;

	while (count-- > 0)
		*p++ = c;
	return s;
}

#endif

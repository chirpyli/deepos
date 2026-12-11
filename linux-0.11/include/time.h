#ifndef _TIME_H
#define _TIME_H

/*
 * 时间头文件：定义时间类型、时间结构 tm 以及时间操作函数的原型。
 */
#ifndef _TIME_T
#define _TIME_T
typedef long time_t; // 时间类型，以秒计
#endif

#ifndef _SIZE_T
#define _SIZE_T
typedef unsigned int size_t; // sizeof 返回的类型
#endif

#define CLOCKS_PER_SEC 100 // 每秒的时钟滴答数

typedef long clock_t; // 处理器时间类型（时钟滴答数）

/* 分解时间结构：把时间拆分为年、月、日、时、分、秒等成分 */
struct tm {
	int tm_sec;   // 秒（0~61，允许闰秒）
	int tm_min;   // 分（0~59）
	int tm_hour;  // 时（0~23）
	int tm_mday;  // 一个月中的第几天（1~31）
	int tm_mon;   // 月份（0~11）
	int tm_year;  // 年份（从 1900 年算起）
	int tm_wday;  // 一周中的第几天（0~6，0 为星期日）
	int tm_yday;  // 一年中的第几天（0~365）
	int tm_isdst; // 夏令时标志（正数表示有效，0 表示无效，负数表示不知道）
};

clock_t clock(void); // 返回进程所用的处理器时间
time_t time(time_t * tp); // 返回当前时间（秒数），若 tp 非空则同时写入该处
double difftime(time_t time2, time_t time1); // 计算两个时刻之差（秒）
time_t mktime(struct tm * tp); // 把本地时间结构转换为 time_t

char * asctime(const struct tm * tp); // 把 tm 结构转换为字符串
char * ctime(const time_t * tp); // 把 time_t 转换为字符串
struct tm * gmtime(const time_t *tp); // 把 time_t 转换为 UTC（格林尼治）时间结构
struct tm *localtime(const time_t * tp); // 把 time_t 转换为本地时间结构
size_t strftime(char * s, size_t smax, const char * fmt, const struct tm * tp); // 按格式串格式化时间
void tzset(void); // 从环境变量中读取并设置时区信息

#endif

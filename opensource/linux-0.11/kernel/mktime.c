/*
 *  linux/kernel/mktime.c
 *
 *  (C) 1991  Linus Torvalds
 */

#include <time.h>

/*
 * This isn't the library routine, it is only used in the kernel.
 * as such, we don't care about years<1970 etc, but assume everything
 * is ok. Similarly, TZ etc is happily ignored. We just do everything
 * as easily as possible. Let's find something public for the library
 * routines (although I think minix times is public).
 */
/*
 * PS. I hate whoever though up the year 1970 - couldn't they have gotten
 * a leap-year instead? I also hate Gregorius, pope or no. I'm grumpy.
 */
/*
 * 中文说明：这不是标准 C 库函数，而是内核专用版本。它只处理 1970 年以后的
 * 日期，忽略时区和夏令时，把 struct tm 表示的时间转换为 UNIX 时间戳。
 */
/* 依次定义 1 分钟、1 小时、1 天和 1 年（平年）所对应的秒数。 */
#define MINUTE 60
#define HOUR (60*MINUTE)
#define DAY (24*HOUR)
#define YEAR (365*DAY)

/* interestingly, we assume leap-years */
/*
 * 以 1 月为基准，记录各月份第一天距当年年初的秒数；这里按 2 月有 29 天计算。
 */
static int month[12] = {
	0,
	DAY*(31),
	DAY*(31+29),
	DAY*(31+29+31),
	DAY*(31+29+31+30),
	DAY*(31+29+31+30+31),
	DAY*(31+29+31+30+31+30),
	DAY*(31+29+31+30+31+30+31),
	DAY*(31+29+31+30+31+30+31+31),
	DAY*(31+29+31+30+31+30+31+31+30),
	DAY*(31+29+31+30+31+30+31+31+30+31),
	DAY*(31+29+31+30+31+30+31+31+30+31+30)
};

/**
 * kernel_mktime - 把 struct tm 表示的时间转换为 UNIX 时间戳
 * @tm: 已由 init/main.c 从 CMOS 读取并填充的时间结构
 *
 * 计算从 1970-01-01 00:00:00 到 tm 所表示时刻经过的秒数，作为内核时间。
 * 这是内核专用版本，假定年份不早于 1970，忽略时区和夏令时。
 *
 * Return: 自 1970-01-01 00:00:00 起的秒数。
 */
long kernel_mktime(struct tm * tm)
{
	long res;
	int year;

	/* tm_year 从 1900 年起算，这里换算成距 1970 年的年数。 */
	year = tm->tm_year - 70;
/* magic offsets (y+1) needed to get leapyears right.*/
	/* (year+1)/4 统计从 1970 年起经历的闰年数，每个闰年多 1 天。 */
	res = YEAR*year + DAY*((year+1)/4);
	/* 加上当年年初到当前月份月初的累计秒数。 */
	res += month[tm->tm_mon];
/* and (y+2) here. If it wasn't a leap-year, we have to adjust */
	/* month[] 按闰年计算；若当年不是闰年且月份晚于 2 月，应减去 2 月 29 日这一天。 */
	if (tm->tm_mon>1 && ((year+2)%4))
		res -= DAY;
	/* 再依次累加日、时、分、秒部分。 */
	res += DAY*(tm->tm_mday-1);
	res += HOUR*tm->tm_hour;
	res += MINUTE*tm->tm_min;
	res += tm->tm_sec;
	return res;
}

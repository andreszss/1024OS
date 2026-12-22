#ifndef HARDWARE_H
#define HARDWARE_H

struct rtc_time {
    unsigned char sec, min, hour, day, mon, year;
};

void get_cpu_name(char *buffer);
void itoa(int n, char *str);
void uptime_init(void);
void rtc_set_time(unsigned char hour, unsigned char minute, unsigned char second);
void get_datetime_string(char *buffer);
int parse_time_string(const char *time, unsigned char *hour, unsigned char *minute,
                      unsigned char *second);
void get_uptime_string(char *buffer);

#endif

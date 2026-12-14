#include <sys/hardware.h>
#include <sys/cpu.h>
#include <sys/variables.h>
#include <sys/memory.h>

// obtener nombre real del procesador
void get_cpu_name(char *buffer) {
    unsigned int eax, ebx, ecx, edx;
    
    asm volatile ("cpuid" : "=a"(eax) : "a"(0x80000000));
    
    if (eax >= 0x80000004) {
        unsigned int *ptr = (unsigned int*)buffer;
        for (unsigned int i = 0; i < 3; i++) {
            asm volatile ("cpuid"
                          : "=a"(ptr[i*4]), "=b"(ptr[i*4+1]), "=c"(ptr[i*4+2]), "=d"(ptr[i*4+3])
                          : "a"(0x80000002 + i));
        }
        buffer[48] = '\0';
    } else {
        get_cpu_vendor(buffer);
    }
}

// enteros a texto para impresión rapida sin printf
void itoa(int n, char *str) {
    unsigned int magnitude = (unsigned int)n;
    int i = 0;
    if (n < 0) {
        str[i++] = '-';
        magnitude = 0u - magnitude;
    }
    if (magnitude == 0) {
        str[i++] = '0';
        str[i] = '\0';
        return;
    }
    int digits_start = i;
    while (magnitude != 0) {
        str[i++] = (magnitude % 10) + '0';
        magnitude /= 10;
    }
    str[i] = '\0';
    for (int j = digits_start; j < digits_start + (i - digits_start) / 2; j++) {
        char temp = str[j];
        int opposite = i - (j - digits_start) - 1;
        str[j] = str[opposite];
        str[opposite] = temp;
    }
}

// uptime calculado con el reloj de tiempo real (RTC / CMOS)
struct rtc_time {
    unsigned char sec, min, hour, day, mon, year;
};

static unsigned int boot_time = 0;
static int boot_time_valid = 0;

static unsigned int rtc_seconds_now(void);
void uptime_init(void);

static unsigned char rtc_read(unsigned char reg) {
    outb(0x70, reg);
    return inb(0x71);
}

static int rtc_updating(void) {
    return rtc_read(0x0A) & 0x80;   // bit 7 = actualizacion en curso
}

static unsigned char bcd_to_bin(unsigned char v) {
    return (v & 0x0F) + ((v >> 4) * 10);
}

static void rtc_read_raw(struct rtc_time *t) {
    while (rtc_updating());
    t->sec  = rtc_read(0x00);
    t->min  = rtc_read(0x02);
    t->hour = rtc_read(0x04);
    t->day  = rtc_read(0x07);
    t->mon  = rtc_read(0x08);
    t->year = rtc_read(0x09);
}

static int rtc_same(struct rtc_time *a, struct rtc_time *b) {
    return a->sec == b->sec && a->min == b->min && a->hour == b->hour &&
           a->day == b->day && a->mon == b->mon && a->year == b->year;
}

static void rtc_read_current(struct rtc_time *t) {
    struct rtc_time next;
    do {
        rtc_read_raw(t);
        rtc_read_raw(&next);
    } while (!rtc_same(t, &next));

    unsigned char regb = rtc_read(0x0B);
    int pm = t->hour & 0x80;
    t->hour &= 0x7F;

    if (!(regb & 0x04)) {
        t->sec  = bcd_to_bin(t->sec);
        t->min  = bcd_to_bin(t->min);
        t->hour = bcd_to_bin(t->hour);
        t->day  = bcd_to_bin(t->day);
        t->mon  = bcd_to_bin(t->mon);
        t->year = bcd_to_bin(t->year);
    }
    if (!(regb & 0x02)) {
        t->hour = (t->hour % 12) + (pm ? 12 : 0);
    }
}

static void rtc_write_register(unsigned char reg, unsigned char value) {
    outb(0x70, reg);
    outb(0x71, value);
}

static unsigned char rtc_to_bcd(unsigned char value) {
    return (unsigned char)(((value / 10) << 4) | (value % 10));
}

void rtc_set_time(unsigned char hour, unsigned char minute, unsigned char second) {
    if (!boot_time_valid) uptime_init();
    unsigned int current_seconds = rtc_seconds_now();
    unsigned int elapsed = current_seconds >= boot_time ? current_seconds - boot_time : 0;

    while (rtc_updating());
    unsigned char regb = rtc_read(0x0B);
    unsigned char encoded_hour = hour;
    unsigned char pm = 0;

    if (!(regb & 0x02)) {
        pm = hour >= 12 ? 0x80 : 0;
        encoded_hour = hour % 12;
        if (!encoded_hour) encoded_hour = 12;
    }

    unsigned char encoded_second = second;
    unsigned char encoded_minute = minute;
    if (!(regb & 0x04)) {
        encoded_second = rtc_to_bcd(second);
        encoded_minute = rtc_to_bcd(minute);
        encoded_hour = rtc_to_bcd(encoded_hour);
    }
    encoded_hour |= pm;

    rtc_write_register(0x0B, regb | 0x80);
    rtc_write_register(0x00, encoded_second);
    rtc_write_register(0x02, encoded_minute);
    rtc_write_register(0x04, encoded_hour);
    rtc_write_register(0x0B, regb);

    current_seconds = rtc_seconds_now();
    boot_time = current_seconds - elapsed;
    boot_time_valid = 1;
}

static void rtc_write_two_digits(char *buffer, unsigned char value) {
    buffer[0] = '0' + value / 10;
    buffer[1] = '0' + value % 10;
}

void get_datetime_string(char *buffer) {
    struct rtc_time now;
    rtc_read_current(&now);

    buffer[0] = '2';
    buffer[1] = '0';
    buffer[2] = '0' + now.year / 10;
    buffer[3] = '0' + now.year % 10;
    buffer[4] = '-';
    rtc_write_two_digits(&buffer[5], now.mon);
    buffer[7] = '-';
    rtc_write_two_digits(&buffer[8], now.day);
    buffer[10] = ' ';
    rtc_write_two_digits(&buffer[11], now.hour);
    buffer[13] = ':';
    rtc_write_two_digits(&buffer[14], now.min);
    buffer[16] = ':';
    rtc_write_two_digits(&buffer[17], now.sec);
    buffer[19] = '\0';
}

int parse_time_string(const char *time, unsigned char *hour,
                      unsigned char *minute, unsigned char *second) {
    for (unsigned int i = 0; i < 8; i++) {
        if (i == 2 || i == 5) {
            if (time[i] != ':') return 0;
        } else if (time[i] < '0' || time[i] > '9') {
            return 0;
        }
    }
    if (time[8] != '\0') return 0;

    *hour = (unsigned char)((time[0] - '0') * 10 + time[1] - '0');
    *minute = (unsigned char)((time[3] - '0') * 10 + time[4] - '0');
    *second = (unsigned char)((time[6] - '0') * 10 + time[7] - '0');
    return *hour < 24 && *minute < 60 && *second < 60;
}

// dias desde 1970-01-01 (algoritmo days_from_civil, sin librerias)
static unsigned int days_from_civil(int y, int m, int d) {
    y -= (m <= 2);
    int era = y / 400;
    unsigned int yoe = y - era * 400;
    unsigned int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

// segundos desde 1970 segun el RTC (solo importa la diferencia)
static unsigned int rtc_seconds_now(void) {
    struct rtc_time now;
    rtc_read_current(&now);
    unsigned int days = days_from_civil(2000 + now.year, now.mon, now.day);
    return days * 86400u + now.hour * 3600u + now.min * 60u + now.sec;
}

// llamar una vez al inicio de kernel_main()
void uptime_init(void) {
    boot_time = rtc_seconds_now();
    boot_time_valid = 1;
}

static void uptime_append(char *buffer, int *idx, unsigned int n, char suffix, int last) {
    char tmp[12];
    itoa((int)n, tmp);
    for (int i = 0; tmp[i]; i++) buffer[(*idx)++] = tmp[i];
    buffer[(*idx)++] = suffix;
    if (!last) buffer[(*idx)++] = ' ';
}

// buffer: minimo 20 bytes
void get_uptime_string(char *buffer) {
    if (!boot_time_valid) uptime_init();

    unsigned int now = rtc_seconds_now();
    unsigned int total = (now >= boot_time) ? (now - boot_time) : 0;

    unsigned int days  = total / 86400u;
    unsigned int hours = (total / 3600u) % 24u;
    unsigned int mins  = (total / 60u) % 60u;
    unsigned int secs  = total % 60u;

    int idx = 0;
    if (days)  uptime_append(buffer, &idx, days,  'd', 0);
    if (days || hours) uptime_append(buffer, &idx, hours, 'h', 0);
    uptime_append(buffer, &idx, mins, 'm', 0);
    uptime_append(buffer, &idx, secs, 's', 1);
    buffer[idx] = '\0';
}


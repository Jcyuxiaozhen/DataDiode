#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "write_log.h"

/**
 * 功能：生成符合CRSC平台格式的Syslog日志，并写入TXT文件
 * 日志格式参考：<10>2024-07-24 14:02:46 CRSC %%--IFW/SYSM/2/SYSLOG(l): The usage of CPU is too high: 3%
 */

// 日志字段结构体（对应文档1.1节定义的9个核心字段）
typedef struct {
    int pri;                 // PRI字段（优先级，如10）
    char timestamp[20];      // 时间戳（如"2024-07-24 14:02:46"）
    char hostname[20];       // 主机名（文档默认"CRSC"）  设备日志就写主机名，平台日志就写用户名
    char device_type[10];    // AAA字段（设备类型，如"IFW"）  设备日志就写设备类型，平台日志就写"SYSM"
    char module[10];         // BBB字段（模块标识，如"SYSM"）   写日志类型   如用户管理
    int severity;            // C字段（严重程度，如2）        
    char mac[45];            // mac地址
    char log_type[20];       // EEE(1)字段（日志类型，如"SYSLOG(1)"）  设备日志,平台日志
    char content[200];       // YYYY字段（日志内容，如CPU使用率信息） 
} CRSCLog;

/**
 * 生成当前时间戳（符合文档的"YYYY-MM-DD HH:MM:SS"格式）
 */
void get_current_timestamp(char *timestamp, int max_len) {
    time_t now;
    struct tm *tm_info;
    time(&now);
    tm_info = localtime(&now);
    // 格式化时间为"YYYY-MM-DD HH:MM:SS"
    strftime(timestamp, max_len, "%Y-%m-%d %H:%M:%S", tm_info);
}

/**
 * 获取当前中国时区的格式化时间字符串
 * @param time_str 输出缓冲区
 * @param buffer_size 缓冲区大小
 * @param format 时间格式字符串，如果为NULL则使用默认格式
 * @return 成功返回1，失败返回0
 */
static int get_china_time_string(char *time_str, size_t buffer_size, const char *format)
{
    if (!time_str || buffer_size == 0)
    {
        return 0;
    }

    time_t now = time(NULL);

    // 设置环境变量TZ为Asia/Shanghai
    putenv("TZ=Asia/Shanghai");
    tzset(); // 重新加载时区信息

    // 获取中国时区的时间
    struct tm *tm_info = localtime(&now);
    if (!tm_info)
    {
        // 重置时区为系统默认
        putenv("TZ=");
        tzset();
        return 0;
    }

    // 使用指定格式或默认格式
    const char *time_format = format ? format : "%Y-%m-%d %H:%M:%S";
    size_t result = strftime(time_str, buffer_size, time_format, tm_info);

    // 重置时区为系统默认
    putenv("TZ=");
    tzset();

    return result > 0 ? 1 : 0;
}
/**
 * 合并初始化与写入：直接通过参数生成一条CRSC日志并写入文件。
 * 若 timestamp 为 NULL 或空串，则自动填充当前时间。
 * 若 mac 地址为 NULL 或空串，则跳过不写入
 * @return 0=成功，-1=失败
 */
int write_crsc_log(const char *log_path,
                   int pri,
                   const char *hostname,
                   const char *device_type,
                   const char *module,
                   int severity,
                   const char *mac,
                   const char *log_type,
                   const char *content,
                   const char *timestamp) {
    char ts[20];
    if (timestamp == NULL || timestamp[0] == '\0') {
        get_china_time_string(ts, sizeof(ts), NULL);
    } else {
        strncpy(ts, timestamp, sizeof(ts));
        ts[sizeof(ts) - 1] = '\0';
    }


    FILE *fp = fopen(log_path, "a");
    if (fp == NULL) {
        perror("Failed to open log file");
        return -1;
    }

    // 判断mac地址是否需要写入
    if (mac != NULL && mac[0] != '\0') {
        fprintf(fp, "<%d>%s %s %%%%--%s/%s/%d/%s/%s: %s\n",
                pri, ts, hostname, device_type, module, severity, mac, log_type, content);
    } else {
        fprintf(fp, "<%d>%s %s %%%%--%s/%s/%d/%s: %s\n",
                pri, ts, hostname, device_type, module, severity, log_type, content);
    }

    fclose(fp);
    return 0;
}

#ifdef WRITE_LOG_STANDALONE
int main() {
    const char *log_file = "/var/log/crsc/cpu_alarm.txt";
    int cpu_usage = 85;
    char content[200];
    sprintf(content, "The usage of CPU is too high: %d%%", cpu_usage);

    system("mkdir -p /var/log/crsc");

    // 测试1：传入mac地址
    if (write_crsc_log(log_file,
                       10,                 // pri
                       "CRSC",            // hostname（设备日志写主机名/平台日志写用户名）
                       "IFW",             // device_type（设备日志写设备类型/平台日志写"SYSM"）
                       "SYSM",            // module（写日志类型，如用户管理）
                       2,                  // severity（严重程度，如2）
                       "00:11:22:33:44:55", // mac 地址
                       "SYSLOG(1)",       // log_type（设备日志/平台日志）
                       content,            // content
                       NULL) == 0) {       // timestamp (NULL=自动)
        char ts_print[20];
        get_current_timestamp(ts_print, sizeof(ts_print));
        fprintf(stderr, "日志写入成功：%s\n", log_file);
    } else {
        fprintf(stderr, "日志写入失败\n");
        return 1;
    }

    // 测试2：不传入mac地址（传空字符串）
    if (write_crsc_log(log_file,
                       10,                 // pri
                       "CRSC",            // hostname
                       "IFW",             // device_type
                       "SYSM",            // module
                       2,                  // severity
                       NULL,                 // 空mac地址
                       "SYSLOG(1)",       // log_type
                       content,            // content
                       NULL) == 0) {       // timestamp
        fprintf(stderr, "无mac地址日志写入成功：%s\n", log_file);
    } else {
        fprintf(stderr, "无mac地址日志写入失败\n");
        return 1;
    }

    return 0;
}
#endif // WRITE_LOG_STANDALONE
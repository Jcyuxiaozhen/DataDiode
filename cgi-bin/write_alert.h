#ifndef WRITE_ALERT_H
#define WRITE_ALERT_H

#include <stddef.h>

/**
 * 获取中国时区的时间字符串
 * @param time_str 输出时间字符串的缓冲区
 * @param buffer_size 缓冲区大小
 * @param format 时间格式字符串，如果为NULL则使用默认格式"%Y-%m-%d %H:%M:%S"
 * @return 成功返回1，失败返回0
 */
int get_china_time_string(char *time_str, size_t buffer_size, const char *format);

/**
 * 添加告警信息
 * @param alert_content 告警内容，不能为空
 * @param risk_level 风险等级（critical/medium/low），不能为空
 * @param risk_type 风险类型，不能为空
 * @param occur_time 发生时间，如果为NULL或空字符串则使用当前时间
 * @return 成功返回1，失败返回0
 */
int add_alert(const char *alert_content, const char *risk_level, 
              const char *risk_type, const char *occur_time);

#endif // WRITE_ALERT_H
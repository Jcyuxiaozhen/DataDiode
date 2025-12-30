#ifndef WRITE_LOG_H
#define WRITE_LOG_H

#include <stddef.h>

// 默认设备日志路径（如需统一输出路径，可对外暴露此常量）
#define CRSC_DEFAULT_LOG_PATH "/var/log/crsc/log.txt"

// 生成当前时间戳（格式：YYYY-MM-DD HH:MM:SS）。
// 若不需要自定义时间戳，调用 write_crsc_log 时传入 NULL 即可自动填充。
void get_current_timestamp(char *timestamp, int max_len);

// 写入一条符合 CRSC 平台格式的日志到指定文件。
// 参数说明：
// - log_path: 日志文件绝对路径（建议使用 CRSC_DEFAULT_LOG_PATH）
// - pri:     PRI 优先级，如 10
// - hostname: 主机名（设备日志写主机名，平台日志写用户名）
//device_type 是日志类型 设备日志就写IFW，平台日志就写"ISM"
//moudle 是事件类型 例如
    //     'login': '登录事件',
    //     'logout': '登出事件',
    //     'user_management': '用户管理',
    //     'config_change': '配置变更',
    //     'system': '系统事件',
    //     'security': '安全事件',
    //     'operation': '操作事件',
    //     'alert_management':'操作事件'
// - severity: C 字段（严重程度，如 2）
// - mac:     设备 MAC 地址（可传 NULL 或空串表示不写）
// - log_type: EEE(l) 字段（日志类型，如 "SYSLOG(1)" 或 "OPERLOG(l)"）
// - content: YYYY 字段（日志内容），避免换行符
// - timestamp: 时间戳（可传 NULL 自动填充当前时间）
// 返回值：0 成功，-1 失败

int write_crsc_log(const char *log_path,
                   int pri,
                   const char *hostname,
                   const char *device_type,
                   const char *module,
                   int severity,
                   const char *mac,
                   const char *log_type,
                   const char *content,
                   const char *timestamp);

#endif // WRITE_LOG_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include <time.h>

// 告警数据文件路径
#define ALERT_DATA_FILE "/var/local/alert_data.txt"
#define AUDIT_LOG_FILE "/var/local/audit_logs.json"
#define MAX_ALERT_ENTRIES 10000       // 最大告警条目数
#define MAX_LINE_LENGTH 1024         // 单行最大长度
#define MAX_RISK_LEVEL_TEXT 50       // 风险等级文本最大长度
#define MAX_ALERT_ID 32              // 告警ID最大长度
#define MAX_AUDIT_CONTENT 512        // 审计日志内容最大长度

// 告警条目结构
typedef struct
{
    char id[32];
    char content[256];
    char risk_level[20];
    char risk_level_text[50];
    char risk_type[50];
    int count;
    char first_occur_time[32];
    char last_occur_time[32];
    char status[20];
} AlertEntry;

// 调试信息结构
typedef struct
{
    char messages[20][256];
    int count;
} DebugInfo;

// 全局调试信息
DebugInfo debug_info;

// 添加调试信息
void add_debug_info(const char *message)
{
    // 输出到错误流
    fprintf(stderr, "[ALERT_DEBUG] %s\n", message);
    fflush(stderr);

    // 同时保存到调试信息结构体
    if (debug_info.count < 20)
    {
        time_t now = time(NULL);
        struct tm *t = localtime(&now);
        char timestamp[20];
        strftime(timestamp, sizeof(timestamp), "%H:%M:%S", t);

        snprintf(debug_info.messages[debug_info.count], 256, "[%s] %s", timestamp, message);
        debug_info.count++;
    }
}

// 读取POST数据
char *read_post_data(void)
{
    char *content_length_str = getenv("CONTENT_LENGTH");
    if (content_length_str == NULL)
    {
        fprintf(stderr, "{\"debug\": \"CONTENT_LENGTH环境变量未设置\"}");
        fflush(stdout);
        return NULL;
    }

    int content_length = atoi(content_length_str);
    if (content_length <= 0)
    {
        fprintf(stderr, "{\"debug\": \"CONTENT_LENGTH值无效: %s\"}", content_length_str);
        fflush(stdout);
        return NULL;
    }

    char *data = malloc(content_length + 1);
    if (data == NULL)
    {
        fprintf(stderr, "{\"debug\": \"内存分配失败\"}");
        fflush(stdout);
        return NULL;
    }

    int bytes_read = fread(data, 1, content_length, stdin);
    data[bytes_read] = '\0';

    if (bytes_read != content_length)
    {
        printf("{\"debug\": \"读取字节数不匹配: 期望%d, 实际%d\"}", content_length, bytes_read);
        fflush(stdout);
    }

    return data;
}

// 发送HTTP头
void send_http_header(const char *content_type)
{
    printf("Content-Type: %s\r\n", content_type);
    printf("Access-Control-Allow-Origin: *\r\n");
    printf("Access-Control-Allow-Methods: POST, GET, OPTIONS\r\n");
    printf("Access-Control-Allow-Headers: Content-Type\r\n\r\n");
}

/**
 * 获取当前中国时区的格式化时间字符串
 * @param time_str 输出缓冲区
 * @param buffer_size 缓冲区大小
 * @param format 时间格式字符串，如果为NULL则使用默认格式
 * @return 成功返回1，失败返回0
 */
int get_china_time_string(char *time_str, size_t buffer_size, const char *format)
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
void write_audit_log(const char *log_type, const char *result, 
                              const char *username, const char *ip_address, 
                              const char *content, const char *source, 
                              const char *custom_time) {
    FILE *log_file = fopen(AUDIT_LOG_FILE, "a");
    if (log_file != NULL) {
        char time_str[64];
        
        if (custom_time && strlen(custom_time) > 0) {
            // 使用前端传入的时间
            strncpy(time_str, custom_time, sizeof(time_str) - 1);
            time_str[sizeof(time_str) - 1] = '\0';
        } else {
            // 使用系统当前时间
            time_t now = time(NULL);
            strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", localtime(&now));
        }
        
        // 创建JSON对象
        cJSON *log_entry = cJSON_CreateObject();
        cJSON_AddStringToObject(log_entry, "timestamp", time_str);
        cJSON_AddStringToObject(log_entry, "type", log_type ? log_type : "");
        cJSON_AddStringToObject(log_entry, "result", result ? result : "");
        cJSON_AddStringToObject(log_entry, "username", username ? username : "");
        cJSON_AddStringToObject(log_entry, "ip", ip_address ? ip_address : "");
        cJSON_AddStringToObject(log_entry, "content", content ? content : "");
        cJSON_AddStringToObject(log_entry, "source", source ? source : "");
        
        // 转换为JSON字符串并写入文件
        char *json_string = cJSON_Print(log_entry);
        if (json_string) {
            fprintf(log_file, "%s\n", json_string);
            free(json_string);
        }
        
        cJSON_Delete(log_entry);
        fclose(log_file);
    }
}
// // 写入审计日志（JSON格式）
// void write_audit_log(const char *log_type, const char *result,
//                      const char *username, const char *ip_address,
//                      const char *content, const char *source)
// {
//     FILE *audit_file = fopen(AUDIT_LOG_FILE, "a");
//     if (audit_file != NULL)
//     {
//         // time_t now = time(NULL);
//         // struct tm *t = localtime(&now);
//         char timestamp[32];
//         if (!get_china_time_string(timestamp, sizeof(timestamp), NULL))
//         {
//             strcpy(timestamp, "时间获取失败");
//         }

//         // 创建JSON对象
//         cJSON *log_entry = cJSON_CreateObject();
//         cJSON_AddStringToObject(log_entry, "timestamp", timestamp);
//         cJSON_AddStringToObject(log_entry, "type", log_type ? log_type : "");
//         cJSON_AddStringToObject(log_entry, "result", result ? result : "");
//         cJSON_AddStringToObject(log_entry, "username", username ? username : "");
//         cJSON_AddStringToObject(log_entry, "ip", ip_address ? ip_address : "");
//         cJSON_AddStringToObject(log_entry, "content", content ? content : "");
//         cJSON_AddStringToObject(log_entry, "source", source ? source : "");

//         // 转换为JSON字符串并写入文件
//         char *json_string = cJSON_Print(log_entry);
//         if (json_string)
//         {
//             fprintf(audit_file, "%s\n", json_string);
//             free(json_string);
//         }

//         cJSON_Delete(log_entry);
//         fclose(audit_file);
//     }
// }

// 获取客户端IP
char *get_client_ip()
{
    char *ip = getenv("REMOTE_ADDR");
    if (ip == NULL)
    {
        ip = getenv("HTTP_X_FORWARDED_FOR");
    }
    if (ip == NULL)
    {
        ip = getenv("HTTP_X_REAL_IP");
    }
    if (ip == NULL)
    {
        ip = getenv("HTTP_CLIENT_IP");
    }
    if (ip == NULL)
    {
        ip = "127.0.0.1"; // 默认本地IP
    }
    return ip;
}

// 生成UUID（简化版）
void generate_uuid(char *uuid_str)
{
    srand(time(NULL));
    sprintf(uuid_str, "%08x-%04x-%04x-%04x-%012x",
            rand(), rand() & 0xFFFF, rand() & 0xFFFF,
            rand() & 0xFFFF, rand());
}

// 解析时间字符串为时间戳
time_t parse_time_string(const char *time_str) {
    if (!time_str || strlen(time_str) == 0) {
        return -1;
    }
    
    struct tm tm_time = {0};
    
    // 解析 "YYYY-MM-DD HH:MM:SS" 格式（告警数据格式）
    if (sscanf(time_str, "%d-%d-%d %d:%d:%d",
               &tm_time.tm_year, &tm_time.tm_mon, &tm_time.tm_mday,
               &tm_time.tm_hour, &tm_time.tm_min, &tm_time.tm_sec) == 6) {
        
        tm_time.tm_year -= 1900;
        tm_time.tm_mon -= 1;
        tm_time.tm_isdst = -1;
        
        return mktime(&tm_time);
    }
    
    return -1;
}

// 标准化时间格式（前端输入转换为本地时间格式）
void normalize_time_format(const char *input_time, char *output_time, size_t output_size) {
    if (!input_time || !output_time || output_size == 0) {
        if (output_time && output_size > 0) {
            output_time[0] = '\0';
        }
        return;
    }
    
    struct tm tm_time = {0};
    
    // 解析前端发送的本地时间格式 "YYYY-MM-DDTHH:MM"
    if (sscanf(input_time, "%d-%d-%dT%d:%d", 
               &tm_time.tm_year, &tm_time.tm_mon, &tm_time.tm_mday,
               &tm_time.tm_hour, &tm_time.tm_min) >= 4) {
        
        tm_time.tm_year -= 1900;
        tm_time.tm_mon -= 1;
        tm_time.tm_sec = 0;
        tm_time.tm_isdst = -1;
        
        // 格式化为告警数据的时间格式 "YYYY-MM-DD HH:MM:SS"
        strftime(output_time, output_size, "%Y-%m-%d %H:%M:%S", &tm_time);
        return;
    }
    
    // 如果转换失败，直接复制
    strncpy(output_time, input_time, output_size - 1);
    output_time[output_size - 1] = '\0';
}

// 解析告警数据行
int parse_alert_line(const char *line, AlertEntry *entry)
{
    char *line_copy = strdup(line);
    if (!line_copy)
        return 0;

    char *tokens[8];
    int field_count = 0;

    char *token = strtok(line_copy, "|");
    while (token && field_count < 8)
    {
        tokens[field_count] = token;
        field_count++;
        token = strtok(NULL, "|");
    }

    if (field_count == 8)
    {
        strcpy(entry->id, tokens[0]);
        strcpy(entry->content, tokens[1]);
        strcpy(entry->risk_level, tokens[2]);
        strcpy(entry->risk_type, tokens[3]);
        entry->count = atoi(tokens[4]);
        strcpy(entry->first_occur_time, tokens[5]);
        strcpy(entry->last_occur_time, tokens[6]);
        strcpy(entry->status, tokens[7]);

        // 为risk_level_text设置默认值，因为数据文件中没有这个字段
        strcpy(entry->risk_level_text, entry->risk_level);

        fprintf(stderr, "解析告警数据 [成功] - ID: '%s', 内容: '%s', 风险等级: '%s', 风险类型: '%s', "
                        "次数: %d, 首次出现: '%s', 最后出现: '%s', 状态: '%s'\n",
                entry->id, entry->content, entry->risk_level, entry->risk_type,
                entry->count, entry->first_occur_time, entry->last_occur_time, entry->status);
    }
    else
    {
        fprintf(stderr, "解析告警数据 [失败] - 字段数不足（预期8，实际%d），原始行: '%s'\n",
                field_count, line);
    }
    free(line_copy);
    return field_count == 8;
}

// 检查告警条目是否匹配搜索条件
int matches_criteria(const AlertEntry *entry, const char *start_time, const char *end_time,
                     const char *risk_type, const char *risk_level)
{
    char debug_msg[512];
    snprintf(debug_msg, sizeof(debug_msg), "检查条目: ID[%s] 类型[%s] 等级[%s] 时间[%s]",
             entry->id, entry->risk_type, entry->risk_level, entry->last_occur_time);
     add_debug_info(debug_msg);

    // 时间范围检查 - 使用时间戳比较
    if (start_time && strlen(start_time) > 0) {
        char normalized_start[32];
        normalize_time_format(start_time, normalized_start, sizeof(normalized_start));
        
        time_t entry_timestamp = parse_time_string(entry->last_occur_time);
        time_t start_timestamp = parse_time_string(normalized_start);
        
        // 添加比较调试信息
        snprintf(debug_msg, sizeof(debug_msg), 
                "时间比较 - 原始查询开始时间: [%s], 转换后: [%s], 时间戳: %ld",
                start_time, normalized_start, (long)start_timestamp);
         add_debug_info(debug_msg);
        
        snprintf(debug_msg, sizeof(debug_msg), 
                "时间比较 - 条目时间: [%s], 时间戳: %ld",
                entry->last_occur_time, (long)entry_timestamp);
         add_debug_info(debug_msg);
        
        if (entry_timestamp != -1 && start_timestamp != -1) {
            // 使用时间戳比较
            snprintf(debug_msg, sizeof(debug_msg), 
                    "时间戳比较 - 条目时间戳 %ld >= 开始时间戳 %ld ? %s",
                    (long)entry_timestamp, (long)start_timestamp,
                    (entry_timestamp >= start_timestamp) ? "是" : "否");
             add_debug_info(debug_msg);
            
            if (entry_timestamp < start_timestamp) {
                // add_debug_info("时间检查失败: 条目时间早于开始时间");
                return 0;
            }
        } else {
            // 回退到字符串比较
            snprintf(debug_msg, sizeof(debug_msg), 
                    "字符串比较 - 条目时间 [%s] >= 开始时间 [%s] ? %s",
                    entry->last_occur_time, normalized_start,
                    (strcmp(entry->last_occur_time, normalized_start) >= 0) ? "是" : "否");
             add_debug_info(debug_msg);
            
            if (strcmp(entry->last_occur_time, normalized_start) < 0) {
                // add_debug_info("时间检查失败: 条目时间小于开始时间（字符串比较）");
                return 0;
            }
        }
    }
    
    if (end_time && strlen(end_time) > 0) {
        char normalized_end[32];
        normalize_time_format(end_time, normalized_end, sizeof(normalized_end));
        
        // 为结束时间添加59秒，使其包含整个分钟
        struct tm tm_time = {0};
        if (sscanf(normalized_end, "%d-%d-%d %d:%d:%d",
                   &tm_time.tm_year, &tm_time.tm_mon, &tm_time.tm_mday,
                   &tm_time.tm_hour, &tm_time.tm_min, &tm_time.tm_sec) >= 5) {
            tm_time.tm_year -= 1900;
            tm_time.tm_mon -= 1;
            tm_time.tm_sec = 59;  // 设置为59秒
            tm_time.tm_isdst = -1;
            strftime(normalized_end, sizeof(normalized_end), "%Y-%m-%d %H:%M:%S", &tm_time);
        }
        
        time_t entry_timestamp = parse_time_string(entry->last_occur_time);
        time_t end_timestamp = parse_time_string(normalized_end);
        
        // 添加比较调试信息
        snprintf(debug_msg, sizeof(debug_msg), 
                "时间比较 - 原始查询结束时间: [%s], 转换后: [%s], 时间戳: %ld",
                end_time, normalized_end, (long)end_timestamp);
         add_debug_info(debug_msg);
        
        if (entry_timestamp != -1 && end_timestamp != -1) {
            // 使用时间戳比较
            snprintf(debug_msg, sizeof(debug_msg), 
                    "时间戳比较 - 条目时间戳 %ld <= 结束时间戳 %ld ? %s",
                    (long)entry_timestamp, (long)end_timestamp,
                    (entry_timestamp <= end_timestamp) ? "是" : "否");
             add_debug_info(debug_msg);
            
            if (entry_timestamp > end_timestamp) {
                // add_debug_info("时间检查失败: 条目时间晚于结束时间");
                return 0;
            }
        } else {
            // 回退到字符串比较
            snprintf(debug_msg, sizeof(debug_msg), 
                    "字符串比较 - 条目时间 [%s] <= 结束时间 [%s] ? %s",
                    entry->last_occur_time, normalized_end,
                    (strcmp(entry->last_occur_time, normalized_end) <= 0) ? "是" : "否");
            // add_debug_info(debug_msg);
            
            if (strcmp(entry->last_occur_time, normalized_end) > 0) {
                // add_debug_info("时间检查失败: 条目时间大于结束时间（字符串比较）");
                return 0;
            }
        }
    }

    // 风险类别检查
    if (risk_type && strlen(risk_type) > 0) {
        snprintf(debug_msg, sizeof(debug_msg), "类型检查: 数据类型[%s] == 筛选类型[%s] ?",
                 entry->risk_type, risk_type);
        // add_debug_info(debug_msg);
        if (strcmp(entry->risk_type, risk_type) != 0) {
            // add_debug_info("类型检查失败: 类型不匹配");
            return 0;
        }
    }

    // 风险等级检查
    if (risk_level && strlen(risk_level) > 0) {
        snprintf(debug_msg, sizeof(debug_msg), "等级检查: 数据等级[%s] == 筛选等级[%s] ?",
                 entry->risk_level, risk_level);
        // add_debug_info(debug_msg);
        if (strcmp(entry->risk_level, risk_level) != 0) {
            // add_debug_info("等级检查失败: 等级不匹配");
            return 0;
        }
    }

    // add_debug_info("条目匹配成功");
    return 1;
}

// 查询告警数据
cJSON *query_alerts(const char *start_time, const char *end_time, const char *risk_type,
                    const char *risk_level, int page, int page_size)
{
    // add_debug_info("开始查询告警数据");

    // 添加筛选条件调试信息
    char debug_msg[512];
    snprintf(debug_msg, sizeof(debug_msg), "筛选条件 - 开始时间:[%s] 结束时间:[%s] 风险类型:[%s] 风险等级:[%s]",
             start_time ? start_time : "无",
             end_time ? end_time : "无",
             risk_type ? risk_type : "无",
             risk_level ? risk_level : "无");
    // add_debug_info(debug_msg);

    FILE *alert_file = fopen(ALERT_DATA_FILE, "r");
    if (alert_file == NULL)
    {
        // add_debug_info("告警数据文件不存在，返回空结果");
        cJSON *response = cJSON_CreateObject();
        cJSON *data = cJSON_CreateObject();
        cJSON *alerts_array = cJSON_CreateArray();

        cJSON_AddItemToObject(data, "alerts", alerts_array);
        cJSON_AddNumberToObject(data, "total", 0);
        cJSON_AddNumberToObject(data, "page", page);
        cJSON_AddNumberToObject(data, "pageSize", page_size);
        cJSON_AddNumberToObject(data, "totalPages", 0);

        cJSON_AddStringToObject(response, "command", "query_alerts_response");
        cJSON_AddBoolToObject(response, "success", 1);
        cJSON_AddItemToObject(response, "data", data);
        cJSON_AddStringToObject(response, "message", "查询成功");

        return response;
    }

    // 使用动态内存分配避免栈溢出
    AlertEntry *entries = malloc(MAX_ALERT_ENTRIES * sizeof(AlertEntry));
    if (entries == NULL)
    {
        // add_debug_info("内存分配失败");
        fclose(alert_file);
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "command", "error_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "内存分配失败");
        return response;
    }

    int total_entries = 0;
    char line[MAX_LINE_LENGTH];

    // 读取所有告警数据
    while (fgets(line, sizeof(line), alert_file) && total_entries < MAX_ALERT_ENTRIES)
    {
        line[strcspn(line, "\n")] = 0; // 移除换行符
        if (strlen(line) > 0)
        {
            if (parse_alert_line(line, &entries[total_entries]))
            {
                total_entries++;
            }
        }
    }
    fclose(alert_file);

    // 过滤数据 - 使用动态内存分配
    AlertEntry *filtered_entries = malloc(MAX_ALERT_ENTRIES * sizeof(AlertEntry));
    if (filtered_entries == NULL)
    {
        // add_debug_info("过滤数据内存分配失败");
        free(entries);
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "command", "error_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "内存分配失败");
        return response;
    }

    int filtered_count = 0;

    snprintf(debug_msg, sizeof(debug_msg), "读取到%d条告警数据，开始筛选", total_entries);
    // add_debug_info(debug_msg);

    for (int i = 0; i < total_entries; i++)
    {
        if (matches_criteria(&entries[i], start_time, end_time, risk_type, risk_level))
        {
            filtered_entries[filtered_count++] = entries[i];
        }
    }

    snprintf(debug_msg, sizeof(debug_msg), "筛选完成，符合条件的告警数量：%d", filtered_count);
    // add_debug_info(debug_msg);

    // 分页处理
    int total_pages = (filtered_count + page_size - 1) / page_size;
    int start_index = (page - 1) * page_size;
    int end_index = start_index + page_size;
    if (end_index > filtered_count)
        end_index = filtered_count;

    // 创建响应
    cJSON *response = cJSON_CreateObject();
    cJSON *data = cJSON_CreateObject();
    cJSON *alerts_array = cJSON_CreateArray();

    for (int i = start_index; i < end_index; i++)
    {
        cJSON *alert_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(alert_obj, "id", filtered_entries[i].id);
        cJSON_AddStringToObject(alert_obj, "content", filtered_entries[i].content);
        cJSON_AddStringToObject(alert_obj, "riskLevel", filtered_entries[i].risk_level);
        cJSON_AddStringToObject(alert_obj, "riskType", filtered_entries[i].risk_type);
        cJSON_AddNumberToObject(alert_obj, "count", filtered_entries[i].count);
        cJSON_AddStringToObject(alert_obj, "firstOccurTime", filtered_entries[i].first_occur_time);
        cJSON_AddStringToObject(alert_obj, "lastOccurTime", filtered_entries[i].last_occur_time);
        cJSON_AddStringToObject(alert_obj, "status", filtered_entries[i].status);

        cJSON_AddItemToArray(alerts_array, alert_obj);
    }

    cJSON_AddItemToObject(data, "alerts", alerts_array);
    cJSON_AddNumberToObject(data, "total", filtered_count);
    cJSON_AddNumberToObject(data, "page", page);
    cJSON_AddNumberToObject(data, "pageSize", page_size);
    cJSON_AddNumberToObject(data, "totalPages", total_pages);

    cJSON_AddStringToObject(response, "command", "query_alerts_response");
    cJSON_AddBoolToObject(response, "success", 1);
    cJSON_AddItemToObject(response, "data", data);
    cJSON_AddStringToObject(response, "message", "查询成功");

    sprintf(debug_msg, "查询完成，总计%d条，过滤后%d条，当前页%d条", total_entries, filtered_count, end_index - start_index);
    // add_debug_info(debug_msg);

    // 释放动态分配的内存
    free(entries);
    free(filtered_entries);

    return response;
}

// 处理选中的告警
void handle_selected_alerts(cJSON *response, cJSON *request)
{
    // add_debug_info("开始处理选中的告警");

    cJSON *alert_ids = cJSON_GetObjectItem(request, "alertIds");
    if (!alert_ids || !cJSON_IsArray(alert_ids))
    {
        cJSON_AddStringToObject(response, "command", "handle_alerts_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "请提供有效的告警ID列表");
        return;
    }

    int array_size = cJSON_GetArraySize(alert_ids);
    if (array_size == 0)
    {
        cJSON_AddStringToObject(response, "command", "handle_alerts_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "告警ID列表为空");
        return;
    }

    // 读取现有数据
    FILE *alert_file = fopen(ALERT_DATA_FILE, "r");
    if (alert_file == NULL)
    {
        cJSON_AddStringToObject(response, "command", "handle_alerts_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无法打开告警数据文件");
        return;
    }

    // 使用动态内存分配避免栈溢出
    AlertEntry *entries = malloc(MAX_ALERT_ENTRIES * sizeof(AlertEntry));
    if (entries == NULL)
    {
        // add_debug_info("内存分配失败");
        fclose(alert_file);
        cJSON_AddStringToObject(response, "command", "handle_alerts_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "内存分配失败");
        return;
    }

    int total_entries = 0;
    char line[MAX_LINE_LENGTH];

    while (fgets(line, sizeof(line), alert_file) && total_entries < MAX_ALERT_ENTRIES)
    {
        line[strcspn(line, "\n")] = 0;
        if (strlen(line) > 0)
        {
            if (parse_alert_line(line, &entries[total_entries]))
            {
                total_entries++;
            }
        }
    }
    fclose(alert_file);

    // 更新状态
    int updated_count = 0;
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    char current_time[32];
    strftime(current_time, sizeof(current_time), "%Y-%m-%d %H:%M:%S", t);

    for (int i = 0; i < total_entries; i++)
    {
        for (int j = 0; j < array_size; j++)
        {
            cJSON *id_item = cJSON_GetArrayItem(alert_ids, j);
            if (cJSON_IsString(id_item))
            {
                const char *alert_id = cJSON_GetStringValue(id_item);
                if (strcmp(entries[i].id, alert_id) == 0)
                {
                    strcpy(entries[i].status, "已处理");
                    updated_count++;
                    break;
                }
            }
        }
    }

    // 写回文件
    alert_file = fopen(ALERT_DATA_FILE, "w");
    if (alert_file == NULL)
    {
        free(entries);
        cJSON_AddStringToObject(response, "command", "handle_alerts_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无法写入告警数据文件");
        return;
    }

    for (int i = 0; i < total_entries; i++)
    {
        fprintf(alert_file, "%s|%s|%s|%s|%d|%s|%s|%s\n",
                entries[i].id, entries[i].content, entries[i].risk_level,
                entries[i].risk_type, entries[i].count,
                entries[i].first_occur_time, entries[i].last_occur_time,
                entries[i].status);
    }
    fclose(alert_file);

    // 记录审计日志 - 包含详细的告警信息
    char *client_ip = get_client_ip();
    char audit_content[512];
    char risk_types[256] = "";
    char risk_levels[256] = "";

    // 收集处理的告警的类型和等级信息
    for (int i = 0; i < array_size; i++)
    {
        cJSON *alert_id = cJSON_GetArrayItem(alert_ids, i);
        if (cJSON_IsString(alert_id))
        {
            const char *id = cJSON_GetStringValue(alert_id);
            for (int j = 0; j < total_entries; j++)
            {
                if (strcmp(entries[j].id, id) == 0)
                {
                    // 添加风险类型
                    if (strlen(risk_types) > 0 && strstr(risk_types, entries[j].risk_type) == NULL)
                    {
                        strcat(risk_types, ",");
                        strcat(risk_types, entries[j].risk_type);
                    }
                    else if (strlen(risk_types) == 0)
                    {
                        strcpy(risk_types, entries[j].risk_type);
                    }

                    // 添加风险等级
                    if (strlen(risk_levels) > 0 && strstr(risk_levels, entries[j].risk_level) == NULL)
                    {
                        strcat(risk_levels, ",");
                        strcat(risk_levels, entries[j].risk_level);
                    }
                    else if (strlen(risk_levels) == 0)
                    {
                        strcpy(risk_levels, entries[j].risk_level);
                    }
                    break;
                }
            }
        }
    }

    // snprintf(audit_content, sizeof(audit_content), "处理了%d条告警 - 类型:[%s] 等级:[%s]",
    //          updated_count, risk_types, risk_levels);
    // write_audit_log("alert_management", "success", "admin", client_ip, audit_content, "alert_system");

    cJSON_AddStringToObject(response, "command", "handle_alerts_response");
    cJSON_AddBoolToObject(response, "success", 1);
    cJSON_AddNumberToObject(response, "updatedCount", updated_count);

    char success_msg[256];
    sprintf(success_msg, "成功处理 %d 条告警", updated_count);
    cJSON_AddStringToObject(response, "message", success_msg);

    char debug_msg[256];
    sprintf(debug_msg, "处理完成，更新了%d条告警状态", updated_count);
    // add_debug_info(debug_msg);

    // 释放动态分配的内存
    free(entries);
}

// 批量处理所有告警
void handle_all_alerts(cJSON *response)
{
    // add_debug_info("开始批量处理所有告警");

    // 读取现有数据
    FILE *alert_file = fopen(ALERT_DATA_FILE, "r");
    if (alert_file == NULL)
    {
        cJSON_AddStringToObject(response, "command", "handle_all_alerts_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无法打开告警数据文件");
        return;
    }

    // 使用动态内存分配避免栈溢出
    AlertEntry *entries = malloc(MAX_ALERT_ENTRIES * sizeof(AlertEntry));
    if (entries == NULL)
    {
        // add_debug_info("内存分配失败");
        fclose(alert_file);
        cJSON_AddStringToObject(response, "command", "handle_all_alerts_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "内存分配失败");
        return;
    }

    int total_entries = 0;
    char line[MAX_LINE_LENGTH];

    while (fgets(line, sizeof(line), alert_file) && total_entries < MAX_ALERT_ENTRIES)
    {
        line[strcspn(line, "\n")] = 0;
        if (strlen(line) > 0)
        {
            if (parse_alert_line(line, &entries[total_entries]))
            {
                total_entries++;
            }
        }
    }
    fclose(alert_file);

    // 更新所有未处理的告警
    int updated_count = 0;
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    char current_time[32];
    strftime(current_time, sizeof(current_time), "%Y-%m-%d %H:%M:%S", t);

    for (int i = 0; i < total_entries; i++)
    {
        if (strcmp(entries[i].status, "已处理") != 0)
        {
            strcpy(entries[i].status, "已处理");
            updated_count++;
        }
    }

    // 写回文件
    alert_file = fopen(ALERT_DATA_FILE, "w");
    if (alert_file == NULL)
    {
        free(entries);
        cJSON_AddStringToObject(response, "command", "handle_all_alerts_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无法写入告警数据文件");
        return;
    }

    for (int i = 0; i < total_entries; i++)
    {
        fprintf(alert_file, "%s|%s|%s|%s|%d|%s|%s|%s\n",
                entries[i].id, entries[i].content, entries[i].risk_level,
                entries[i].risk_type, entries[i].count,
                entries[i].first_occur_time, entries[i].last_occur_time,
                entries[i].status);
    }
    fclose(alert_file);

    // 记录审计日志 - 包含详细的告警信息
    char *client_ip = get_client_ip();
    char audit_content[512];
    char risk_types[256] = "";
    char risk_levels[256] = "";

    // 收集所有未处理告警的类型和等级信息
    for (int i = 0; i < total_entries; i++)
    {
        if (strcmp(entries[i].status, "已处理") == 0)
        { // 刚被处理的告警
            // 添加风险类型
            if (strlen(risk_types) > 0 && strstr(risk_types, entries[i].risk_type) == NULL)
            {
                strcat(risk_types, ",");
                strcat(risk_types, entries[i].risk_type);
            }
            else if (strlen(risk_types) == 0)
            {
                strcpy(risk_types, entries[i].risk_type);
            }

            // 添加风险等级
            if (strlen(risk_levels) > 0 && strstr(risk_levels, entries[i].risk_level) == NULL)
            {
                strcat(risk_levels, ",");
                strcat(risk_levels, entries[i].risk_level);
            }
            else if (strlen(risk_levels) == 0)
            {
                strcpy(risk_levels, entries[i].risk_level);
            }
        }
    }

    // snprintf(audit_content, sizeof(audit_content), "批量处理了%d条告警 - 类型:[%s] 等级:[%s]",
    //          updated_count, risk_types, risk_levels);
    // write_audit_log("alert_management", "success", "admin", client_ip, audit_content, "alert_system");

    cJSON_AddStringToObject(response, "command", "handle_all_alerts_response");
    cJSON_AddBoolToObject(response, "success", 1);
    cJSON_AddNumberToObject(response, "updatedCount", updated_count);

    char success_msg[256];
    sprintf(success_msg, "成功处理 %d 条告警", updated_count);
    cJSON_AddStringToObject(response, "message", success_msg);

    char debug_msg[256];
    sprintf(debug_msg, "批量处理完成，更新了%d条告警状态", updated_count);
    // add_debug_info(debug_msg);

    // 释放动态分配的内存
    free(entries);
}
// int add_alert(const char *alert_content, const char *risk_level, const char *risk_type, const char *occur_time)
// {
//     fprintf(stderr, "=== add_alert函数开始 ===\n");
//     fflush(stderr);
    
//     // 基本参数验证
//     if (!alert_content) {
//         fprintf(stderr, "alert_content为NULL\n");
//         fflush(stderr);
//         return 0;
//     }
    
//     fprintf(stderr, "参数验证通过，content=%s\n", alert_content);
//     fflush(stderr);
    
//     // 临时直接返回成功，不做复杂操作
//     fprintf(stderr, "=== add_alert函数结束 ===\n");
//     fflush(stderr);
    
//     return 1;
// }
// 添加告警
// int add_alert(const char *alert_content, const char *risk_level, const char *risk_type, const char *occur_time)
// {
//     fprintf(stderr, "开始add_alert函数\n");
//     fflush(stderr);
    
//     // 验证必需参数
//     if (!alert_content || strlen(alert_content) == 0)
//     {
//         fprintf(stderr, "添加告警失败：告警内容不能为空\n");
//         fflush(stderr);
//         return 0;
//     }

//     if (!risk_level || strlen(risk_level) == 0)
//     {
//         fprintf(stderr, "添加告警失败：风险等级不能为空\n");
//         fflush(stderr);
//         return 0;
//     }

//     if (!risk_type || strlen(risk_type) == 0)
//     {
//         fprintf(stderr, "添加告警失败：风险类型不能为空\n");
//         fflush(stderr);
//         return 0;
//     }

//     // 获取当前中国时间字符串
//     char current_time[32];
//     fprintf(stderr, "参数验证通过，准备检查现有告警\n");
//     fflush(stderr);
//     if (!get_china_time_string(current_time, sizeof(current_time), "%Y-%m-%d %H:%M:%S"))
//     {
//         fprintf(stderr, "添加告警失败：获取时间失败\n");
//         fflush(stderr);
//         return 0;
//     }
    
//     // 如果发生时间为空，使用当前时间
//     const char *event_time = (occur_time && strlen(occur_time) > 0) ? occur_time : current_time;

//     // 检查是否已存在相同内容的告警
//     FILE *read_file = fopen(ALERT_DATA_FILE, "r");
//     // char existing_alerts[MAX_ALERT_ENTRIES][MAX_LINE_LENGTH];
//         // 使用动态分配而不是大的局部数组
//     char **existing_alerts = malloc(100 * sizeof(char*));
//     if (!existing_alerts) {
//         fprintf(stderr, "内存分配失败\n");
//         fflush(stderr);
//         return 0;
//     }
//     int total_alerts = 0;
//     int found_existing = 0;
//     int existing_index = -1;

//     if (read_file != NULL)
//     {
//         char line[MAX_LINE_LENGTH];
//         while (fgets(line, sizeof(line), read_file) && total_alerts < MAX_ALERT_ENTRIES)
//         {
//             if (strlen(line) > 1)
//             { 
//                 strcpy(existing_alerts[total_alerts], line);

//                 // 解析告警内容进行比较
//                 char *line_copy = strdup(line);
//                 if (line_copy == NULL) {
//                     fprintf(stderr, "内存分配失败\n");
//                     fclose(read_file);
//                     return 0;
//                 }
                
//                 char *token = strtok(line_copy, "|");
//                 if (token)
//                     token = strtok(NULL, "|"); // 跳过ID，获取内容

//                 if (token && strcmp(token, alert_content) == 0)
//                 {
//                     found_existing = 1;
//                     existing_index = total_alerts;
//                 }
//                 free(line_copy);
//                 total_alerts++;
//             }
//         }
//         fclose(read_file);
//     }

//     fprintf(stderr, "检查完现有告警，found_existing=%d\n", found_existing);

//     // 获取风险等级文本
//     char risk_level_text[50];
//     if (strcmp(risk_level, "critical") == 0)
//     {
//         strcpy(risk_level_text, "严重警告");
//     }
//     else if (strcmp(risk_level, "medium") == 0)
//     {
//         strcpy(risk_level_text, "中等警告");
//     }
//     else if (strcmp(risk_level, "low") == 0)
//     {
//         strcpy(risk_level_text, "一般警告");
//     }
//     else
//     {
//         strcpy(risk_level_text, risk_level);
//     }

//     if (found_existing)
//     {
//         fprintf(stderr, "更新现有告警，索引=%d\n", existing_index);
        
//         // 更新现有告警：增加次数，更新最后发生时间
//         char *line = existing_alerts[existing_index];
//         char *tokens[8];  // 修改为8个，匹配实际字段数
//         int token_count = 0;

//         // 解析现有告警数据
//         char *line_copy = strdup(line);
//         if (line_copy == NULL) {
//             fprintf(stderr, "内存分配失败\n");
//             return 0;
//         }
        
//         char *token = strtok(line_copy, "|");
//         while (token && token_count < 8)  // 修改为8
//         {
//             tokens[token_count] = strdup(token);
//             if (tokens[token_count] == NULL) {
//                 fprintf(stderr, "内存分配失败\n");
//                 // 释放已分配的内存
//                 for (int j = 0; j < token_count; j++) {
//                     free(tokens[j]);
//                 }
//                 free(line_copy);
//                 return 0;
//             }
//             token = strtok(NULL, "|");
//             token_count++;
//         }
//         free(line_copy);

//         fprintf(stderr, "解析到%d个字段\n", token_count);

//         if (token_count >= 8)  // 修改为8
//         {
//             // 移除最后一个字段的换行符
//             char *last_field = tokens[7];
//             int len = strlen(last_field);
//             if (len > 0 && last_field[len-1] == '\n') {
//                 last_field[len-1] = '\0';
//             }
            
//             // 更新次数和最后发生时间
//             int current_count = atoi(tokens[4]) + 1;  // 第5个字段是次数

//             // 重写整个文件
//             FILE *write_file = fopen(ALERT_DATA_FILE, "w");
//             if (write_file != NULL)
//             {
//                 for (int i = 0; i < total_alerts; i++)
//                 {
//                     if (i == existing_index)
//                     {
//                         // 写入更新后的告警 - 8个字段
//                         // 格式：ID|内容|风险等级|风险类型|次数|首次出现时间|最后出现时间|状态
//                         fprintf(write_file, "%s|%s|%s|%s|%d|%s|%s|%s\n",
//                                 tokens[0], tokens[1], tokens[2], tokens[3],
//                                 current_count, tokens[5], event_time, tokens[7]);
//                     }
//                     else
//                     {
//                         // 写入原有告警
//                         fputs(existing_alerts[i], write_file);
//                     }
//                 }
//                 fclose(write_file);

//                 fprintf(stderr, "成功更新告警 - ID:%s, 新次数:%d\n", tokens[0], current_count);
//             }
//             else
//             {
//                 fprintf(stderr, "添加告警失败：无法写入告警数据文件\n");
//                 // 释放内存
//                 for (int i = 0; i < token_count; i++)
//                 {
//                     free(tokens[i]);
//                 }
//                 return 0;
//             }
//         }
//         else
//         {
//             fprintf(stderr, "告警数据格式错误，字段数不足\n");
//         }

//         // 释放内存
//         for (int i = 0; i < token_count; i++)
//         {
//             free(tokens[i]);
//         }
//     }
//     else
//     {
//         fprintf(stderr, "添加新告警\n");
        
//         // 添加新告警
//         char alert_id[32];
//         sprintf(alert_id, "alert-%03d", total_alerts + 1);

//         FILE *alert_file = fopen(ALERT_DATA_FILE, "a");
//         if (alert_file == NULL)
//         {
//             fprintf(stderr, "添加告警失败：无法打开告警数据文件\n");
//             return 0;
//         }

//         // 写入新告警数据 - 8个字段
//         // 格式：ID|内容|风险等级|风险类型|次数|首次出现时间|最后出现时间|状态
//         fprintf(alert_file, "%s|%s|%s|%s|%d|%s|%s|%s\n",
//                 alert_id, alert_content, risk_level, risk_type,
//                 1, event_time, event_time, "未处理");

//         fclose(alert_file);

//         fprintf(stderr, "成功添加新告警 - ID:%s\n", alert_id);
//     }

//     // 记录审计日志
//     char *client_ip = get_client_ip();
//     char audit_content[512];
//     snprintf(audit_content, sizeof(audit_content),
//              "添加告警 - 内容:%s, 风险等级:%s, 风险类型:%s, 发生时间:%s",
//              alert_content, risk_level, risk_type, event_time);

//     write_audit_log("告警管理", "成功", "system", client_ip, audit_content, "告警系统");

//     fprintf(stderr, "add_alert函数完成\n");
//     return 1; // 成功返回1
// }
int add_alert(const char *alert_content, const char *risk_level, 
              const char *risk_type, const char *occur_time)
{
    // 1. 验证必需参数（NULL或空字符串检查）
    if (!alert_content || strlen(alert_content) == 0) {
        fprintf(stderr, "添加告警失败：告警内容不能为空\n");
        return 0;
    }
    if (!risk_level || strlen(risk_level) == 0) {
        fprintf(stderr, "添加告警失败：风险等级不能为空\n");
        return 0;
    }
    if (!risk_type || strlen(risk_type) == 0) {
        fprintf(stderr, "添加告警失败：风险类型不能为空\n");
        return 0;
    }

    // 2. 获取当前中国时间（处理时间获取失败的情况）
    char current_time[32];
    if (!get_china_time_string(current_time, sizeof(current_time), "%Y-%m-%d %H:%M:%S")) {
        fprintf(stderr, "添加告警失败：获取时间失败\n");
        return 0;
    }
    const char *event_time = (occur_time && strlen(occur_time) > 0) ? occur_time : current_time;

    // 3. 读取现有告警（使用动态内存避免栈溢出）
    char (*existing_alerts)[MAX_LINE_LENGTH] = malloc(MAX_ALERT_ENTRIES * sizeof(*existing_alerts));
    if (!existing_alerts) {
        fprintf(stderr, "添加告警失败：内存分配失败（existing_alerts）\n");
        return 0;
    }
    int total_alerts = 0;
    int found_existing = 0;
    int existing_index = -1;
    FILE *read_file = fopen(ALERT_DATA_FILE, "r");

    if (read_file != NULL) {
        char line[MAX_LINE_LENGTH];
        while (fgets(line, sizeof(line), read_file) && total_alerts < MAX_ALERT_ENTRIES) {
            // 忽略空行（仅含换行符的行）
            size_t line_len = strlen(line);
            if (line_len <= 1) continue;

            // 保存非空行（去除末尾换行符，避免后续解析问题）
            if (line[line_len - 1] == '\n') {
                line[line_len - 1] = '\0';
            }
            strncpy(existing_alerts[total_alerts], line, MAX_LINE_LENGTH - 1);
            existing_alerts[total_alerts][MAX_LINE_LENGTH - 1] = '\0';

            // 解析告警内容（使用strtok_r确保线程安全）
            char *line_copy = strdup(line);
            if (!line_copy) {
                fprintf(stderr, "添加告警失败：内存分配失败（line_copy）\n");
                free(existing_alerts);
                fclose(read_file);
                return 0;
            }

            char *saveptr;
            char *token = strtok_r(line_copy, "|", &saveptr);  // 第一个字段：ID
            if (token) token = strtok_r(NULL, "|", &saveptr);  // 第二个字段：内容

            if (token && strcmp(token, alert_content) == 0) {
                found_existing = 1;
                existing_index = total_alerts;
            }
            free(line_copy);  // 及时释放临时内存
            total_alerts++;
        }
        fclose(read_file);
    }

    // 4. 转换风险等级文本（避免缓冲区溢出）
    char risk_level_text[MAX_RISK_LEVEL_TEXT];
    if (strcmp(risk_level, "critical") == 0) {
        strncpy(risk_level_text, "严重警告", MAX_RISK_LEVEL_TEXT - 1);
    } else if (strcmp(risk_level, "medium") == 0) {
        strncpy(risk_level_text, "中等警告", MAX_RISK_LEVEL_TEXT - 1);
    } else if (strcmp(risk_level, "low") == 0) {
        strncpy(risk_level_text, "一般警告", MAX_RISK_LEVEL_TEXT - 1);
    } else {
        // 外部输入的风险等级，限制长度
        strncpy(risk_level_text, risk_level, MAX_RISK_LEVEL_TEXT - 1);
    }
    risk_level_text[MAX_RISK_LEVEL_TEXT - 1] = '\0';  // 确保字符串终止

    // 5. 处理现有告警（更新）或新告警（添加）
    int ret = 0;
    if (found_existing) {
        // 5.1 更新现有告警
        char *line = existing_alerts[existing_index];
        char *tokens[8];  // 固定8个字段：ID|内容|等级|类型|次数|首次时间|最后时间|状态
        int token_count = 0;
        char *line_copy = strdup(line);
        if (!line_copy) {
            fprintf(stderr, "添加告警失败：内存分配失败（update line_copy）\n");
            free(existing_alerts);
            return 0;
        }

        // 解析现有字段（使用strtok_r）
        char *saveptr;
        char *token = strtok_r(line_copy, "|", &saveptr);
        while (token && token_count < 8) {
            tokens[token_count] = strdup(token);
            if (!tokens[token_count]) {  // 检查strdup结果
                fprintf(stderr, "添加告警失败：内存分配失败（tokens）\n");
                for (int i = 0; i < token_count; i++) free(tokens[i]);
                free(line_copy);
                free(existing_alerts);
                return 0;
            }
            token = strtok_r(NULL, "|", &saveptr);
            token_count++;
        }
        free(line_copy);

        // 校验字段完整性
        if (token_count < 8) {
            fprintf(stderr, "添加告警失败：现有告警格式错误（字段不足）\n");
            for (int i = 0; i < token_count; i++) free(tokens[i]);
            free(existing_alerts);
            return 0;
        }

        // 更新次数（原次数在第5个字段，索引4）
        int current_count = atoi(tokens[4]) + 1;

        // 写入临时文件（避免直接覆盖原文件导致数据丢失）
        char temp_file[] = "alerts_temp.dat";
        FILE *write_file = fopen(temp_file, "w");
        if (!write_file) {
            fprintf(stderr, "添加告警失败：无法创建临时文件\n");
            for (int i = 0; i < token_count; i++) free(tokens[i]);
            free(existing_alerts);
            return 0;
        }

        // 写入所有告警（更新目标条目）
        for (int i = 0; i < total_alerts; i++) {
            if (i == existing_index) {
                // 格式：ID|内容|等级|类型|次数|首次时间|最后时间|状态
                // 当有新告警发生时，将状态重置为"未处理"
                fprintf(write_file, "%s|%s|%s|%s|%d|%s|%s|%s\n",
                        tokens[0], tokens[1], tokens[2], tokens[3],
                        current_count, tokens[5], event_time, "未处理");
            } else {
                fputs(existing_alerts[i], write_file);
                fputc('\n', write_file);  // 恢复换行符
            }
        }
        fclose(write_file);

        // 替换原文件（原子操作，确保数据安全）
        if (rename(temp_file, ALERT_DATA_FILE) != 0) {
            fprintf(stderr, "添加告警失败：无法替换原文件\n");
            remove(temp_file);  // 清理临时文件
            for (int i = 0; i < token_count; i++) free(tokens[i]);
            free(existing_alerts);
            return 0;
        }

        fprintf(stderr, "成功更新告警 - ID:%s, 新次数:%d\n", tokens[0], current_count);
        // 释放字段内存
        for (int i = 0; i < token_count; i++) free(tokens[i]);
        ret = 1;

    } else {
        // 5.2 添加新告警（生成唯一ID）
        int max_id = 0;
        // 从现有ID中提取最大编号（格式：alert-XXX）
        for (int i = 0; i < total_alerts; i++) {
            char *prefix = "alert-";
            if (strstr(existing_alerts[i], prefix) == existing_alerts[i]) {
                int id = atoi(existing_alerts[i] + strlen(prefix));
                if (id > max_id) max_id = id;
            }
        }
        // 生成新ID（避免重复）
        char alert_id[MAX_ALERT_ID];
        snprintf(alert_id, sizeof(alert_id), "alert-%03d", max_id + 1);

        // 追加写入新告警
        FILE *alert_file = fopen(ALERT_DATA_FILE, "a");
        if (!alert_file) {
            fprintf(stderr, "添加告警失败：无法打开告警数据文件\n");
            free(existing_alerts);
            return 0;
        }

        // 格式：ID|内容|等级|类型|次数|首次时间|最后时间|状态
        fprintf(alert_file, "%s|%s|%s|%s|%d|%s|%s|%s\n",
                alert_id, alert_content, risk_level, risk_type,
                1, event_time, event_time, "未处理");
        fclose(alert_file);

        fprintf(stderr, "成功添加新告警 - ID:%s\n", alert_id);
        ret = 1;
    }

    // 6. 记录审计日志（处理IP为NULL的情况）
    // char *client_ip = get_client_ip();
    // if (!client_ip) client_ip = "unknown";  // 默认为unknown

    // char audit_content[MAX_AUDIT_CONTENT];
    // snprintf(audit_content, sizeof(audit_content),
    //          "添加告警 - 内容:%s, 风险等级:%s(%s), 风险类型:%s, 发生时间:%s",
    //          alert_content, risk_level, risk_level_text, risk_type, event_time);

    // write_audit_log("系统事件", "成功", "system", client_ip, audit_content, "告警系统");

    // 释放动态内存
    free(existing_alerts);
    return ret;
}
// 处理请求
void handle_request(cJSON *request)
{
    cJSON *command = cJSON_GetObjectItem(request, "command");
    if (!command)
    {
        // add_debug_info("缺少command参数");
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "command", "error_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "缺少command参数");

        char *response_string = cJSON_Print(response);
        printf("%s", response_string);
        free(response_string);
        cJSON_Delete(response);
        return;
    }

    const char *cmd = cJSON_GetStringValue(command);
    cJSON *response = cJSON_CreateObject();

    if (strcmp(cmd, "query_alerts") == 0)
    {
        // 查询告警 - 修复参数名匹配问题
        cJSON *start_time = cJSON_GetObjectItem(request, "startTime");
        cJSON *end_time = cJSON_GetObjectItem(request, "endTime");
        cJSON *risk_level = cJSON_GetObjectItem(request, "riskLevel");
        cJSON *risk_type = cJSON_GetObjectItem(request, "riskType");
        cJSON *page = cJSON_GetObjectItem(request, "page");
        cJSON *page_size = cJSON_GetObjectItem(request, "pageSize");

        // 添加参数接收调试信息
        char param_debug[512];
        snprintf(param_debug, sizeof(param_debug), "接收到的参数 - startTime:[%s] endTime:[%s] riskLevel:[%s] riskType:[%s]",
                 start_time ? cJSON_GetStringValue(start_time) : "NULL",
                 end_time ? cJSON_GetStringValue(end_time) : "NULL",
                 risk_level ? cJSON_GetStringValue(risk_level) : "NULL",
                 risk_type ? cJSON_GetStringValue(risk_type) : "NULL");
        // add_debug_info(param_debug);

        int page_num = page ? cJSON_GetNumberValue(page) : 1;
        int size = page_size ? cJSON_GetNumberValue(page_size) : 15;

        cJSON *query_response = query_alerts(
            start_time ? cJSON_GetStringValue(start_time) : NULL,
            end_time ? cJSON_GetStringValue(end_time) : NULL,
            risk_type ? cJSON_GetStringValue(risk_type) : NULL,
            risk_level ? cJSON_GetStringValue(risk_level) : NULL,
            page_num,
            size);

        char *response_string = cJSON_Print(query_response);
        printf("%s", response_string);
        free(response_string);
        cJSON_Delete(query_response);
        cJSON_Delete(response);
        return;
    }
    else if (strcmp(cmd, "handle_selected_alerts") == 0)
    {
        // 处理选中的告警
        handle_selected_alerts(response, request);
    }
    else if (strcmp(cmd, "handle_all_alerts") == 0)
    {
        // 批量处理所有告警
        handle_all_alerts(response);
    }
    else if (strcmp(cmd, "add_alert") == 0)
    {
        // 添加告警
        // add_debug_info("开始处理add_alert命令");
        
        cJSON *content = cJSON_GetObjectItem(request, "content");
        cJSON *risk_level = cJSON_GetObjectItem(request, "riskLevel");
        cJSON *risk_type = cJSON_GetObjectItem(request, "riskType");
        cJSON *occur_time = cJSON_GetObjectItem(request, "occurTime");

        // 添加参数检查调试信息
        char param_debug[512];
        snprintf(param_debug, sizeof(param_debug), "接收到的参数 - content:[%s] riskLevel:[%s] riskType:[%s] occurTime:[%s]",
                 content ? cJSON_GetStringValue(content) : "NULL",
                 risk_level ? cJSON_GetStringValue(risk_level) : "NULL",
                 risk_type ? cJSON_GetStringValue(risk_type) : "NULL",
                 occur_time ? cJSON_GetStringValue(occur_time) : "NULL");
        // add_debug_info(param_debug);

        // 检查必要参数是否存在
        if (!content || !risk_level || !risk_type || !occur_time) {
            // add_debug_info("缺少必要参数，无法添加告警");
            cJSON_AddStringToObject(response, "command", "add_alert_response");
            cJSON_AddBoolToObject(response, "success", 0);
            cJSON_AddStringToObject(response, "message", "缺少必要参数");
        } else {
            // add_debug_info("参数完整，调用add_alert函数");
            

            //  int result = 1;
            int result = add_alert(
                cJSON_GetStringValue(content),
                cJSON_GetStringValue(risk_level),
                cJSON_GetStringValue(risk_type),
                cJSON_GetStringValue(occur_time));

            char result_debug[128];
            snprintf(result_debug, sizeof(result_debug), "add_alert函数返回结果: %d", result);
            // add_debug_info(result_debug);

            if (result)
            {
                // add_debug_info("告警添加成功");
                cJSON_AddStringToObject(response, "command", "add_alert_response");
                cJSON_AddBoolToObject(response, "success", 1);
                cJSON_AddStringToObject(response, "message", "告警添加成功");
            }
            else
            {
                // add_debug_info("告警添加失败");
                cJSON_AddStringToObject(response, "command", "add_alert_response");
                cJSON_AddBoolToObject(response, "success", 0);
                cJSON_AddStringToObject(response, "message", "告警添加失败");
            }
        }
    }
    else
    {
        cJSON_AddStringToObject(response, "command", "error_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "未知命令");
    }

    // 添加调试信息
    if (debug_info.count > 0)
    {
        cJSON *debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++)
        {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug", debug_array);
    }

    // 输出响应
    char *response_string = cJSON_Print(response);
    printf("%s", response_string);

    free(response_string);
    cJSON_Delete(response);
}

int main(void)
{
    // 初始化调试信息
    debug_info.count = 0;
    // add_debug_info("告警管理CGI程序启动");

    // 发送HTTP头
    send_http_header("application/json");

    // 读取POST数据
    char *post_data = read_post_data();
    if (post_data == NULL)
    {
        // add_debug_info("无法读取POST数据");
        // cJSON *response = cJSON_CreateObject();
        // cJSON_AddStringToObject(response, "command", "error_response");
        // cJSON_AddBoolToObject(response, "success", 0);
        // cJSON_AddStringToObject(response, "message", "无法读取POST数据");

        // char *response_string = cJSON_Print(response);
        // printf("%s", response_string);
        printf("{\"success\": false, \"message\": \"无法读取请求数据\"}");
        // cJSON_Delete(response);
        // free(response_string);
        return 0;
    }

    // add_debug_info("解析JSON数据");
    cJSON *json = cJSON_Parse(post_data);
    if (json == NULL)
    {
        // add_debug_info("JSON解析失败");
        // cJSON *response = cJSON_CreateObject();
        // cJSON_AddStringToObject(response, "command", "error_response");
        // cJSON_AddBoolToObject(response, "success", 0);
        // cJSON_AddStringToObject(response, "message", "无效的JSON数据");

        // char *response_string = cJSON_Print(response);
        // printf("%s", response_string);

        // cJSON_Delete(response);
        // free(response_string);
        printf("{\"success\": false, \"message\": \"JSON解析失败\"}");
        free(post_data);
        return 0;
    }
    // printf("{\"success\": true, \"message\": \"Test CGI is working\", \"command\": \"test\", \"alerts\": []}");
    //  // 处理请求
    handle_request(json);

    // // 清理资源
    cJSON_Delete(json);
    free(post_data);

    return 0;
}
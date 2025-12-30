#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "cJSON.h"

// // 日志函数声明
// void log_info(const char *message);
// void log_error(const char *message);

// 配置文件路径
#define LOGROTATE_CONFIG_FILE "/etc/logrotate.d/crsc"
#define CONFIG_FILE "/var/www/goahead/cgi-bin/logrotate_config.json"
#define LOG_FILE "/var/www/goahead/cgi-bin/logrotate_config.log"

char log_msg[256];

// 简单的日志函数
// void log_info(const char *message) {
//     FILE *log_file = fopen(LOG_FILE, "a");
//     if (log_file) {
//         time_t now = time(NULL);
//         struct tm *tm_info = localtime(&now);
//         fprintf(log_file, "%04d-%02d-%02d %02d:%02d:%02d [INFO] %s\n",
//                 tm_info->tm_year + 1900, tm_info->tm_mon + 1, tm_info->tm_mday,
//                 tm_info->tm_hour, tm_info->tm_min, tm_info->tm_sec, message);
//         fclose(log_file);
//     }
// }

// void log_error(const char *message) {
//     FILE *log_file = fopen(LOG_FILE, "a");
//     if (log_file) {
//         time_t now = time(NULL);
//         struct tm *tm_info = localtime(&now);
//         fprintf(log_file, "%04d-%02d-%02d %02d:%02d:%02d [ERROR] %s\n",
//                 tm_info->tm_year + 1900, tm_info->tm_mon + 1, tm_info->tm_mday,
//                 tm_info->tm_hour, tm_info->tm_min, tm_info->tm_sec, message);
//         fclose(log_file);
//     }
// }

// 读取配置文件
cJSON *read_config_file() {
    FILE *file = fopen(CONFIG_FILE, "r");
    if (!file) {
        // 如果文件不存在，创建默认配置
        cJSON *default_config = cJSON_CreateObject();
        cJSON_AddNumberToObject(default_config, "rotate_count", 8);
        cJSON_AddStringToObject(default_config, "rotate_frequency", "weekly");
        return default_config;
    }
    
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    char *json_data = malloc(file_size + 1);
    if (!json_data) {
        fclose(file);
        return NULL;
    }
    
    fread(json_data, 1, file_size, file);
    json_data[file_size] = '\0';
    fclose(file);
    
    cJSON *config = cJSON_Parse(json_data);
    free(json_data);
    
    return config;
}

// 保存配置文件
int save_config_file(cJSON *config) {
    FILE *file = fopen(CONFIG_FILE, "w");
    if (!file) {
        return 0;
    }
    
    char *json_str = cJSON_Print(config);
    if (!json_str) {
        fclose(file);
        return 0;
    }
    
    fprintf(file, "%s", json_str);
    free(json_str);
    fclose(file);
    
    return 1;
}

// 更新logrotate配置文件
int update_logrotate_config(int rotate_count, const char *rotate_frequency) {
    FILE *file = fopen(LOGROTATE_CONFIG_FILE, "w");
    if (!file) {
        snprintf(log_msg, sizeof(log_msg), "无法打开logrotate配置文件: %s", LOGROTATE_CONFIG_FILE);
        fprintf(stderr, "%s\n", log_msg);
        return 0;
    }
    
    fprintf(file, "/var/log/crsc/log.txt  /var/local/alert_data.txt { \n");
    fprintf(file, "    %s\n", rotate_frequency);
    fprintf(file, "    rotate %d\n", rotate_count);
    fprintf(file, "    compress\n");
    fprintf(file, "    delaycompress\n");
    fprintf(file, "    missingok\n");
    fprintf(file, "    notifempty\n");
    fprintf(file, "    copytruncate\n");
    fprintf(file, "    create 0644 root root\n");
    fprintf(file, "    dateext\n");
    fprintf(file, "    dateformat -%%Y%%m%%d\n");
    fprintf(file, "    extension .txt\n");
    fprintf(file, "}\n");
    
    fclose(file);
    
    // snprintf(log_msg, sizeof(log_msg), "logrotate配置文件更新成功，保留%d个文件，频率: %s", rotate_count, rotate_frequency);
    // log_info(log_msg);
    
    return 1;
}

// 处理保存配置操作
void handle_save(cJSON *request, cJSON *response) {
    cJSON *rotate_count_item = cJSON_GetObjectItem(request, "rotate_count");
    cJSON *rotate_frequency_item = cJSON_GetObjectItem(request, "rotate_frequency");
    
    if (!rotate_count_item || !cJSON_IsNumber(rotate_count_item) ||
        !rotate_frequency_item || !cJSON_IsString(rotate_frequency_item)) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无效的参数");
        return;
    }
    
    int rotate_count = rotate_count_item->valueint;
    const char *rotate_frequency = rotate_frequency_item->valuestring;
    
    // 验证参数范围
    if (rotate_count < 1 || rotate_count > 52) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "保留文件数量必须在1-52之间");
        return;
    }
    
    // 验证频率参数
    const char *valid_frequencies[] = {"daily", "weekly", "monthly", "yearly"};
    int valid = 0;
    for (int i = 0; i < 4; i++) {
        if (strcmp(rotate_frequency, valid_frequencies[i]) == 0) {
            valid = 1;
            break;
        }
    }
    
    if (!valid) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无效的轮换频率");
        return;
    }
    
    //snprintf(log_msg, sizeof(log_msg), "收到日志告警存储配置请求，保留%d个文件，频率: %s", rotate_count, rotate_frequency);
    // log_info(log_msg);
    
    // 更新logrotate配置
    if (!update_logrotate_config(rotate_count, rotate_frequency)) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "更新logrotate配置失败");
        return;
    }
    
    // 保存到配置文件
    cJSON *config = cJSON_CreateObject();
    cJSON_AddNumberToObject(config, "rotate_count", rotate_count);
    cJSON_AddStringToObject(config, "rotate_frequency", rotate_frequency);
    
    if (!save_config_file(config)) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "保存配置文件失败");
        cJSON_Delete(config);
        return;
    }
    
    cJSON_Delete(config);
    
    cJSON_AddBoolToObject(response, "success", 1);
    cJSON_AddStringToObject(response, "message", "配置保存成功");
    
    //snprintf(log_msg, sizeof(log_msg), "日志告警存储配置保存成功，保留%d个文件，频率: %s", rotate_count, rotate_frequency);
    //log_info(log_msg);
}

// 处理获取配置操作
void handle_get(cJSON *response) {
    cJSON *config = read_config_file();
    if (!config) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "读取配置失败");
        return;
    }
    
    cJSON_AddBoolToObject(response, "success", 1);
    
    cJSON *rotate_count = cJSON_GetObjectItem(config, "rotate_count");
    cJSON *rotate_frequency = cJSON_GetObjectItem(config, "rotate_frequency");
    
    if (rotate_count && cJSON_IsNumber(rotate_count)) {
        cJSON_AddNumberToObject(response, "rotate_count", rotate_count->valueint);
    } else {
        cJSON_AddNumberToObject(response, "rotate_count", 8); // 默认值
    }
    
    if (rotate_frequency && cJSON_IsString(rotate_frequency)) {
        cJSON_AddStringToObject(response, "rotate_frequency", rotate_frequency->valuestring);
    } else {
        cJSON_AddStringToObject(response, "rotate_frequency", "weekly"); // 默认值
    }
    
    cJSON_Delete(config);
}

int main() {
    printf("Content-Type: application/json\n\n");
    
    // 读取POST数据
    char *content_length_str = getenv("CONTENT_LENGTH");
    if (!content_length_str) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无法获取请求内容长度");
        printf("%s\n", cJSON_Print(response));
        cJSON_Delete(response);
        return 0;
    }
    
    int content_length = atoi(content_length_str);
    if (content_length <= 0) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无效的请求内容长度");
        printf("%s\n", cJSON_Print(response));
        cJSON_Delete(response);
        return 0;
    }
    
    char *post_data = malloc(content_length + 1);
    if (!post_data) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "内存分配失败");
        printf("%s\n", cJSON_Print(response));
        cJSON_Delete(response);
        return 0;
    }
    
    fread(post_data, 1, content_length, stdin);
    post_data[content_length] = '\0';
    
    // 解析JSON请求
    cJSON *request = cJSON_Parse(post_data);
    free(post_data);
    
    if (!request) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无效的JSON格式");
        printf("%s\n", cJSON_Print(response));
        cJSON_Delete(response);
        return 0;
    }
    
    cJSON *action_item = cJSON_GetObjectItem(request, "action");
    if (!action_item || !cJSON_IsString(action_item)) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "缺少action参数");
        printf("%s\n", cJSON_Print(response));
        cJSON_Delete(request);
        cJSON_Delete(response);
        return 0;
    }
    
    cJSON *response = cJSON_CreateObject();
    
    const char *action = action_item->valuestring;
    if (strcmp(action, "save") == 0) {
        handle_save(request, response);
    } else if (strcmp(action, "get") == 0) {
        handle_get(response);
    } else {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "未知的action参数");
    }
    
    printf("%s\n", cJSON_Print(response));
    
    cJSON_Delete(request);
    cJSON_Delete(response);
    
    return 0;
}
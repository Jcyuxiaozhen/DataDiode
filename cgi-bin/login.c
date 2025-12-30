#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include <time.h>

// 修改密码文件路径到工作目录内
#define PASSWD_FILE "/var/local/passwd.txt"
#define AUDIT_LOG_FILE "/var/local/audit_logs.json"

// // 默认用户名和密码（仅在无法读取密码文件时使用）
#define DEFAULT_USERNAME "admin123"
#define DEFAULT_PASSWORD "admin123"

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
    char *data = NULL;
    size_t content_length = 0;
    char *content_length_str = getenv("CONTENT_LENGTH");

    if (content_length_str != NULL)
    {
        add_debug_info("读取POST数据长度");
        content_length = atol(content_length_str);
    }
    else
    {
        add_debug_info("没有CONTENT_LENGTH环境变量");
        return NULL; // 没有内容长度，返回NULL
    }

    if (content_length <= 0)
    {
        add_debug_info("POST数据长度无效");
        return NULL; // 内容长度无效，返回NULL
    }
        char msg[256];
        snprintf(msg, sizeof(msg), "收到请求，内容长度: %ld", content_length);
        add_debug_info(msg);

    // 分配内存存储POST数据
    data = (char *)malloc(content_length + 1);
    if (data == NULL)
    {   
        add_debug_info("POST数据内存分配失败");
        return NULL; // 内存分配失败，返回NULL
    }

    // 从标准输入读取POST数据
    if (fread(data, 1, content_length, stdin) != content_length)
    {
        add_debug_info("POST数据读取失败");
        free(data);
        return NULL; // 读取失败，返回NULL
    }

    data[content_length] = '\0'; // 添加字符串结束符
    return data;
}

// 发送HTTP响应头
void send_http_header(const char *content_type)
{
    printf("Content-Type: %s\r\n", content_type);
    printf("Cache-Control: no-cache, no-store, must-revalidate\r\n");
    printf("Pragma: no-cache\r\n");
    printf("Expires: 0\r\n");
    printf("\r\n"); // 空行表示头部结束
}
// 获取用户角色
void get_user_role(const char *username, const char *password, char *role)
{
    if (role == NULL) return;
    
    // 默认角色
    strcpy(role, "user");
    
    // 如果是默认用户
    if (strcmp(username, DEFAULT_USERNAME) == 0 &&
        strcmp(password, DEFAULT_PASSWORD) == 0)
    {
        strcpy(role, "admin");
        return;
    }
    
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file == NULL) return;
    
    char line[256];
    while (fgets(line, sizeof(line), passwd_file) != NULL)
    {
        // 去除行尾的换行符
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n') line[len - 1] = '\0';
        if (len > 1 && line[len - 2] == '\r') line[len - 2] = '\0';
        
        // 跳过空行
        if (strlen(line) == 0) continue;
        
        // 查找用户名和密码分隔符
        char *separator = strchr(line, ':');
        if (separator != NULL)
        {
            *separator = '\0';
            char *file_username = line;
            char *file_password = separator + 1;
            
            // 查找密码和角色的分隔符
            char *role_separator = strchr(file_password, ':');
            char *file_role = "user"; // 默认角色
            
            // 在get_user_role函数中，修改角色提取逻辑
            if (role_separator != NULL)
            {
                *role_separator = '\0';
                file_role = role_separator + 1;
                
                // 查找角色和时间戳的分隔符
                char *timestamp_separator = strchr(file_role, ':');
                if (timestamp_separator != NULL) {
                    *timestamp_separator = '\0'; // 只保留角色名称部分
                }
                
                // 去除角色前后可能的空格
                while (*file_role == ' ' || *file_role == '	')
                    file_role++;
                char *role_end = file_role + strlen(file_role) - 1;
                while (role_end > file_role && (*role_end == ' ' || *role_end == '	'))
                    *role_end-- = '\0';
            }

            // 去除用户名和密码前后可能的空格
            while (*file_username == ' ' || *file_username == '\t')
                file_username++;
            char *end = file_username + strlen(file_username) - 1;
            while (end > file_username && (*end == ' ' || *end == '\t'))
                *end-- = '\0';

            while (*file_password == ' ' || *file_password == '\t')
                file_password++;
            end = file_password + strlen(file_password) - 1;
            while (end > file_password && (*end == ' ' || *end == '\t'))
                *end-- = '\0';

            fprintf(stderr, "解析后 - 用户名: '%s', 密码: '%s', 角色: '%s'\n", 
                    file_username, file_password, file_role);

            // 比较用户名和密码
            if (strcmp(username, file_username) == 0 &&
                strcmp(password, file_password) == 0)
            {
                strcpy(role, file_role);
                break;
            }
        }
    }
    
    fclose(passwd_file);
}
// 从密码文件中验证用户名和密码
// 返回值: 1=验证成功, 0=用户名或密码错误, -1=用户被禁用
int validate_credentials(const char *username, const char *password)
{
    if (username == NULL || password == NULL)
    {
        return 0; // 用户名或密码为空，验证失败
    }

    // 打印调试信息
    fprintf(stderr, "尝试验证用户: '%s', 密码: '%s'\n", username, password);
    add_debug_info("开始验证用户凭据");

    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file == NULL)
    {
        // 如果无法打开密码文件，使用默认用户名和密码
        fprintf(stderr, "无法打开密码文件: %s\n", PASSWD_FILE);
        add_debug_info("无法打开密码文件，使用默认凭据");
        if (strcmp(username, DEFAULT_USERNAME) == 0 &&
            strcmp(password, DEFAULT_PASSWORD) == 0)
        {
            // 移除角色相关代码
            return 1; // 验证成功
        }
        return 0; // 验证失败
    }

    fprintf(stderr, "成功打开密码文件: %s\n", PASSWD_FILE);
    add_debug_info("成功打开密码文件");

    char line[256];
    int found = 0;
    int line_count = 0;

    // 逐行读取密码文件
    while (fgets(line, sizeof(line), passwd_file) != NULL)
    {
        line_count++;
        // 去除行尾的换行符
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n')
        {
            line[len - 1] = '\0';
        }

        // 去除可能存在的回车符
        if (len > 1 && line[len - 2] == '\r')
        {
            line[len - 2] = '\0';
        }

        // 跳过空行
        if (strlen(line) == 0)
        {
            fprintf(stderr, "第%d行: 空行，跳过\n", line_count);
            continue;
        }

        fprintf(stderr, "第%d行: '%s'\n", line_count, line);

        // 查找用户名和密码分隔符（冒号）
        char *separator = strchr(line, ':');
        if (separator != NULL)
        {
            *separator = '\0'; // 将分隔符替换为字符串结束符
            char *file_username = line;
            char *file_password = separator + 1;
            
            // 查找密码和角色的分隔符
            char *role_separator = strchr(file_password, ':');
            char *file_role = NULL;
            char *file_last_login = NULL;
            char *file_status = NULL;
            char *file_locked = NULL;
            
            if (role_separator != NULL)
            {
                *role_separator = '\0';
                file_role = role_separator + 1;
                
                // 查找角色和最后登录时间的分隔符
                char *last_login_separator = strchr(file_role, ':');
                if (last_login_separator != NULL)
                {
                    *last_login_separator = '\0';
                    file_last_login = last_login_separator + 1;
                    
                    // 查找最后登录时间和状态的分隔符
                    char *status_separator = strchr(file_last_login, ':');
                    if (status_separator != NULL)
                    {
                        *status_separator = '\0';
                        file_status = status_separator + 1;
                        
                        // 查找状态和锁定状态的分隔符
                        char *locked_separator = strchr(file_status, ':');
                        if (locked_separator != NULL)
                        {
                            *locked_separator = '\0';
                            file_locked = locked_separator + 1;
                        }
                    }
                }
            }

            // 去除用户名和密码前后可能的空格
            while (*file_username == ' ' || *file_username == '\t')
                file_username++;
            char *end = file_username + strlen(file_username) - 1;
            while (end > file_username && (*end == ' ' || *end == '\t'))
                *end-- = '\0';

            while (*file_password == ' ' || *file_password == '\t')
                file_password++;
            end = file_password + strlen(file_password) - 1;
            while (end > file_password && (*end == ' ' || *end == '\t'))
                *end-- = '\0';

            fprintf(stderr, "解析后 - 用户名: '%s', 密码: '%s', 状态: '%s'\n", 
                    file_username, file_password, file_status ? file_status : "未知");

            // 比较用户名和密码
            if (strcmp(username, file_username) == 0 &&
                strcmp(password, file_password) == 0)
            {
                fprintf(stderr, "找到匹配的用户名和密码!\n");
                add_debug_info("找到匹配的用户名和密码");
                
                // 检查用户状态是否为禁用
                if (file_status != NULL && strcmp(file_status, "disabled") == 0)
                {
                    fprintf(stderr, "用户已被禁用，拒绝登录\n");
                    add_debug_info("用户已被禁用，拒绝登录");
                    fclose(passwd_file);
                    return -1; // 用户被禁用
                }
                else
                {
                    found = 1; // 验证成功
                }
                break; // 找到匹配项，跳出循环
            }
        }
        else
        {
            fprintf(stderr, "第%d行: 格式错误，没有找到分隔符':'\n", line_count);
        }
    }

    fprintf(stderr, "密码文件共读取了%d行\n", line_count);
    fclose(passwd_file);
    return found;
}

/**
 * 获取当前中国时区的格式化时间字符串
 * @param time_str 输出缓冲区
 * @param buffer_size 缓冲区大小
 * @param format 时间格式字符串，如果为NULL则使用默认格式
 * @return 成功返回1，失败返回0
 */
int get_china_time_string(char *time_str, size_t buffer_size, const char *format) {
    if (!time_str || buffer_size == 0) {
        return 0;
    }
    
    time_t now = time(NULL);
    
    // 设置环境变量TZ为Asia/Shanghai
    putenv("TZ=Asia/Shanghai");
    tzset(); // 重新加载时区信息
    
    // 获取中国时区的时间
    struct tm *tm_info = localtime(&now);
    if (!tm_info) {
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

// 记录登录日志
void log_login_attempt(const char *username, int success)
{
    FILE *log_file = fopen("/tmp/login_log.txt", "a");
    if (log_file != NULL)
    {
             char time_str[64];
        
        // 使用封装的时间函数
        if (get_china_time_string(time_str, sizeof(time_str), NULL)) {
            fprintf(log_file, "[%s] 用户 '%s' 登录%s\n",
                    time_str, username, success ? "成功" : "失败");
        } else {
            fprintf(log_file, "[时间获取失败] 用户 '%s' 登录%s\n",
                    username, success ? "成功" : "失败");
        }

        fclose(log_file);
    }
}

// 写入审计日志
// void write_audit_log(const char *log_type, const char *result, 
//                     const char *username, const char *ip_address, 
//                     const char *content, const char *source) {
//     FILE *log_file = fopen(AUDIT_LOG_FILE, "a");
//     if (log_file != NULL) {
//         time_t now = time(NULL);
//         char time_str[64];
        
//         // 设置环境变量TZ为Asia/Shanghai
//         putenv("TZ=Asia/Shanghai");
//         tzset(); // 重新加载时区信息
        
//         // 获取中国时区的时间
//         struct tm *tm_info = localtime(&now);
//         strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", tm_info);
        
//         // 重置时区为系统默认
//         putenv("TZ=");
//         tzset();
        
//         // 创建JSON对象
//         cJSON *json = cJSON_CreateObject();
//         cJSON_AddStringToObject(json, "timestamp", time_str);
//         cJSON_AddStringToObject(json, "type", log_type ? log_type : "");
//         cJSON_AddStringToObject(json, "result", result ? result : "");
//         cJSON_AddStringToObject(json, "username", username ? username : "");
//         cJSON_AddStringToObject(json, "ip", ip_address ? ip_address : "");
//         cJSON_AddStringToObject(json, "content", content ? content : "");
//         cJSON_AddStringToObject(json, "source", source ? source : "");
        
//         // 转换为JSON字符串并写入文件
//         char *json_string = cJSON_Print(json);
//         if (json_string) {
//             fprintf(log_file, "%s\n", json_string);
//             free(json_string);
//         }
        
//         cJSON_Delete(json);
//         fclose(log_file);
//     }
// }

// // 获取客户端IP地址
// char* get_client_ip() {
//     char *ip = getenv("REMOTE_ADDR");
//     if (ip == NULL) {
//         ip = getenv("HTTP_X_FORWARDED_FOR");
//         if (ip == NULL) {
//             ip = getenv("HTTP_X_REAL_IP");
//             if (ip == NULL) {
//                 ip = "unknown";
//             }
//         }
//     }
//     return ip;
// }

// 添加更新用户最后登录时间的函数
void update_last_login(const char *username)
{
    add_debug_info("开始更新最后登录时间");
    
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file == NULL) {
        add_debug_info("无法打开密码文件进行读取");
         fprintf(stderr, "无法打开密码文件进行读取\n");
        // 删除这行: printf("无法打开密码文件进行读取\n");
        return;
    }
    
    // 读取所有用户信息
    char lines[50][256]; // 假设最多50个用户，每行最多256字符
    int line_count = 0;
    
    while (fgets(lines[line_count], sizeof(lines[0]), passwd_file) != NULL && line_count < 50)
    {
        line_count++;
    }
    
    fclose(passwd_file);
    
    // 更新指定用户的最后登录时间
    time_t now = time(NULL);
    int updated = 0;
    char debug_msg[256];
    
    snprintf(debug_msg, sizeof(debug_msg), "查找用户: %s", username);
    add_debug_info(debug_msg);
    
    for (int i = 0; i < line_count; i++)
    {
        char *line = lines[i];
        char *username_end = strchr(line, ':');
        
        if (username_end != NULL)
        {
            size_t username_len = username_end - line;
            if (strncmp(line, username, username_len) == 0 && strlen(username) == username_len)
            {
                // 找到匹配的用户，更新最后登录时间
                char new_line[256];
                char *password_end = strchr(username_end + 1, ':');
                
                if (password_end != NULL)
                {
                    char *role_end = strchr(password_end + 1, ':');
                    
                    if (role_end != NULL)
                    {
                        // 保留用户名、密码和角色，更新最后登录时间和其他状态
                        int prefix_len = role_end - line + 1;
                        char prefix[256];
                        strncpy(prefix, line, prefix_len);
                        prefix[prefix_len] = '\0';
                        
                        char *status_start = strchr(role_end + 1, ':');
                        char status_info[256] = "启用:正常";
                        
                        if (status_start != NULL)
                        {
                            strcpy(status_info, status_start + 1);
                            // 移除可能的换行符
                            char *newline = strchr(status_info, '\n');
                            if (newline != NULL) *newline = '\0';
                        }
                        
                        snprintf(new_line, sizeof(new_line), "%s%ld:%s\n", prefix, (long)now, status_info);
                        strcpy(lines[i], new_line);
                        updated = 1;
                    }
                }
            }
        }
    }
    
    // 如果更新了用户信息，写回文件
    if (updated)
    {
        add_debug_info("找到用户并更新了登录时间");
        passwd_file = fopen(PASSWD_FILE, "w");
        if (passwd_file != NULL)
        {
            for (int i = 0; i < line_count; i++)
            {
                fputs(lines[i], passwd_file);
                // 添加调试信息，打印每一行写入的内容
                fprintf(stderr, "写入第%d行: %s", i+1, lines[i]);
                add_debug_info(lines[i]);
            }
            fclose(passwd_file);
            add_debug_info("成功写入更新后的密码文件");
            fprintf(stderr, "成功写入更新后的密码文件\n");
            
        }
        else
        {
            add_debug_info("无法打开密码文件进行写入");
            fprintf(stderr, "无法打开密码文件进行写入\n");
           
        }
    }
    else
    {
        add_debug_info("未找到匹配的用户，登录时间未更新");
       fprintf(stderr, "未找到匹配的用户，登录时间未更新\n");
    }
}

// 在用户成功登录后调用此函数
// 在login_success为真时调用update_last_login
// 例如在main函数中处理登录请求的部分：
// if (login_success)
// {
//     // 现有代码
//     cJSON_AddStringToObject(response, "message", "登录成功");
//     char role[50] = "user"; // 默认角色
//     get_user_role(username, password, role);
//     cJSON_AddStringToObject(response, "role", role);
    
//     // 添加更新最后登录时间的调用
//     update_last_login(username);
// }

int main(void)
{
    // 初始化调试信息
    debug_info.count = 0;
    add_debug_info("CGI程序启动");

    char *post_data = NULL;
    cJSON *json = NULL;
    cJSON *response = NULL;
    cJSON *username_json = NULL;
    cJSON *password_json = NULL;
    char *username = NULL;
    char *password = NULL;
    char *response_str = NULL;
    int login_success = 0;

    // 发送HTTP头
    add_debug_info("发送HTTP头");
    send_http_header("application/json");

    // 读取POST数据
    post_data = read_post_data();
    if (post_data == NULL)
    {
        // 创建错误响应
        add_debug_info("POST数据为空，创建错误响应");
        response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "command", "error_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无效的请求数据");
        // 添加调试信息数组
        cJSON* debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++) {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug_info", debug_array);
        response_str = cJSON_Print(response);
        printf("%s", response_str);

        cJSON_Delete(response);
        free(response_str);
        return 0;
    }

    // 解析JSON数据
    add_debug_info("开始解析JSON数据");
    json = cJSON_Parse(post_data);
    if (json == NULL)
    {
        // 创建错误响应
        add_debug_info("JSON解析失败，创建错误响应");
        response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "command", "error_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无效的JSON格式");
// 添加调试信息数组
        cJSON* debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++) {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug_info", debug_array);
        response_str = cJSON_Print(response);
        printf("%s", response_str);

        cJSON_Delete(json);
        cJSON_Delete(response);
        free(response_str);
        free(post_data);
        return 0;
    }

    // 获取command字段
    add_debug_info("获取command字段");
    cJSON *command_json = cJSON_GetObjectItem(json, "command");
    if (command_json == NULL || !cJSON_IsString(command_json))
    {
        // 创建错误响应
        add_debug_info("缺少command字段，创建错误响应");
        response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "command", "error_response");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "缺少command字段");
// 添加调试信息数组
        cJSON* debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++) {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug_info", debug_array);
        response_str = cJSON_Print(response);
        printf("%s", response_str);

        cJSON_Delete(json);
        cJSON_Delete(response);
        free(response_str);
        free(post_data);
        return 0;
    }
    // 根据command类型处理不同的请求
    char *command = command_json->valuestring;
    add_debug_info("处理command类型: login");
    if (strcmp(command, "login") == 0)
    {
        // 处理登录请求
        add_debug_info("获取data字段");
        cJSON *data_json = cJSON_GetObjectItem(json, "data");
        if (data_json == NULL)
        {
            // 创建错误响应
            add_debug_info("缺少data字段，创建错误响应");
            response = cJSON_CreateObject();
            cJSON_AddStringToObject(response, "command", "login_response");
            cJSON_AddBoolToObject(response, "success", 0);
            cJSON_AddStringToObject(response, "message", "缺少data字段");
// 添加调试信息数组
        cJSON* debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++) {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug_info", debug_array);
            response_str = cJSON_Print(response);
            printf("%s", response_str);

            cJSON_Delete(json);
            cJSON_Delete(response);
            free(response_str);
            free(post_data);
            return 0;
        }

        // 获取用户名和密码 
        add_debug_info("获取用户名和密码字段");
        username_json = cJSON_GetObjectItem(data_json, "username");
        password_json = cJSON_GetObjectItem(data_json, "password");

        if (username_json == NULL || password_json == NULL ||
            !cJSON_IsString(username_json) || !cJSON_IsString(password_json))
        {
            add_debug_info("用户名或密码字段无效");
            // 创建错误响应
            response = cJSON_CreateObject();
            cJSON_AddStringToObject(response, "command", "login_response");
            cJSON_AddBoolToObject(response, "success", 0);
            cJSON_AddStringToObject(response, "message", "缺少用户名或密码");
            // 添加调试信息数组
            cJSON *debug_array = cJSON_CreateArray();
            for (int i = 0; i < debug_info.count; i++)
            {
                cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
            }
            cJSON_AddItemToObject(response, "debug_info", debug_array);
            response_str = cJSON_Print(response);
            printf("%s", response_str);

            cJSON_Delete(json);
            cJSON_Delete(response);
            free(response_str);
            free(post_data);
            return 0;
        }

        username = username_json->valuestring;
        password = password_json->valuestring;

        // 验证用户名和密码
        add_debug_info("开始验证用户名和密码");
        int validation_result = validate_credentials(username, password);
        login_success = (validation_result == 1);
        
        if (validation_result == 1) {
            add_debug_info("用户名和密码验证成功");
        } else if (validation_result == -1) {
            add_debug_info("用户已被禁用");
        } else {
            add_debug_info("用户名和密码验证失败");
        }

        // 记录登录尝试
        add_debug_info("记录登录尝试");
        log_login_attempt(username, login_success);
        
//         char *client_ip = get_client_ip();
//         char audit_content[256];
//         if (validation_result == 1) {
//             snprintf(audit_content, sizeof(audit_content), "用户登录成功");
//             write_audit_log("login", "success", username, client_ip, audit_content, "login_system");
//         } else      // 记录审计日志
//    if (validation_result == -1) {
//             snprintf(audit_content, sizeof(audit_content), "禁用用户尝试登录");
//             write_audit_log("login", "failure", username, client_ip, audit_content, "login_system");
//         } else {
//             snprintf(audit_content, sizeof(audit_content), "用户名或密码错误");
//             write_audit_log("login", "failure", username, client_ip, audit_content, "login_system");
//         }

        // 创建响应
        // 创建响应
        // add_debug_info("创建登录响应");
        response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "command", "login_response");
        cJSON_AddBoolToObject(response, "success", login_success);

        if (login_success)
        {
            // add_debug_info("添加成功登录消息");
            cJSON_AddStringToObject(response, "message", "登录成功");
            // 添加用户角色信息
            char role[50] = "user"; // 默认角色
            get_user_role(username, password, role);
            cJSON_AddStringToObject(response, "role", role);
             // 添加更新最后登录时间的调用
            update_last_login(username);
        }
        else
        {
            // 根据验证结果显示不同的错误消息
            if (validation_result == -1) {
                cJSON_AddStringToObject(response, "message", "用户已被禁用，无法登录");
            } else {
                cJSON_AddStringToObject(response, "message", "用户名或密码错误");
            }
        }

        // 添加调试信息数组
        cJSON *debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++)
        {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug_info", debug_array);

        // 发送响应
        response_str = cJSON_Print(response);
        printf("%s", response_str);

        // 清理资源
        cJSON_Delete(json);
        cJSON_Delete(response);
        free(response_str);
        free(post_data);

        return 0;
    }
}
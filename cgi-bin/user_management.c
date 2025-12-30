#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include <time.h>

// 密码文件路径
#define PASSWD_FILE "/var/local/passwd.txt"
#define AUDIT_LOG_FILE "/var/local/audit_logs.json"



// typedef struct {
//     char username[32];
//     char password[64];
//     char role[32];
//     time_t last_login;
//     char status[16];
//     char lock_status[16];
// } User;

typedef struct {
    char messages[20][256];
    int count;
} DebugInfo;

// 全局调试信息
DebugInfo debug_info;

// 添加调试信息
void add_debug_info(const char *message) {
     // 输出到错误流
    fprintf(stderr, "[ALERT_DEBUG] %s\n", message);
    fflush(stderr);
    if (debug_info.count < 20) {
        time_t now = time(NULL);
        struct tm *t = localtime(&now);
        char timestamp[20];
        strftime(timestamp, sizeof(timestamp), "%H:%M:%S", t);

        snprintf(debug_info.messages[debug_info.count], 256, "[%s] %s", timestamp, message);
        debug_info.count++;
    }
}

// 读取POST数据
char *read_post_data(void) {
    char *data = NULL;
    size_t content_length = 0;
    char *content_length_str = getenv("CONTENT_LENGTH");

    if (content_length_str != NULL) {
        add_debug_info("读取POST数据长度");
        content_length = atol(content_length_str);
    } else {
        add_debug_info("没有CONTENT_LENGTH环境变量");
        return NULL; // 没有内容长度，返回NULL
    }

    if (content_length <= 0) {
        add_debug_info("POST数据长度无效");
        return NULL; // 内容长度无效，返回NULL
    }
    
    char msg[256];
    snprintf(msg, sizeof(msg), "收到请求，内容长度: %ld", content_length);
    add_debug_info(msg);

    // 分配内存存储POST数据
    data = (char *)malloc(content_length + 1);
    if (data == NULL) {   
        add_debug_info("POST数据内存分配失败");
        return NULL; // 内存分配失败，返回NULL
    }

    // 从标准输入读取POST数据
    if (fread(data, 1, content_length, stdin) != content_length) {
        add_debug_info("POST数据读取失败");
        free(data);
        return NULL; // 读取失败，返回NULL
    }

    data[content_length] = '\0'; // 添加字符串结束符
    return data;
}

// 发送HTTP响应头
void send_http_header(const char *content_type) {
    printf("Content-Type: %s\r\n", content_type);
    printf("Cache-Control: no-cache, no-store, must-revalidate\r\n");
    printf("Pragma: no-cache\r\n");
    printf("Expires: 0\r\n");
    printf("\r\n"); // 空行表示头部结束
}

// 写入审计日志
// void write_audit_log(const char *log_type, const char *result, 
//                     const char *username, const char *ip_address, 
//                     const char *content, const char *source) {
//     // 添加调试信息
//     char debug_msg[512];
//     snprintf(debug_msg, sizeof(debug_msg), "开始写入审计日志，文件路径：%s", AUDIT_LOG_FILE);
//     add_debug_info(debug_msg);
    
//     snprintf(debug_msg, sizeof(debug_msg), "日志内容：%s", content ? content : "NULL");
//     add_debug_info(debug_msg);
    
//     FILE *log_file = fopen(AUDIT_LOG_FILE, "a");
//     if (log_file != NULL) {
//         add_debug_info("审计日志文件打开成功");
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
//             add_debug_info("审计日志写入成功");
//             free(json_string);
//         } else {
//             add_debug_info("JSON字符串创建失败");
//         }
        
//         cJSON_Delete(json);
//         fclose(log_file);
//     } else {
//         add_debug_info("审计日志文件打开失败");
//     }
// }

// 获取客户端IP地址
char* get_client_ip() {
    char *ip = getenv("REMOTE_ADDR");
    if (!ip) {
        ip = getenv("HTTP_X_FORWARDED_FOR");
        if (!ip) {
            ip = getenv("HTTP_X_REAL_IP");
            if (!ip) {
                ip = "unknown";
            }
        }
    }
    return ip;
}

// 添加用户
void add_user(cJSON *response, cJSON *json) {
    // 获取data对象
    cJSON *data_json = cJSON_GetObjectItem(json, "data");
    if (!data_json || !cJSON_IsObject(data_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少data对象");
        return;
    }
    
    // 从data对象中获取用户信息
    cJSON *username_json = cJSON_GetObjectItem(data_json, "username");
    cJSON *password_json = cJSON_GetObjectItem(data_json, "password");
    cJSON *role_json = cJSON_GetObjectItem(data_json, "role");
    
    // 验证必要字段
    if (!username_json || !cJSON_IsString(username_json) ||
        !role_json || !cJSON_IsString(role_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少必要的用户信息");
        return;
    }
    
    char *username = username_json->valuestring;
    char *password = "123456"; // 默认密码
    char *role = role_json->valuestring;
    
    // 如果提供了密码，则使用提供的密码
    if (password_json && cJSON_IsString(password_json)) {
        password = password_json->valuestring;
    }
    
    // 检查用户名是否已存在
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file != NULL) {
        char line[256];
        while (fgets(line, sizeof(line), passwd_file) != NULL) {
            char *file_username = line;
            char *separator = strchr(line, ':');
            if (separator != NULL) {
                *separator = '\0';
                if (strcmp(file_username, username) == 0) {
                    fclose(passwd_file);
                    cJSON_AddStringToObject(response, "result", "error");
                    cJSON_AddStringToObject(response, "message", "用户名已存在");
                    return;
                }
            }
        }
        fclose(passwd_file);
    }
    
    // 添加新用户到密码文件
    passwd_file = fopen(PASSWD_FILE, "a");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件");
        return;
    }
    
    // 格式：用户名:密码:角色:最后登录时间:状态:锁定状态
    fprintf(passwd_file, "%s:%s:%s:never:enabled:normal\n", username, password, role);
    fclose(passwd_file);
    
    // 记录审计日志
    // char *client_ip = get_client_ip();
    // char audit_content[256];
    // snprintf(audit_content, sizeof(audit_content), "创建新用户：%s，角色：%s", username, role);
    // write_audit_log("user_management", "success", "admin", client_ip, audit_content, "user_management_system");
    
    cJSON_AddStringToObject(response, "result", "success");
    cJSON_AddStringToObject(response, "message", "添加用户成功");
}

// 删除用户
void delete_user(cJSON *response, cJSON *json) {
    // 获取data对象
    cJSON *data_json = cJSON_GetObjectItem(json, "data");
    if (!data_json || !cJSON_IsObject(data_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少data对象");
        return;
    }
    
    // 从data对象中获取要删除的用户ID列表
    cJSON *user_ids_json = cJSON_GetObjectItem(data_json, "userIds");
    if (!user_ids_json || !cJSON_IsArray(user_ids_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少用户ID列表");
        return;
    }
    
    // 读取所有用户
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件");
        return;
    }
    
    // 读取所有用户到内存
    char users[100][256]; // 假设最多100个用户，每行最多256字符
    int user_count = 0;
    char usernames[100][32]; // 存储用户名，用于匹配
    
    char line[256];
    while (fgets(line, sizeof(line), passwd_file) != NULL && user_count < 100) {
        strcpy(users[user_count], line);
        
        // 提取用户名
        char *separator = strchr(users[user_count], ':');
        if (separator != NULL) {
            int username_len = separator - users[user_count];
            strncpy(usernames[user_count], users[user_count], username_len);
            usernames[user_count][username_len] = '\0';
        } else {
            // 如果行格式不正确，跳过
            continue;
        }
        
        user_count++;
    }
    fclose(passwd_file);
    
    // 标记要删除的用户
    int delete_flags[100] = {0}; // 0表示保留，1表示删除
    int delete_count = 0;
    
    // 遍历用户ID列表
    int array_size = cJSON_GetArraySize(user_ids_json);
    for (int i = 0; i < array_size; i++) {
        cJSON *id_json = cJSON_GetArrayItem(user_ids_json, i);
        if (cJSON_IsNumber(id_json)) {
            int id = id_json->valueint;
            if (id > 0 && id <= user_count) {
                // 检查是否为admin用户（不允许删除）
                if (strcmp(usernames[id-1], "admin") == 0) {
                    continue; // 跳过admin用户
                }
                delete_flags[id-1] = 1;
                delete_count++;
            }
        }
    }
    
    if (delete_count == 0) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "没有有效的用户被删除");
        return;
    }
    
    // 重写密码文件
    passwd_file = fopen(PASSWD_FILE, "w");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件进行写入");
        return;
    }
    
    // 记录被删除的用户名用于审计日志
    char deleted_users[512] = "";
    int first = 1;
    
    for (int i = 0; i < user_count; i++) {
        if (!delete_flags[i]) {
            fputs(users[i], passwd_file);
        } else {
            // 记录被删除的用户名
            if (!first) {
                strcat(deleted_users, ", ");
            }
            strcat(deleted_users, usernames[i]);
            first = 0;
        }
    }
    
    fclose(passwd_file);
    
    // // 记录审计日志
    // char *client_ip = get_client_ip();
    // char audit_content[512];
    // snprintf(audit_content, sizeof(audit_content), "删除用户：%s", deleted_users);
    // write_audit_log("user_management", "success", "admin", client_ip, audit_content, "user_management_system");
    
    cJSON_AddStringToObject(response, "result", "success");
    char message[64];
    snprintf(message, sizeof(message), "成功删除%d个用户", delete_count);
    cJSON_AddStringToObject(response, "message", message);
}

// 重置密码
void reset_password(cJSON *response, cJSON *json) {
    // 获取data对象
    cJSON *data_json = cJSON_GetObjectItem(json, "data");
    if (!data_json || !cJSON_IsObject(data_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少data对象");
        return;
    }
    
    // 从data对象中获取用户ID
    cJSON *id_json = cJSON_GetObjectItem(data_json, "id");
    // 从data对象中获取旧密码
    cJSON *oldPassword_json = cJSON_GetObjectItem(data_json, "oldPassword");
    // 从data对象中获取新密码
    cJSON *newPassword_json = cJSON_GetObjectItem(data_json, "newPassword");
    
    // 验证必要字段
    if (!id_json || !cJSON_IsNumber(id_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少用户ID");
        return;
    }
    
    if (!oldPassword_json || !cJSON_IsString(oldPassword_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少原密码");
        return;
    }
    
    if (!newPassword_json || !cJSON_IsString(newPassword_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少新密码");
        return;
    }
    
    int id = id_json->valueint;
    char *old_password = oldPassword_json->valuestring;
    char *new_password = newPassword_json->valuestring;
    
    // 读取所有用户
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件");
        return;
    }
    
    // 读取所有用户到内存
    char users[100][256]; // 假设最多100个用户，每行最多256字符
    int user_count = 0;
    
    char line[256];
    while (fgets(line, sizeof(line), passwd_file) != NULL && user_count < 100) {
        strcpy(users[user_count], line);
        user_count++;
    }
    fclose(passwd_file);
    
    // 检查ID是否有效
    if (id <= 0 || id > user_count) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无效的用户ID");
        return;
    }
    
    // 解析要重置密码的用户行
    char *user_line = users[id-1];
    char *username = user_line;
    char *password = NULL;
    char *role = NULL;
    char *last_login = NULL;
    char *status = NULL;
    char *locked = NULL;
    
    // 查找用户名和密码分隔符
    char *separator = strchr(user_line, ':');
    if (separator != NULL) {
        *separator = '\0';
        password = separator + 1;
        
        // 查找密码和角色的分隔符
        separator = strchr(password, ':');
        if (separator != NULL) {
            *separator = '\0';
            role = separator + 1;
            
            // 查找角色和最后登录时间的分隔符
            separator = strchr(role, ':');
            if (separator != NULL) {
                *separator = '\0';
                last_login = separator + 1;
                
                // 查找最后登录时间和状态的分隔符
                separator = strchr(last_login, ':');
                if (separator != NULL) {
                    *separator = '\0';
                    status = separator + 1;
                    
                    // 查找状态和锁定状态的分隔符
                    separator = strchr(status, ':');
                    if (separator != NULL) {
                        *separator = '\0';
                        locked = separator + 1;
                    }
                }
            }
        }
    }
    
    // 检查是否为admin用户（不允许重置密码）
    if (strcmp(username, "admin") == 0) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "不允许重置admin用户密码");
        return;
    }
    
    // 验证旧密码是否正确
    if (password == NULL || strcmp(password, old_password) != 0) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "原密码不正确");
        return;
    }
    
    // 重置密码为用户指定的新密码
    // 修复：避免读写同一缓冲区导致行被破坏；清理字段中的换行
    char old_username[32] = {0};
    char old_role[32] = {0};
    char old_last_login[32] = {0};
    char old_status[16] = {0};
    char old_locked[32] = {0};

    if (username) strncpy(old_username, username, sizeof(old_username) - 1);
    if (role) strncpy(old_role, role, sizeof(old_role) - 1);
    if (last_login) strncpy(old_last_login, last_login, sizeof(old_last_login) - 1);
    if (status) strncpy(old_status, status, sizeof(old_status) - 1);
    if (locked) strncpy(old_locked, locked, sizeof(old_locked) - 1);

    // 去除可能的行尾换行符（\n/\r）
    char *fields_to_trim[] = { old_username, old_role, old_last_login, old_status, old_locked };
    for (int t = 0; t < 5; t++) {
        size_t L = strlen(fields_to_trim[t]);
        while (L > 0 && (fields_to_trim[t][L - 1] == '\n' || fields_to_trim[t][L - 1] == '\r')) {
            fields_to_trim[t][--L] = '\0';
        }
    }

    // 使用临时缓冲区拼接新行，避免源/目标重叠
    char new_line[256];
    snprintf(new_line, sizeof(new_line), "%s:%s:%s:%s:%s:%s",
             old_username, new_password, old_role, old_last_login, old_status, old_locked);

    // 覆盖写回该用户的行
    strncpy(users[id-1], new_line, sizeof(users[id-1]) - 1);
    users[id-1][sizeof(users[id-1]) - 1] = '\0';
    
    // 重写密码文件
    passwd_file = fopen(PASSWD_FILE, "w");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件进行写入");
        return;
    }
    
    for (int i = 0; i < user_count; i++) {
        fputs(users[i], passwd_file);
        if (strchr(users[i], '\n') == NULL) {
            fputc('\n', passwd_file); // 确保每行以换行符结束
        }
    }
    
    fclose(passwd_file);
    
    // 记录审计日志
    // char *client_ip = get_client_ip();
    // char audit_content[256];
    // snprintf(audit_content, sizeof(audit_content), "重置用户密码：%s", old_username);
    // write_audit_log("user_management", "success", "admin", client_ip, audit_content, "user_management_system");
    
    cJSON_AddStringToObject(response, "result", "success");
    cJSON_AddStringToObject(response, "message", "重置密码成功");
}

// 编辑用户
void edit_user(cJSON *response, cJSON *json) {
    // 获取data对象
    cJSON *data_json = cJSON_GetObjectItem(json, "data");
    if (!data_json || !cJSON_IsObject(data_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少data对象");
        return;
    }
    
    // 从data对象中获取用户信息
    cJSON *id_json = cJSON_GetObjectItem(data_json, "id");
    cJSON *username_json = cJSON_GetObjectItem(data_json, "username");
    cJSON *role_json = cJSON_GetObjectItem(data_json, "role");
    
    // 验证必要字段
    if (!id_json || !cJSON_IsNumber(id_json) ||
        !username_json || !cJSON_IsString(username_json) ||
        !role_json || !cJSON_IsString(role_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少必要的用户信息");
        return;
    }
    
    int id = id_json->valueint;
    char *new_username = username_json->valuestring;
    char *new_role = role_json->valuestring;
    
    // 读取所有用户
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件");
        return;
    }
    
    // 读取所有用户到内存
    char users[100][256]; // 假设最多100个用户，每行最多256字符
    int user_count = 0;
    
    char line[256];
    while (fgets(line, sizeof(line), passwd_file) != NULL && user_count < 100) {
        strcpy(users[user_count], line);
        user_count++;
    }
    fclose(passwd_file);
    
    // 检查ID是否有效
    if (id <= 0 || id > user_count) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无效的用户ID");
        return;
    }
    
    // 解析要编辑的用户行
    char *user_line = users[id-1];
    char *username = user_line;
    char *password = NULL;
    char *role = NULL;
    char *last_login = NULL;
    char *status = NULL;
    char *locked = NULL;
    
    // 查找用户名和密码分隔符
    char *separator = strchr(user_line, ':');
    if (separator != NULL) {
        *separator = '\0';
        password = separator + 1;
        
        // 查找密码和角色的分隔符
        separator = strchr(password, ':');
        if (separator != NULL) {
            *separator = '\0';
            role = separator + 1;
            
            // 查找角色和最后登录时间的分隔符
            separator = strchr(role, ':');
            if (separator != NULL) {
                *separator = '\0';
                last_login = separator + 1;
                
                // 查找最后登录时间和状态的分隔符
                separator = strchr(last_login, ':');
                if (separator != NULL) {
                    *separator = '\0';
                    status = separator + 1;
                    
                    // 查找状态和锁定状态的分隔符
                    separator = strchr(status, ':');
                    if (separator != NULL) {
                        *separator = '\0';
                        locked = separator + 1;
                    }
                }
            }
        }
    }
    
    // 检查是否为admin用户（不允许编辑）
    if (strcmp(username, "admin") == 0) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "不允许编辑admin用户");
        return;
    }
    
    // 检查新用户名是否与其他用户冲突
    for (int i = 0; i < user_count; i++) {
        if (i == id-1) continue; // 跳过当前用户
        
        char *curr_username = users[i];
        char *curr_separator = strchr(curr_username, ':');
        if (curr_separator != NULL) {
            *curr_separator = '\0';
            if (strcmp(curr_username, new_username) == 0) {
                cJSON_AddStringToObject(response, "result", "error");
                cJSON_AddStringToObject(response, "message", "用户名已存在");
                return;
            }
            *curr_separator = ':'; // 恢复分隔符
        }
    }
    
    // 更新用户信息
    // 修复：避免读写同一缓冲区导致行被破坏；增加角色白名单校验；清理字段中的换行
    if (strcmp(new_role, "admin") != 0 && strcmp(new_role, "auditor") != 0 && strcmp(new_role, "operator") != 0) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无效的角色");
        return;
    }

    char old_password[64] = {0};
    char old_last_login[32] = {0};
    char old_status[16] = {0};
    char old_locked[32] = {0};

    if (password) strncpy(old_password, password, sizeof(old_password) - 1);
    if (last_login) strncpy(old_last_login, last_login, sizeof(old_last_login) - 1);
    if (status) strncpy(old_status, status, sizeof(old_status) - 1);
    if (locked) strncpy(old_locked, locked, sizeof(old_locked) - 1);

    // 去除可能的行尾换行符（\n/\r）
    char *fields_to_trim[] = { old_password, old_last_login, old_status, old_locked };
    for (int t = 0; t < 4; t++) {
        size_t L = strlen(fields_to_trim[t]);
        while (L > 0 && (fields_to_trim[t][L - 1] == '\n' || fields_to_trim[t][L - 1] == '\r')) {
            fields_to_trim[t][--L] = '\0';
        }
    }

    // 使用临时缓冲区拼接新行，避免源/目标重叠
    char new_line[256];
    snprintf(new_line, sizeof(new_line), "%s:%s:%s:%s:%s:%s",
             new_username, old_password, new_role, old_last_login, old_status, old_locked);

    // 覆盖写回该用户的行
    strncpy(users[id-1], new_line, sizeof(users[id-1]) - 1);
    users[id-1][sizeof(users[id-1]) - 1] = '\0';
    
    // 重写密码文件
    passwd_file = fopen(PASSWD_FILE, "w");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件进行写入");
        return;
    }
    
    for (int i = 0; i < user_count; i++) {
        fputs(users[i], passwd_file);
        if (strchr(users[i], '\n') == NULL) {
            fputc('\n', passwd_file); // 确保每行以换行符结束
        }
    }
    
    fclose(passwd_file);
    
    // // 记录审计日志
    // char *client_ip = get_client_ip();
    // char audit_content[256];
    // snprintf(audit_content, sizeof(audit_content), "编辑用户：%s (角色：%s)", new_username, new_role);
    // write_audit_log("user_management", "success", "admin", client_ip, audit_content, "user_management_system");
    
    cJSON_AddStringToObject(response, "result", "success");
    cJSON_AddStringToObject(response, "message", "编辑用户成功");
}

// 获取用户列表}

// 启用用户
void enable_user(cJSON *response, cJSON *json) {
    // 获取data对象
    cJSON *data_json = cJSON_GetObjectItem(json, "data");
    if (!data_json || !cJSON_IsObject(data_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少data对象");
        return;
    }
    
    // 从data对象中获取用户ID数组
    cJSON *userIds_json = cJSON_GetObjectItem(data_json, "userIds");
    
    // 验证必要字段
    if (!userIds_json || !cJSON_IsArray(userIds_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少用户ID数组");
        return;
    }
    
    int userIds_count = cJSON_GetArraySize(userIds_json);
    if (userIds_count == 0) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "用户ID数组为空");
        return;
    }
    
    // 读取所有用户
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件");
        return;
    }
    
    // 读取所有用户到内存
    char users[100][256]; // 假设最多100个用户，每行最多256字符
    int user_count = 0;
    
    char line[256];
    while (fgets(line, sizeof(line), passwd_file) != NULL && user_count < 100) {
        strcpy(users[user_count], line);
        user_count++;
    }
    fclose(passwd_file);
    
    // 处理每个要启用的用户ID
    int enabled_count = 0;
    for (int i = 0; i < userIds_count; i++) {
        cJSON *userId_json = cJSON_GetArrayItem(userIds_json, i);
        if (!cJSON_IsNumber(userId_json)) {
            continue;
        }
        
        int userId = userId_json->valueint;
        
        // 检查ID是否有效
        if (userId <= 0 || userId > user_count) {
            continue;
        }
        
        // 解析用户行
        char *user_line = users[userId-1];
        char temp_line[256];
        strcpy(temp_line, user_line);
        
        char *username = temp_line;
        char *password = NULL;
        char *role = NULL;
        char *last_login = NULL;
        char *status = NULL;
        char *locked = NULL;
        
        // 解析字段
        char *separator = strchr(temp_line, ':');
        if (separator != NULL) {
            *separator = '\0';
            password = separator + 1;
            
            separator = strchr(password, ':');
            if (separator != NULL) {
                *separator = '\0';
                role = separator + 1;
                
                separator = strchr(role, ':');
                if (separator != NULL) {
                    *separator = '\0';
                    last_login = separator + 1;
                    
                    separator = strchr(last_login, ':');
                    if (separator != NULL) {
                        *separator = '\0';
                        status = separator + 1;
                        
                        separator = strchr(status, ':');
                        if (separator != NULL) {
                            *separator = '\0';
                            locked = separator + 1;
                        }
                    }
                }
            }
        }
        
        // 检查是否为admin用户（不允许禁用）
        if (strcmp(username, "admin") == 0) {
            continue;
        }
        
        // 清理字段中的换行符
        if (locked) {
            size_t len = strlen(locked);
            while (len > 0 && (locked[len-1] == '\n' || locked[len-1] == '\r')) {
                locked[--len] = '\0';
            }
        }
        
        // 构建新的用户行，将状态设置为enabled
        char new_line[256];
        snprintf(new_line, sizeof(new_line), "%s:%s:%s:%s:enabled:%s\n",
                 username, password, role, last_login, locked ? locked : "normal");
        
        // 更新用户行
        strcpy(users[userId-1], new_line);
        enabled_count++;
    }
    
    if (enabled_count == 0) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "没有有效的用户被启用");
        return;
    }
    
    // 重写密码文件
    passwd_file = fopen(PASSWD_FILE, "w");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件进行写入");
        return;
    }
    
    for (int i = 0; i < user_count; i++) {
        fputs(users[i], passwd_file);
    }
    
    fclose(passwd_file);
    
    // // 记录审计日志
    // char *client_ip = get_client_ip();
    // char audit_content[256];
    // snprintf(audit_content, sizeof(audit_content), "启用用户：成功启用 %d 个用户", enabled_count);
    // write_audit_log("user_management", "success", "admin", client_ip, audit_content, "user_management_system");
    
    cJSON_AddStringToObject(response, "result", "success");
    char success_msg[256];
    snprintf(success_msg, sizeof(success_msg), "成功启用 %d 个用户", enabled_count);
    cJSON_AddStringToObject(response, "message", success_msg);
}



// 禁用用户
void disable_user(cJSON *response, cJSON *json) {
    // 获取data对象
    cJSON *data_json = cJSON_GetObjectItem(json, "data");
    if (!data_json || !cJSON_IsObject(data_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少data对象");
        return;
    }
    
    // 从data对象中获取用户ID数组
    cJSON *userIds_json = cJSON_GetObjectItem(data_json, "userIds");
    
    // 验证必要字段
    if (!userIds_json || !cJSON_IsArray(userIds_json)) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少用户ID数组");
        return;
    }
    
    int userIds_count = cJSON_GetArraySize(userIds_json);
    if (userIds_count == 0) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "用户ID数组为空");
        return;
    }
    
    // 读取所有用户
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件");
        return;
    }
    
    // 读取所有用户到内存
    char users[100][256]; // 假设最多100个用户，每行最多256字符
    int user_count = 0;
    
    char line[256];
    while (fgets(line, sizeof(line), passwd_file) != NULL && user_count < 100) {
        strcpy(users[user_count], line);
        user_count++;
    }
    fclose(passwd_file);
    
    // 处理每个用户ID
    for (int i = 0; i < userIds_count; i++) {
        cJSON *userId_json = cJSON_GetArrayItem(userIds_json, i);
        if (!userId_json || !cJSON_IsNumber(userId_json)) {
            continue;
        }
        
        int id = userId_json->valueint;
        
        // 检查ID是否有效
        if (id <= 0 || id > user_count) {
            continue;
        }
        
        // 解析用户行
        char *user_line = users[id-1];
        char *username = user_line;
        char *password = NULL;
        char *role = NULL;
        char *last_login = NULL;
        char *status = NULL;
        char *locked = NULL;
        
        // 查找用户名和密码分隔符
        char *separator = strchr(user_line, ':');
        if (separator != NULL) {
            *separator = '\0';
            password = separator + 1;
            
            // 查找密码和角色的分隔符
            separator = strchr(password, ':');
            if (separator != NULL) {
                *separator = '\0';
                role = separator + 1;
                
                // 查找角色和最后登录时间的分隔符
                separator = strchr(role, ':');
                if (separator != NULL) {
                    *separator = '\0';
                    last_login = separator + 1;
                    
                    // 查找最后登录时间和状态的分隔符
                    separator = strchr(last_login, ':');
                    if (separator != NULL) {
                        *separator = '\0';
                        status = separator + 1;
                        
                        // 查找状态和锁定状态的分隔符
                        separator = strchr(status, ':');
                        if (separator != NULL) {
                            *separator = '\0';
                            locked = separator + 1;
                        }
                    }
                }
            }
        }
        
        // 检查是否为admin用户（不允许禁用）
        if (strcmp(username, "admin") == 0) {
            continue;
        }
        
        // 禁用用户（设置status为disabled）
        char old_username[32] = {0};
        char old_password[64] = {0};
        char old_role[32] = {0};
        char old_last_login[32] = {0};
        char old_locked[32] = {0};

        if (username) strncpy(old_username, username, sizeof(old_username) - 1);
        if (password) strncpy(old_password, password, sizeof(old_password) - 1);
        if (role) strncpy(old_role, role, sizeof(old_role) - 1);
        if (last_login) strncpy(old_last_login, last_login, sizeof(old_last_login) - 1);
        if (locked) strncpy(old_locked, locked, sizeof(old_locked) - 1);

        // 去除可能的行尾换行符（\n/\r）
        char *fields_to_trim[] = { old_username, old_password, old_role, old_last_login, old_locked };
        for (int t = 0; t < 5; t++) {
            size_t L = strlen(fields_to_trim[t]);
            while (L > 0 && (fields_to_trim[t][L - 1] == '\n' || fields_to_trim[t][L - 1] == '\r')) {
                fields_to_trim[t][--L] = '\0';
            }
        }

        // 使用临时缓冲区拼接新行，设置状态为disabled
        char new_line[256];
        snprintf(new_line, sizeof(new_line), "%s:%s:%s:%s:%s:%s",
                 old_username, old_password, old_role, old_last_login, "disabled", old_locked);

        // 覆盖写回该用户的行
        strncpy(users[id-1], new_line, sizeof(users[id-1]) - 1);
        users[id-1][sizeof(users[id-1]) - 1] = '\0';
    }
    
    // 重写密码文件
    passwd_file = fopen(PASSWD_FILE, "w");
    if (passwd_file == NULL) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法打开密码文件进行写入");
        return;
    }
    
    for (int i = 0; i < user_count; i++) {
        fputs(users[i], passwd_file);
        if (strchr(users[i], '\n') == NULL) {
            fputc('\n', passwd_file); // 确保每行以换行符结束
        }
    }
    
    fclose(passwd_file);
    
    // 记录审计日志
    // char *client_ip = get_client_ip();
    // char audit_content[256];
    // snprintf(audit_content, sizeof(audit_content), "禁用用户：成功禁用 %d 个用户", userIds_count);
    // write_audit_log("user_management", "success", "admin", client_ip, audit_content, "user_management_system");
    
    cJSON_AddStringToObject(response, "result", "success");
    cJSON_AddStringToObject(response, "message", "禁用用户成功");
}

void get_user_list(cJSON *response) {
    // 创建用户数组
    cJSON *users_array = cJSON_CreateArray();
    
    // 尝试从密码文件读取用户
    FILE *passwd_file = fopen(PASSWD_FILE, "r");
    if (passwd_file != NULL) {
        char line[256];
        int id = 1; // 从1开始
        
        // 修改get_user_list函数中解析用户信息的部分
        while (fgets(line, sizeof(line), passwd_file) != NULL)
        {
            // 去除行尾的换行符
            size_t len = strlen(line);  
            if (len > 0 && line[len - 1] == '\n') line[len - 1] = '\0';
            if (len > 1 && line[len - 2] == '\r') line[len - 2] = '\0';
            
            // 跳过空行
            if (strlen(line) == 0) continue;
            
            // 解析用户信息
            char *file_username = line;
            char *file_password = NULL;
            char *file_role = NULL;
            char *last_login = "never";
            char *status = "enabled";
             char *locked = "normal";
            
            // 查找用户名和密码分隔符
            char *separator = strchr(line, ':');
            if (separator != NULL)
            {
                *separator = '\0';
                file_password = separator + 1;
                
                // 查找密码和角色的分隔符
                separator = strchr(file_password, ':');
                if (separator != NULL)
                {
                    *separator = '\0';
                    file_role = separator + 1;
                    
                    // 查找角色和最后登录时间的分隔符
                    separator = strchr(file_role, ':');
                    if (separator != NULL)
                    {
                        *separator = '\0';
                        last_login = separator + 1;
                        
                        // 查找最后登录时间和状态的分隔符
                        separator = strchr(last_login, ':');
                        if (separator != NULL)
                        {
                            *separator = '\0';
                            status = separator + 1;
                            
                            // 查找状态和锁定状态的分隔符
                            separator = strchr(status, ':');
                            if (separator != NULL)
                            {
                                *separator = '\0';
                                locked = separator + 1;
                            }
                        }
                    }
                }
            }
            
            // 去除各字段前后可能的空格
            while (*file_role == ' ' || *file_role == '\t')
                file_role++;
            char *role_end = file_role + strlen(file_role) - 1;
            while (role_end > file_role && (*role_end == ' ' || *role_end == '\t'))
                *role_end-- = '\0';
                
            // 创建用户对象并添加到数组
            cJSON *user = cJSON_CreateObject();
            cJSON_AddNumberToObject(user, "id", id++);
            cJSON_AddStringToObject(user, "username", file_username);
            cJSON_AddStringToObject(user, "role", file_role);  // 角色已经是中文
            
            // 解析登录时间
            char local_formatted_time[64] = "never";
    if (strcmp(last_login, "never") != 0 && strcmp(last_login, "从未登录") != 0) {
                // 尝试将时间戳转换为格式化时间
                char *endptr;
                long long timestamp = strtoll(last_login, &endptr, 10);
                
                // 获取当前系统时间作为参考
                time_t current_time = time(NULL);
                
                // 如果成功解析为时间戳且时间戳合理
                if (*endptr == '\0' && timestamp > 0 && timestamp < 9999999999LL) {
                    time_t login_time = (time_t)timestamp;
                    
                    // 设置环境变量TZ为Asia/Shanghai
                    putenv("TZ=Asia/Shanghai");
                    tzset(); // 重新加载时区信息
                    
                    // 获取中国时区的时间
                    struct tm *tm_info = localtime(&login_time);
                    strftime(local_formatted_time, sizeof(local_formatted_time), "%Y-%m-%d %H:%M:%S", tm_info);
                    
                    // 重置时区为系统默认
                    putenv("TZ=");
                    tzset();
                    
                    // 检查时间戳是否在未来（保留逻辑但删除调试信息）
                    if (timestamp > current_time) {
                        // 时间戳在未来，但不打印警告
                    }
                } else {
                    // 时间戳解析失败或值异常，直接使用原始字符串
                    strncpy(local_formatted_time, last_login, sizeof(local_formatted_time) - 1);
                    local_formatted_time[sizeof(local_formatted_time) - 1] = '\0';
                }
            }
            
            cJSON_AddStringToObject(user, "lastLogin", local_formatted_time);  // 使用中国时区格式化后的时间
            cJSON_AddStringToObject(user, "status", status);  // 状态已经是中文
            cJSON_AddStringToObject(user, "locked", locked);  // 锁定状态已经是中文
            
            // 添加editable属性（admin123用户不可编辑）
            if (strcmp(file_username,  "admin") == 0) {
                cJSON_AddBoolToObject(user, "editable", 0);
            } else {
                cJSON_AddBoolToObject(user, "editable", 1);
            }
            
            cJSON_AddItemToArray(users_array, user);
        }
        
        fclose(passwd_file);
    } else {
        add_debug_info("无法打开密码文件");
    }
    
    // 创建data对象并添加用户数组
    cJSON *data = cJSON_CreateObject();
    cJSON_AddItemToObject(data, "users", users_array);
    
    // 添加响应信息
    cJSON_AddStringToObject(response, "result", "success");
    cJSON_AddStringToObject(response, "message", "获取用户列表成功");
    cJSON_AddItemToObject(response, "data", data);
}

int main() {
    // 初始化调试信息
    debug_info.count = 0;
    add_debug_info("CGI程序开始执行");
    
    // 发送HTTP头
    send_http_header("application/json");
    
    // 读取POST数据
    char *post_data = read_post_data();
    if (post_data == NULL) {
        // 创建错误响应
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无法读取POST数据");
        
        // 添加调试信息
        cJSON *debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++) {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug_info", debug_array);
        
        char *response_str = cJSON_Print(response);
        printf("%s", response_str);
        
        cJSON_Delete(response);
        free(response_str);
        return 0;
    }
    
    add_debug_info("解析JSON数据");
    cJSON *json = cJSON_Parse(post_data);
    if (json == NULL) {
        // 创建错误响应
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "无效的JSON数据");
        
        // 添加调试信息
        cJSON *debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++) {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug_info", debug_array);
        
        char *response_str = cJSON_Print(response);
        printf("%s", response_str);
        
        free(post_data);
        cJSON_Delete(response);
        free(response_str);
        return 0;
    }
    
    // 获取command字段
    cJSON *command_json = cJSON_GetObjectItem(json, "command");
    if (command_json == NULL || !cJSON_IsString(command_json)) {
        // 创建错误响应
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "缺少command字段");
        
        // 添加调试信息
        cJSON *debug_array = cJSON_CreateArray();
        for (int i = 0; i < debug_info.count; i++) {
            cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
        }
        cJSON_AddItemToObject(response, "debug_info", debug_array);
        
        char *response_str = cJSON_Print(response);
        printf("%s", response_str);
        
        cJSON_Delete(json);
        cJSON_Delete(response);
        free(response_str);
        free(post_data);
        return 0;
    }
    
    // 根据command类型处理不同的请求
    char *command = command_json->valuestring;
    add_debug_info("处理command类型");
    
    // 创建响应对象
    cJSON *response = cJSON_CreateObject();
    
    if (strcmp(command, "getUserList") == 0) {
        // 处理获取用户列表请求
        add_debug_info("处理获取用户列表请求");
        get_user_list(response);
    } else if (strcmp(command, "addUser") == 0) {
        // 处理添加用户请求
        add_debug_info("处理添加用户请求");
        add_user(response, json);
    } else if (strcmp(command, "deleteUser") == 0) {
        // 处理删除用户请求
        add_debug_info("处理删除用户请求");
        delete_user(response, json);
    } else if (strcmp(command, "editUser") == 0) {
        // 处理编辑用户请求
        add_debug_info("处理编辑用户请求");
        edit_user(response, json);
    } else if (strcmp(command, "resetPassword") == 0) {
        // 处理重置密码请求
        add_debug_info("处理重置密码请求");
        reset_password(response, json);
    } else if (strcmp(command, "enableUser") == 0) {
        // 处理启用用户请求
        add_debug_info("处理启用用户请求");
        enable_user(response, json);
    } else if (strcmp(command, "disableUser") == 0) {
        // 处理禁用用户请求
        add_debug_info("处理禁用用户请求");
        disable_user(response, json);
    } else {
        // 未知命令
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "未知的命令");
    }
    
    // 添加调试信息
    cJSON *debug_array = cJSON_CreateArray();
    for (int i = 0; i < debug_info.count; i++) {
        cJSON_AddItemToArray(debug_array, cJSON_CreateString(debug_info.messages[i]));
    }
    cJSON_AddItemToObject(response, "debug_info", debug_array);
    
    // 输出响应
    char *response_str = cJSON_Print(response);
    printf("%s", response_str);
    
    // 清理资源
    cJSON_Delete(json);
    cJSON_Delete(response);
    free(response_str);
    free(post_data);
    
    return 0;
}
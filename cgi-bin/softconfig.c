#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include "cJSON.h"

#define MAX_BUFFER_SIZE 4096
#define CONFIG_DIR "/var/www/goahead/cgi-bin"
#define goahead_BACKUP_DIR "/home/back/goahead"
#define MOUNT_POINT "/mnt/usb/sda"
#define goahead_DIR "/var/www/goahead"
#define ALERT_DATA_FILE "/var/local/alert_data.txt"
#define AUDIT_LOG_FILE "/var/log/crsc/log.txt"
#define PASSWD_FILE "/var/local/passwd.txt"
#define DEBUG_LOG(fmt, ...) fprintf(stderr, "Debug: " fmt "\n", ##__VA_ARGS__)
#define ERROR_LOG(fmt, ...) fprintf(stderr, "Error: " fmt "\n", ##__VA_ARGS__)

// 函数声明
int check_usb_mounted();
cJSON* list_directory(const char *path);
int copy_directory(const char *src, const char *dst);
int import_config(const char *source_path);
int import_master_config(const char *source_path);  // 新增主配置文件导入函数
int export_config(const char *target_path);
int export_master_config(const char *target_path);  // 新增主配置文件导出函数
int factory_reset();  // 新增恢复出厂设置函数
int clear_alert_file();  // 清空告警文件
int clear_log_files();   // 清空日志文件
int init_passwd_file();  // 初始化用户密码文件
int validate_json_file(const char *file_path);  // 验证JSON文件格式
void send_json_response(cJSON *response);

int main() {
    char *content_length_str = getenv("CONTENT_LENGTH");
    int content_length = 0;
    
    if (content_length_str) {
        content_length = atoi(content_length_str);
    }
    
    // 设置HTTP头
    printf("Content-Type: application/json\r\n\r\n");
    
    if (content_length <= 0) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "Invalid request");
        send_json_response(response);
        return 1;
    }
    
    // 读取POST数据
    char *post_data = malloc(content_length + 1);
    if (!post_data) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "Memory allocation failed");
        send_json_response(response);
        return 1;
    }
    
    fread(post_data, 1, content_length, stdin);
    post_data[content_length] = '\0';
    
    // 解析JSON请求
    cJSON *request = cJSON_Parse(post_data);
    free(post_data);
    
    if (!request) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "Invalid JSON");
        send_json_response(response);
        return 1;
    }
    
    cJSON *action_obj = cJSON_GetObjectItem(request, "action");
    if (!action_obj) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "No action specified");
        send_json_response(response);
        cJSON_Delete(request);
        return 1;
    }
    
    char *action = action_obj->valuestring;
    cJSON *response = NULL;
    
    if (strcmp(action, "check_usb") == 0) {
        int usb_mounted = check_usb_mounted();
        response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "success");
        cJSON_AddBoolToObject(response, "usb_mounted", usb_mounted);
        
    } else if (strcmp(action, "list_files") == 0) {
        cJSON *path_obj = cJSON_GetObjectItem(request, "path");
        if (!path_obj) {
            response = cJSON_CreateObject();
            cJSON_AddStringToObject(response, "result", "error");
            cJSON_AddStringToObject(response, "message", "No path specified");
        } else {
            response = list_directory(path_obj->valuestring);
        }
        
    } else if (strcmp(action, "import") == 0) {
        cJSON *source_path_obj = cJSON_GetObjectItem(request, "source_path");
        if (!source_path_obj) {
            response = cJSON_CreateObject();
            cJSON_AddStringToObject(response, "result", "error");
            cJSON_AddStringToObject(response, "message", "No source path specified");
        } else {
            int result = import_master_config(source_path_obj->valuestring);
			
			
            response = cJSON_CreateObject();
            if (result == 0) {
				DEBUG_LOG("result11 =%d \n",result);
                cJSON_AddStringToObject(response, "result", "success");
                cJSON_AddStringToObject(response, "message", "Master config import completed successfully");
            } else {
				DEBUG_LOG("result22 =%d \n",result);
                cJSON_AddStringToObject(response, "result", "error");
                cJSON_AddStringToObject(response, "message", "Master config import failed");
            }
        }
        
    } else if (strcmp(action, "export") == 0) {
        cJSON *target_path_obj = cJSON_GetObjectItem(request, "target_path");
        if (!target_path_obj) {
            response = cJSON_CreateObject();
            cJSON_AddStringToObject(response, "result", "error");
            cJSON_AddStringToObject(response, "message", "No target path specified");
        } else {
            int result = export_master_config(target_path_obj->valuestring);
			
			DEBUG_LOG("result=%d \n" , result) ;
            response = cJSON_CreateObject();
            if (result == 0) {
				 cJSON_AddStringToObject(response, "result", "success");
                cJSON_AddStringToObject(response, "message", "Master config export completed successfully");
            } else {
                cJSON_AddStringToObject(response, "result", "error");
                cJSON_AddStringToObject(response, "message", "Master config export failed");
            }
        }
        
    } else if (strcmp(action, "factory_reset") == 0) {  // 新增恢复出厂设置处理
        int result = factory_reset();
        response = cJSON_CreateObject();
        if (result == 0) {
            cJSON_AddStringToObject(response, "result", "success");
            cJSON_AddStringToObject(response, "message", "恢复出厂设置成功");
        } else {
            cJSON_AddStringToObject(response, "result", "error");
            cJSON_AddStringToObject(response, "message", "恢复出厂设置失败");
        }
        
    } else if (strcmp(action, "validate_json") == 0) {  // 新增JSON文件验证处理
        cJSON *file_path_obj = cJSON_GetObjectItem(request, "file_path");
        if (!file_path_obj) {
            response = cJSON_CreateObject();
            cJSON_AddStringToObject(response, "result", "error");
            cJSON_AddStringToObject(response, "message", "No file path specified");
        } else {
            int result = validate_json_file(file_path_obj->valuestring);
            response = cJSON_CreateObject();
            if (result == 0) {
                cJSON_AddStringToObject(response, "result", "success");
                cJSON_AddStringToObject(response, "message", "Valid JSON file");
            } else {
                cJSON_AddStringToObject(response, "result", "error");
                cJSON_AddStringToObject(response, "message", "Invalid JSON file or file not found");
            }
        }
        
    } else {
        response = cJSON_CreateObject();
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "Unknown action");
    }
    
    send_json_response(response);
    cJSON_Delete(request);
    return 0;
}

// 恢复出厂设置：将/home/back/目录下所有文件拷贝到/var/www/goahead/目录
int factory_reset() {
    DEBUG_LOG("开始恢复出厂设置");
    
    // 检查备份目录是否存在
    struct stat st;
    if (stat(goahead_BACKUP_DIR, &st) != 0 || !S_ISDIR(st.st_mode)) {
        ERROR_LOG("备份目录不存在: %s", goahead_BACKUP_DIR);
        return -1;
    }
    
    // 检查目标目录是否存在
    if (stat(goahead_DIR, &st) != 0 || !S_ISDIR(st.st_mode)) {
        ERROR_LOG("目标目录不存在: %s", goahead_DIR);
        return -1;
    }
    
    // 执行拷贝操作
    char command[MAX_BUFFER_SIZE * 2];
    snprintf(command, sizeof(command), "cp -rf \"%s\"/* \"%s\"/ 2>/dev/null", goahead_BACKUP_DIR, goahead_DIR);
    
    DEBUG_LOG("执行命令: %s", command);
    int result = system(command);
    
    if (result != 0) {
        ERROR_LOG("应用文件恢复失败，命令返回: %d", result);
        return -1;
    }
    
    DEBUG_LOG("应用文件恢复成功，开始处理数据文件");
    
    // 清空告警文件
    if (clear_alert_file() != 0) {
        ERROR_LOG("清空告警文件失败");
        // 不返回错误，继续执行其他操作
    }
    
    // 清空日志文件
    if (clear_log_files() != 0) {
        ERROR_LOG("清空日志文件失败");
        // 不返回错误，继续执行其他操作
    }
    
    // 初始化用户密码文件
    if (init_passwd_file() != 0) {
        ERROR_LOG("初始化用户密码文件失败");
        // 不返回错误，继续执行其他操作
    }
    
    // 恢复自启动配置
    DEBUG_LOG("开始恢复自启动配置");
    
    // 设置goahead/cgi-bin目录下所有文件为可执行
    result = system("chmod +x /var/www/goahead/cgi-bin/* 2>/dev/null");
    if (result != 0) {
        DEBUG_LOG("设置goahead/cgi-bin目录文件可执行权限失败，返回码: %d", result);
    } else {
        DEBUG_LOG("goahead/cgi-bin目录文件权限设置成功");
    }
    
    // // 设置rc_local_setup.sh为可执行
    // result = system("chmod +x /var/www/goahead/rc_local_setup.sh 2>/dev/null");
    // if (result != 0) {
    //     DEBUG_LOG("设置rc_local_setup.sh可执行权限失败，返回码: %d", result);
    // } else {
    //     DEBUG_LOG("rc_local_setup.sh权限设置成功");
    // }
    
    // // 执行rc_local_setup.sh恢复自启动配置
    // result = system("/var/www/goahead/rc_local_setup.sh 2>/dev/null");
    // if (result != 0) {
    //     DEBUG_LOG("执行rc_local_setup.sh失败，返回码: %d", result);
    // } else {
    //     DEBUG_LOG("rc_local_setup.sh执行成功");
    // }
    
    // // 重新加载systemd配置并启用rc-local服务
    // result = system("systemctl daemon-reload 2>/dev/null");
    // if (result != 0) {
    //     DEBUG_LOG("systemctl daemon-reload失败，返回码: %d", result);
    // }
    
    // result = system("systemctl enable rc-local 2>/dev/null");
    // if (result != 0) {
    //     DEBUG_LOG("systemctl enable rc-local失败，返回码: %d", result);
    // }
    
    DEBUG_LOG("恢复出厂设置完成");
    return 0;
}

// 检查U盘是否挂载
int check_usb_mounted() {
    struct stat st;
    // 检查挂载点是否存在且是目录
    if (stat(MOUNT_POINT, &st) != 0 || !S_ISDIR(st.st_mode)) {
        return 0;
    }
    
    // 检查/dev/sdb是否存在
   // if (access("/dev/sdb", F_OK) != 0) {
   //     return 0;
    //}
    
    // 简单的挂载检查：尝试列出目录内容
    DIR *dir = opendir(MOUNT_POINT);
    if (!dir) {
        return 0;
    }
    closedir(dir);
    
    return 1;
}

// 列出目录内容
cJSON* list_directory(const char *path) {
    cJSON *response = cJSON_CreateObject();
    DIR *dir = opendir(path);
    
    if (!dir) {
        cJSON_AddStringToObject(response, "result", "error");
        cJSON_AddStringToObject(response, "message", "Cannot open directory");
        return response;
    }
    
    cJSON *files_array = cJSON_CreateArray();
    struct dirent *entry;
    
    while ((entry = readdir(dir)) != NULL) {
        // 跳过 . 和 ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        
        cJSON *file_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(file_obj, "name", entry->d_name);
        
        // 构建完整路径
        char full_path[MAX_BUFFER_SIZE];
        snprintf(full_path, sizeof(full_path), "%s/%s", path, entry->d_name);
        cJSON_AddStringToObject(file_obj, "path", full_path);
        
        // 判断文件类型
        struct stat st;
        if (stat(full_path, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                cJSON_AddStringToObject(file_obj, "type", "directory");
            } else {
                cJSON_AddStringToObject(file_obj, "type", "file");
            }
        } else {
            cJSON_AddStringToObject(file_obj, "type", "unknown");
        }
        
        cJSON_AddItemToArray(files_array, file_obj);
    }
    
    closedir(dir);
    
    cJSON_AddStringToObject(response, "result", "success");
    cJSON_AddItemToObject(response, "files", files_array);
    
    return response;
}

// 导入配置：从U盘拷贝到备份目录
int import_config(const char *source_path) {
    DEBUG_LOG("开始导入配置，源路径: %s", source_path);
    
    // 验证JSON文件格式
    if (validate_json_file(source_path) != 0) {
        ERROR_LOG("导入失败：文件不是有效的JSON格式: %s", source_path);
        return -1;
    }
    
    // 确保备份目录存在
    mkdir(CONFIG_DIR, 0755);
    
    // 构建目标路径
    char target_path[MAX_BUFFER_SIZE];
    const char *basename = strrchr(source_path, '/');
    if (basename) {
        snprintf(target_path, sizeof(target_path), "%s%s", CONFIG_DIR, basename);
    } else {
        snprintf(target_path, sizeof(target_path), "%s/%s", CONFIG_DIR, source_path);
    }
    DEBUG_LOG("src :%s  target:%s \n" ,source_path,target_path);
	//return 0 ;
    return copy_directory(source_path, target_path);
}

// 导出配置：从备份目录拷贝到U盘
int export_config(const char *target_path) {
    // 构建源路径（备份目录）
    char source_path[MAX_BUFFER_SIZE];
    snprintf(source_path, sizeof(source_path), "%s", MOUNT_POINT);
    
    // 构建完整目标路径
    char full_target_path[MAX_BUFFER_SIZE];
    const char *basename = strrchr(CONFIG_DIR, '/');
    if (basename) {
        snprintf(full_target_path, sizeof(full_target_path), "%s", target_path);
    } else {
        snprintf(full_target_path, sizeof(full_target_path), "%s", target_path);
    }
        DEBUG_LOG("src :%s  target:%s \n" ,source_path,full_target_path);
  //  return copy_directory(source_path, full_target_path);
   return copy_directory(full_target_path , source_path);
}

// 递归拷贝目录
int copy_directory(const char *src, const char *dst) {
    char command[MAX_BUFFER_SIZE * 2];
    
    // 使用rsync进行拷贝（保留权限等属性）
   // snprintf(command, sizeof(command), "rsync -av \"%s\" \"%s\" 2>/dev/null", src, dst);
   //  snprintf(command, sizeof(command), "cp -r %s %s", src, dst);
    // 使用cp命令进行拷贝，-r表示递归，-f表示强制
    snprintf(command, sizeof(command), "cp -rf \"%s\" \"%s\" 2>/dev/null", src, dst);
    
    int result = system(command);
    return (result == 0) ? 0 : -1;
}

// 发送JSON响应
void send_json_response(cJSON *response) {
    char *json_str = cJSON_Print(response);
    if (json_str) {
        printf("%s", json_str);
		
		DEBUG_LOG("%s", json_str);
        free(json_str);
    }
    cJSON_Delete(response);
}

// 清空告警文件
int clear_alert_file() {
    DEBUG_LOG("开始清空告警文件: %s", ALERT_DATA_FILE);
    
    FILE *file = fopen(ALERT_DATA_FILE, "w");
    if (file == NULL) {
        DEBUG_LOG("告警文件不存在或无法打开，跳过清空操作: %s", ALERT_DATA_FILE);
        return 0;  // 文件不存在不算错误
    }
    
    fclose(file);
    DEBUG_LOG("告警文件清空成功: %s", ALERT_DATA_FILE);
    return 0;
}

// 清空日志文件
int clear_log_files() {
    DEBUG_LOG("开始清空日志文件");
    
    // 清空审计日志文件
    FILE *audit_file = fopen(AUDIT_LOG_FILE, "w");
    if (audit_file == NULL) {
        DEBUG_LOG("审计日志文件不存在或无法打开，跳过清空操作: %s", AUDIT_LOG_FILE);
    } else {
        fclose(audit_file);
        DEBUG_LOG("审计日志文件清空成功: %s", AUDIT_LOG_FILE);
    }
    
    // 清空其他常见日志文件
    const char *log_files[] = {
        "/var/www/goahead/cgi-bin/storage_config.log",
        "/var/www/goahead/cgi-bin/system_info.log", 
        "/var/www/goahead/cgi-bin/log.txt",
        "/var/log/crsc/cpu_alarm.txt",
        NULL
    };
    
    for (int i = 0; log_files[i] != NULL; i++) {
        FILE *file = fopen(log_files[i], "w");
        if (file == NULL) {
            DEBUG_LOG("日志文件不存在或无法打开，跳过清空操作: %s", log_files[i]);
        } else {
            fclose(file);
            DEBUG_LOG("日志文件清空成功: %s", log_files[i]);
        }
    }
    
    DEBUG_LOG("日志文件清空操作完成");
    return 0;
}

// 初始化用户密码文件
int init_passwd_file() {
    DEBUG_LOG("开始初始化用户密码文件: %s", PASSWD_FILE);
    
    FILE *file = fopen(PASSWD_FILE, "w");
    if (file == NULL) {
        ERROR_LOG("无法创建用户密码文件: %s", PASSWD_FILE);
        return -1;
    }
    
    // 创建三个默认账号
    // 格式：用户名:密码:角色:最后登录时间:状态:锁定状态
    fprintf(file, "admin:123456:admin:never:enabled:normal\n");
    fprintf(file, "operator:123456:operator:never:enabled:normal\n");
    fprintf(file, "aduitor:123456:auditor:never:enabled:normal\n");
    
    fclose(file);
    DEBUG_LOG("用户密码文件初始化成功，创建了3个默认账号: %s", PASSWD_FILE);
    return 0;
}

// 验证JSON文件格式
int validate_json_file(const char *file_path) {
    DEBUG_LOG("开始验证JSON文件: %s", file_path);
    
    // 检查文件是否存在
    struct stat st;
    if (stat(file_path, &st) != 0) {
        ERROR_LOG("文件不存在: %s", file_path);
        return -1;
    }
    
    // 检查文件扩展名
    const char *ext = strrchr(file_path, '.');
    if (!ext || strcasecmp(ext, ".json") != 0) {
        ERROR_LOG("文件不是JSON格式: %s", file_path);
        return -1;
    }
    
    // 读取文件内容
    FILE *file = fopen(file_path, "r");
    if (!file) {
        ERROR_LOG("无法打开文件: %s", file_path);
        return -1;
    }
    
    // 获取文件大小
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    if (file_size <= 0) {
        ERROR_LOG("文件为空或无法获取文件大小: %s", file_path);
        fclose(file);
        return -1;
    }
    
    // 分配内存读取文件内容
    char *content = malloc(file_size + 1);
    if (!content) {
        ERROR_LOG("内存分配失败");
        fclose(file);
        return -1;
    }
    
    size_t read_size = fread(content, 1, file_size, file);
    content[read_size] = '\0';
    fclose(file);
    
    // 使用cJSON解析验证JSON格式
    cJSON *json = cJSON_Parse(content);
    free(content);
    
    if (!json) {
        ERROR_LOG("JSON格式无效: %s", file_path);
        return -1;
    }
    
    cJSON_Delete(json);
    DEBUG_LOG("JSON文件验证成功: %s", file_path);
    return 0;
}

// 主配置文件导入函数
int import_master_config(const char *source_path) {
    DEBUG_LOG("开始导入主配置文件，源路径: %s", source_path);
    
    // 验证JSON文件格式
    if (validate_json_file(source_path) != 0) {
        ERROR_LOG("导入失败：文件不是有效的JSON格式: %s", source_path);
        return -1;
    }
    
    // 读取主配置文件内容
    FILE *file = fopen(source_path, "r");
    if (!file) {
        ERROR_LOG("无法打开主配置文件: %s", source_path);
        return -1;
    }
    
    // 获取文件大小
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    if (file_size <= 0) {
        ERROR_LOG("主配置文件为空: %s", source_path);
        fclose(file);
        return -1;
    }
    
    // 分配内存读取文件内容
    char *content = malloc(file_size + 1);
    if (!content) {
        ERROR_LOG("内存分配失败");
        fclose(file);
        return -1;
    }
    
    size_t read_size = fread(content, 1, file_size, file);
    content[read_size] = '\0';
    fclose(file);
    
    // 解析主配置JSON
    cJSON *master_json = cJSON_Parse(content);
    free(content);
    
    if (!master_json) {
        ERROR_LOG("主配置文件JSON格式无效: %s", source_path);
        return -1;
    }
    
    int success_count = 0;
    int total_count = 0;
    
    // 处理filter_rule配置
    cJSON *filter_rule = cJSON_GetObjectItem(master_json, "filter_rule");
    if (filter_rule) {
        total_count++;
        char target_path[MAX_BUFFER_SIZE];
        snprintf(target_path, sizeof(target_path), "%s/filter_rule.json", CONFIG_DIR);
        
        char *json_str = cJSON_Print(filter_rule);
        if (json_str) {
            FILE *target_file = fopen(target_path, "w");
            if (target_file) {
                fprintf(target_file, "%s", json_str);
                fclose(target_file);
                success_count++;
                DEBUG_LOG("成功写入filter_rule.json");
            } else {
                ERROR_LOG("无法写入filter_rule.json");
            }
            free(json_str);
        }
    }
    
    // 处理interface_config配置
    cJSON *interface_config = cJSON_GetObjectItem(master_json, "interface_config");
    if (interface_config) {
        total_count++;
        char target_path[MAX_BUFFER_SIZE];
        snprintf(target_path, sizeof(target_path), "%s/interface_config.json", CONFIG_DIR);
        
        char *json_str = cJSON_Print(interface_config);
        if (json_str) {
            FILE *target_file = fopen(target_path, "w");
            if (target_file) {
                fprintf(target_file, "%s", json_str);
                fclose(target_file);
                success_count++;
                DEBUG_LOG("成功写入interface_config.json");
            } else {
                ERROR_LOG("无法写入interface_config.json");
            }
            free(json_str);
        }
    }
    
    // 处理network_config配置
    cJSON *network_config = cJSON_GetObjectItem(master_json, "network_config");
    if (network_config) {
        total_count++;
        char target_path[MAX_BUFFER_SIZE];
        snprintf(target_path, sizeof(target_path), "%s/network_config.json", CONFIG_DIR);
        
        char *json_str = cJSON_Print(network_config);
        if (json_str) {
            FILE *target_file = fopen(target_path, "w");
            if (target_file) {
                fprintf(target_file, "%s", json_str);
                fclose(target_file);
                success_count++;
                DEBUG_LOG("成功写入network_config.json");
            } else {
                ERROR_LOG("无法写入network_config.json");
            }
            free(json_str);
        }
    }
    
    // 处理storage_config配置
    cJSON *storage_config = cJSON_GetObjectItem(master_json, "storage_config");
    if (storage_config) {
        total_count++;
        char target_path[MAX_BUFFER_SIZE];
        snprintf(target_path, sizeof(target_path), "%s/storage_config.json", CONFIG_DIR);
        
        char *json_str = cJSON_Print(storage_config);
        if (json_str) {
            FILE *target_file = fopen(target_path, "w");
            if (target_file) {
                fprintf(target_file, "%s", json_str);
                fclose(target_file);
                success_count++;
                DEBUG_LOG("成功写入storage_config.json");
            } else {
                ERROR_LOG("无法写入storage_config.json");
            }
            free(json_str);
        }
    }
    
    // 处理syslog_config配置
    cJSON *syslog_config = cJSON_GetObjectItem(master_json, "syslog_config");
    if (syslog_config) {
        total_count++;
        char target_path[MAX_BUFFER_SIZE];
        snprintf(target_path, sizeof(target_path), "%s/syslog_config.json", CONFIG_DIR);
        
        char *json_str = cJSON_Print(syslog_config);
        if (json_str) {
            FILE *target_file = fopen(target_path, "w");
            if (target_file) {
                fprintf(target_file, "%s", json_str);
                fclose(target_file);
                success_count++;
                DEBUG_LOG("成功写入syslog_config.json");
            } else {
                ERROR_LOG("无法写入syslog_config.json");
            }
            free(json_str);
        }
    }
    
    // 处理logrotate_config配置（新增）
    cJSON *logrotate_config = cJSON_GetObjectItem(master_json, "logrotate_config");
    if (logrotate_config) {
        total_count++;
        char target_path[MAX_BUFFER_SIZE];
        snprintf(target_path, sizeof(target_path), "%s/logrotate_config.json", CONFIG_DIR);

        char *json_str = cJSON_Print(logrotate_config);
        if (json_str) {
            FILE *target_file = fopen(target_path, "w");
            if (target_file) {
                fprintf(target_file, "%s", json_str);
                fclose(target_file);
                success_count++;
                DEBUG_LOG("成功写入logrotate_config.json");
            } else {
                ERROR_LOG("无法写入logrotate_config.json");
            }
            free(json_str);
        }
    }
    
    cJSON_Delete(master_json);
    
    DEBUG_LOG("主配置文件导入完成，成功: %d/%d", success_count, total_count);
    
    // 如果所有配置都成功导入，重启相关程序使配置生效
    if (success_count == total_count && total_count > 0) {
        DEBUG_LOG("开始重启相关程序使配置生效...");
        
       
      
            DEBUG_LOG("检测到filter_rule配置，重启packet_forwarder程序");
            int result = system("pkill -9 -f packet_forwarder 2>/dev/null");
            sleep(1); // 等待进程完全停止
            
            // 切换到正确的目录并启动程序
            result = system("cd /var/www/goahead/cgi-bin && ./packet_forwarder > /dev/null 2>&1 &");
            if (result == 0) {
                DEBUG_LOG("成功重启packet_forwarder程序");
            } else {
                ERROR_LOG("重启packet_forwarder程序失败，返回码: %d", result);
            }
        
        

            DEBUG_LOG("检测到interface_config配置，重启interface_config.cgi程序");
            result = system("cd /var/www/goahead/cgi-bin && ./interface_config.cgi > /dev/null 2>&1 &");
              if (result == 0) {
                DEBUG_LOG("成功重启interface_config.cgi程序");
            } else {
                ERROR_LOG("重启interface_config.cgi程序失败，返回码: %d", result);
            }
        

     
            DEBUG_LOG("检测到syslog_config配置，重启syslog_config.cgi程序");
             result = system("cd /var/www/goahead/cgi-bin && ./syslog_config.cgi > /dev/null 2>&1 &");
            if (result == 0) {
                DEBUG_LOG("成功重启syslog_config.cgi程序");
            } else {
                ERROR_LOG("重启syslog_config.cgi程序失败，返回码: %d", result); 
            }
     
        
 
    
            DEBUG_LOG("检测到network_config配置，重启network_config.cgi程序");
            result = system("cd /var/www/goahead/cgi-bin && ./network_config.cgi > /dev/null 2>&1 &");
            if (result == 0) {
                DEBUG_LOG("成功重启network_config.cgi程序");
            } else {
                ERROR_LOG("重启network_config.cgi程序失败，返回码: %d", result); 
            }
        
        
        DEBUG_LOG("相关程序重启完成");
        return 0;
    }
    
    return -1;
}

// 主配置文件导出函数
int export_master_config(const char *target_path) {
    DEBUG_LOG("开始导出主配置文件到: %s", target_path);
    
    // 创建主配置JSON对象
    cJSON *master_json = cJSON_CreateObject();
    if (!master_json) {
        ERROR_LOG("无法创建主配置JSON对象");
        return -1;
    }
    
    int success_count = 0;
    int total_count = 0;
    
    // 读取并添加filter_rule配置
    total_count++;
    char filter_rule_path[MAX_BUFFER_SIZE];
    snprintf(filter_rule_path, sizeof(filter_rule_path), "%s/filter_rule.json", CONFIG_DIR);
    
    FILE *file = fopen(filter_rule_path, "r");
    if (file) {
        fseek(file, 0, SEEK_END);
        long file_size = ftell(file);
        fseek(file, 0, SEEK_SET);
        
        if (file_size > 0) {
            char *content = malloc(file_size + 1);
            if (content) {
                size_t read_size = fread(content, 1, file_size, file);
                content[read_size] = '\0';
                
                cJSON *filter_rule_json = cJSON_Parse(content);
                if (filter_rule_json) {
                    cJSON_AddItemToObject(master_json, "filter_rule", filter_rule_json);
                    success_count++;
                    DEBUG_LOG("成功读取filter_rule.json");
                } else {
                    ERROR_LOG("filter_rule.json格式无效");
                }
                free(content);
            }
        }
        fclose(file);
    } else {
        DEBUG_LOG("filter_rule.json文件不存在，跳过");
    }
    
    // 读取并添加interface_config配置
    total_count++;
    char interface_config_path[MAX_BUFFER_SIZE];
    snprintf(interface_config_path, sizeof(interface_config_path), "%s/interface_config.json", CONFIG_DIR);
    
    file = fopen(interface_config_path, "r");
    if (file) {
        fseek(file, 0, SEEK_END);
        long file_size = ftell(file);
        fseek(file, 0, SEEK_SET);
        
        if (file_size > 0) {
            char *content = malloc(file_size + 1);
            if (content) {
                size_t read_size = fread(content, 1, file_size, file);
                content[read_size] = '\0';
                
                cJSON *interface_config_json = cJSON_Parse(content);
                if (interface_config_json) {
                    cJSON_AddItemToObject(master_json, "interface_config", interface_config_json);
                    success_count++;
                    DEBUG_LOG("成功读取interface_config.json");
                } else {
                    ERROR_LOG("interface_config.json格式无效");
                }
                free(content);
            }
        }
        fclose(file);
    } else {
        DEBUG_LOG("interface_config.json文件不存在，跳过");
    }
    
    // 读取并添加network_config配置
    total_count++;
    char network_config_path[MAX_BUFFER_SIZE];
    snprintf(network_config_path, sizeof(network_config_path), "%s/network_config.json", CONFIG_DIR);
    
    file = fopen(network_config_path, "r");
    if (file) {
        fseek(file, 0, SEEK_END);
        long file_size = ftell(file);
        fseek(file, 0, SEEK_SET);
        
        if (file_size > 0) {
            char *content = malloc(file_size + 1);
            if (content) {
                size_t read_size = fread(content, 1, file_size, file);
                content[read_size] = '\0';
                
                cJSON *network_config_json = cJSON_Parse(content);
                if (network_config_json) {
                    cJSON_AddItemToObject(master_json, "network_config", network_config_json);
                    success_count++;
                    DEBUG_LOG("成功读取network_config.json");
                } else {
                    ERROR_LOG("network_config.json格式无效");
                }
                free(content);
            }
        }
        fclose(file);
    } else {
        DEBUG_LOG("network_config.json文件不存在，跳过");
    }
    
    // 读取并添加storage_config配置
    total_count++;
    char storage_config_path[MAX_BUFFER_SIZE];
    snprintf(storage_config_path, sizeof(storage_config_path), "%s/storage_config.json", CONFIG_DIR);
    
    file = fopen(storage_config_path, "r");
    if (file) {
        fseek(file, 0, SEEK_END);
        long file_size = ftell(file);
        fseek(file, 0, SEEK_SET);
        
        if (file_size > 0) {
            char *content = malloc(file_size + 1);
            if (content) {
                size_t read_size = fread(content, 1, file_size, file);
                content[read_size] = '\0';
                
                cJSON *storage_config_json = cJSON_Parse(content);
                if (storage_config_json) {
                    cJSON_AddItemToObject(master_json, "storage_config", storage_config_json);
                    success_count++;
                    DEBUG_LOG("成功读取storage_config.json");
                } else {
                    ERROR_LOG("storage_config.json格式无效");
                }
                free(content);
            }
        }
        fclose(file);
    } else {
        DEBUG_LOG("storage_config.json文件不存在，跳过");
    }
    
    // 读取并添加syslog_config配置
    total_count++;
    char syslog_config_path[MAX_BUFFER_SIZE];
    snprintf(syslog_config_path, sizeof(syslog_config_path), "%s/syslog_config.json", CONFIG_DIR);
    
    file = fopen(syslog_config_path, "r");
    if (file) {
        fseek(file, 0, SEEK_END);
        long file_size = ftell(file);
        fseek(file, 0, SEEK_SET);
        
        if (file_size > 0) {
            char *content = malloc(file_size + 1);
            if (content) {
                size_t read_size = fread(content, 1, file_size, file);
                content[read_size] = '\0';
                
                cJSON *syslog_config_json = cJSON_Parse(content);
                if (syslog_config_json) {
                    cJSON_AddItemToObject(master_json, "syslog_config", syslog_config_json);
                    success_count++;
                    DEBUG_LOG("成功读取syslog_config.json");
                } else {
                    ERROR_LOG("syslog_config.json格式无效");
                }
                free(content);
            }
        }
        fclose(file);
    } else {
        DEBUG_LOG("syslog_config.json文件不存在，跳过");
    }

    // 读取并添加logrotate_config配置（新增）
    total_count++;
    char logrotate_config_path[MAX_BUFFER_SIZE];
    snprintf(logrotate_config_path, sizeof(logrotate_config_path), "%s/logrotate_config.json", CONFIG_DIR);

    file = fopen(logrotate_config_path, "r");
    if (file) {
        fseek(file, 0, SEEK_END);
        long file_size = ftell(file);
        fseek(file, 0, SEEK_SET);

        if (file_size > 0) {
            char *content = malloc(file_size + 1);
            if (content) {
                size_t read_size = fread(content, 1, file_size, file);
                content[read_size] = '\0';

                cJSON *logrotate_config_json = cJSON_Parse(content);
                if (logrotate_config_json) {
                    cJSON_AddItemToObject(master_json, "logrotate_config", logrotate_config_json);
                    success_count++;
                    DEBUG_LOG("成功读取logrotate_config.json");
                } else {
                    ERROR_LOG("logrotate_config.json格式无效");
                }
                free(content);
            }
        }
        fclose(file);
    } else {
        DEBUG_LOG("logrotate_config.json文件不存在，跳过");
    }
    
    // 生成主配置文件内容
    char *master_json_str = cJSON_Print(master_json);
    if (!master_json_str) {
        ERROR_LOG("无法生成主配置JSON字符串");
        cJSON_Delete(master_json);
        return -1;
    }
    
    // 构建完整的目标文件路径
    char full_target_path[MAX_BUFFER_SIZE];
    snprintf(full_target_path, sizeof(full_target_path), "%s/master_config.json", target_path);
    
    // 写入主配置文件
    FILE *target_file = fopen(full_target_path, "w");
    if (!target_file) {
        ERROR_LOG("无法创建主配置文件: %s", full_target_path);
        free(master_json_str);
        cJSON_Delete(master_json);
        return -1;
    }
    
    fprintf(target_file, "%s", master_json_str);
    fclose(target_file);
    
    DEBUG_LOG("主配置文件导出完成: %s", full_target_path);
    DEBUG_LOG("成功读取配置模块: %d/%d", success_count, total_count);
    
    free(master_json_str);
    cJSON_Delete(master_json);
    
    // 如果至少有一个配置模块成功读取，就认为导出成功
    return (success_count > 0) ? 0 : -1;
}
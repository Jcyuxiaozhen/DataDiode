#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>

#define LOG_DIR "/var/www/goahead/cgi-bin/logs"      // 日志目录
#define MAX_LOG_DAYS 6        // 最大保存天数

// 获取当前时间格式化字符串 (格式: YYYYMMDD)
void get_current_date(char *date_str) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    sprintf(date_str, "%04d%02d%02d", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
}

// 计算N天前的日期字符串
void get_old_date(char *old_date, int days_ago) {
    time_t now = time(NULL);
    time_t old_time = now - (days_ago * 24 * 3600);
    struct tm *t = localtime(&old_time);
    sprintf(old_date, "%04d%02d%02d", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
}

// 创建日志目录（如果不存在）
void create_log_dir() {
    struct stat st = {0};
    if (stat(LOG_DIR, &st) == -1) {
        mkdir(LOG_DIR, 0755);
    }
}

// 清理过期日志（保留最近MAX_LOG_DAYS天）
void clean_old_logs() {
    DIR *dir;
    struct dirent *ent;
    char old_date[9];
    
    get_old_date(old_date, MAX_LOG_DAYS);
    
    if ((dir = opendir(LOG_DIR)) != NULL) {
        while ((ent = readdir(dir)) != NULL) {
            if (ent->d_type == DT_REG) {  // 只处理普通文件
                char *ext = strrchr(ent->d_name, '.');
                if (ext && strcmp(ext, ".log") == 0) {
                    // 提取文件名中的日期部分
                    char file_date[9] = {0};
                    strncpy(file_date, ent->d_name, 8);
                    
                    // 比较日期并删除旧文件
                    if (strlen(file_date) == 8 && strcmp(file_date, old_date) < 0) {
                        char path[256];
                        snprintf(path, sizeof(path), "%s/%s", LOG_DIR, ent->d_name);
                        unlink(path);
                    }
                }
            }
        }
        closedir(dir);
    }
}

// 记录日志到文件
void log_message(const char *message) {
    char current_date[9];
    get_current_date(current_date);
    
    // 创建日志目录
    create_log_dir();
    
    // 清理旧日志
    clean_old_logs();
    
    // 构建日志文件路径
    char log_path[256];
    snprintf(log_path, sizeof(log_path), "%s/%s.log", LOG_DIR, current_date);
    
    // 打开日志文件（追加模式）
    FILE *log_file = fopen(log_path, "a");
    if (!log_file) {
        perror("Failed to open log file");
        return;
    }
    
    // 添加时间戳并写入日志
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    fprintf(log_file, "[%02d:%02d:%02d] %s\n", 
            t->tm_hour, t->tm_min, t->tm_sec, message);
    
    fclose(log_file);
}

/***************** 
int main() {
    // 示例使用
    log_message("System started");
    log_message("Performing daily task");
    log_message("Operation completed successfully");
    
    return 0;
}

**************/
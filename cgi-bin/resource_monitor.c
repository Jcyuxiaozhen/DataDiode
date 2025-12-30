#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/statvfs.h>
#include "write_alert.h"
#include "write_log.h"

// 阈值配置
#define CPU_THRESHOLD 90    // CPU使用率阈值(%)
#define MEM_THRESHOLD 85    // 内存使用率阈值(%)
#define DISK_THRESHOLD 90   // 磁盘使用率阈值(%)

// 监控间隔(秒)
#define MONITOR_INTERVAL 20

// 持续超阈值时间要求(秒)
#define DURATION_THRESHOLD 300  // 5分钟


// 风险等级定义
#define RISK_LEVEL_CRITICAL "critical"
#define RISK_LEVEL_MEDIUM "medium"
#define RISK_LEVEL_LOW "low"



// 资源状态结构体，用于跟踪持续超阈值状态
typedef struct {
    int is_over_threshold;    // 是否超过阈值
    time_t start_time;        // 第一次超过阈值的时间
    int alert_sent;           // 是否已经发送过告警
} ResourceState;

/**
 * 获取CPU使用率
 * 基于system_info.c中的get_cpu_usage实现
 */
int get_cpu_usage() {
    FILE *fp = fopen("/proc/stat", "r");
    if (fp == NULL) {
        return 0;
    }
    
    char line[256];
    unsigned long long user, nice, system, idle, iowait, irq, softirq, steal;
    
    // 读取第一行，即总的CPU统计信息
    if (fgets(line, sizeof(line), fp) != NULL) {
        if (strncmp(line, "cpu ", 4) == 0) {
            sscanf(line + 4, "%llu %llu %llu %llu %llu %llu %llu %llu",
                   &user, &nice, &system, &idle, &iowait, &irq, &softirq, &steal);
            
            unsigned long long total_time = user + nice + system + idle + iowait + irq + softirq + steal;
            unsigned long long idle_time = idle + iowait;
            
            // 读取之前保存的CPU时间（从文件）
            static unsigned long long last_total = 0, last_idle = 0;
            
            // 尝试从临时文件读取上一次的CPU时间
            FILE *cache_fp = fopen("/tmp/cpu_usage_cache", "r");
            if (cache_fp != NULL) {
                fscanf(cache_fp, "%llu %llu", &last_total, &last_idle);
                fclose(cache_fp);
            }
            
            int usage = 0;
            if (last_total != 0 && last_idle != 0) {
                unsigned long long total_diff = total_time - last_total;
                unsigned long long idle_diff = idle_time - last_idle;
                
                if (total_diff > 0) {
                    usage = (int)((total_diff - idle_diff) * 100 / total_diff);
                    usage = usage > 100 ? 100 : (usage < 0 ? 0 : usage);
                }
            }
            
            // 保存当前CPU时间到临时文件
            cache_fp = fopen("/tmp/cpu_usage_cache", "w");
            if (cache_fp != NULL) {
                fprintf(cache_fp, "%llu %llu", total_time, idle_time);
                fclose(cache_fp);
            }
            
            fclose(fp);
            return usage;
        }
    }
    
    fclose(fp);
    return 0;
}

/**
 * 获取内存使用率
 * 基于system_info.c中的get_memory_usage实现
 */
int get_memory_usage() {
    FILE *file;
    char buffer[256];
    unsigned long mem_total = 0, mem_available = 0;
    
    file = fopen("/proc/meminfo", "r");
    if (!file) {
        perror("无法打开/proc/meminfo");
        return -1;
    }
    
    while (fgets(buffer, sizeof(buffer), file)) {
        if (strstr(buffer, "MemTotal:")) {
            sscanf(buffer, "MemTotal: %lu kB", &mem_total);
        } else if (strstr(buffer, "MemAvailable:")) {
            sscanf(buffer, "MemAvailable: %lu kB", &mem_available);
        }
    }
    fclose(file);
    
    if (mem_total > 0 && mem_available <= mem_total) {
        unsigned long mem_used = mem_total - mem_available;
        return (mem_used * 100) / mem_total;
    }
    
    return -1;
}

/**
 * 获取磁盘使用率
 * 基于system_info.c中的get_disk_usage实现
 */
int get_disk_usage(const char *path) {
    struct statvfs buf;
    
    if (statvfs(path, &buf) != 0) {
        perror("无法获取磁盘信息");
        return -1;
    }
    
    unsigned long long total_blocks = buf.f_blocks;
    unsigned long long free_blocks = buf.f_bfree;
    unsigned long long used_blocks = total_blocks - free_blocks;
    
    if (total_blocks > 0) {
        return (used_blocks * 100) / total_blocks;
    }
    
    return -1;
}

/**
 * 写入资源告警
 */
void write_resource_alert(const char *resource_type, int usage, int threshold, const char *risk_level) {
    char alert_content[256];
    char time_str[64];
    
    snprintf(alert_content, sizeof(alert_content), 
             "%s使用率高于 %d%%,持续时间超过5分钟,当前%d%%", 
             resource_type, threshold,usage );
    
    get_china_time_string(time_str, sizeof(time_str), NULL);
    
    if (add_alert(alert_content, risk_level, resource_type, time_str)) {
        printf("告警已写入: %s\n", alert_content);
    } else {
        printf("告警写入失败: %s\n", alert_content);
    }
}

/**
 * 写入资源日志
 */
void write_resource_log(const char *resource_type, int usage, int threshold, const char *severity) {
    char log_content[256];
    
    snprintf(log_content, sizeof(log_content), 
             "%s使用率高于%d%%,持续时间超过5分钟,当前%d%%", 
             resource_type, threshold, usage);
    
    if (write_crsc_log(CRSC_DEFAULT_LOG_PATH, 10, "localhost", "IFW", "system", 
                      atoi(severity), NULL, "OPERLOG(l)", log_content, NULL) == 0) {
        printf("日志已写入: %s\n", log_content);
    } else {
        printf("日志写入失败: %s\n", log_content);
    }
}

/**
 * 监控资源使用情况
 */


void monitor_resources() {
    int cpu_usage, mem_usage, disk_usage;
    
    // 初始化资源状态
    ResourceState cpu_state = {0, 0, 0};
    ResourceState mem_state = {0, 0, 0};
    ResourceState disk_state = {0, 0, 0};
    
    printf("开始资源监控 (阈值: CPU=%d%%, 内存=%d%%, 磁盘=%d%%)\n", 
           CPU_THRESHOLD, MEM_THRESHOLD, DISK_THRESHOLD);
    printf("监控间隔: %d秒\n", MONITOR_INTERVAL);
    printf("持续超阈值时间要求: %d秒\n", DURATION_THRESHOLD);
    printf("----------------------------------------\n");
    
    while (1) {
        // 获取资源使用率
        cpu_usage = get_cpu_usage();
        mem_usage = get_memory_usage();
        disk_usage = get_disk_usage("/");
        
        // 显示当前使用率
        printf("当前资源使用率 - CPU: %d%%, 内存: %d%%, 磁盘: %d%%\n", 
               cpu_usage, mem_usage, disk_usage);
        
        // 检查CPU使用率
        if (cpu_usage > CPU_THRESHOLD) {
            if (!cpu_state.is_over_threshold) {
                // 第一次超过阈值，记录开始时间
                cpu_state.is_over_threshold = 1;
                cpu_state.start_time = time(NULL);
                printf("CPU使用率超过阈值，开始计时...\n");
            } else {
                // 已经超过阈值，检查持续时间
                time_t current_time = time(NULL);
                time_t elapsed_time = current_time - cpu_state.start_time;
                
                if (elapsed_time >= DURATION_THRESHOLD && !cpu_state.alert_sent) {
                    // 超过5分钟且未发送告警
                    write_resource_alert("CPU利用率告警", cpu_usage, CPU_THRESHOLD, RISK_LEVEL_CRITICAL);
                    write_resource_log("CPU", cpu_usage, CPU_THRESHOLD, "10");
                    cpu_state.alert_sent = 1;
                    printf("CPU持续超过阈值%d秒，已发送告警\n", DURATION_THRESHOLD);
                }
            }
        } else {
            // CPU使用率恢复正常
            if (cpu_state.is_over_threshold) {
                cpu_state.is_over_threshold = 0;
                cpu_state.alert_sent = 0;
                printf("CPU使用率恢复正常\n");
            }
        }
        
        // 检查内存使用率
        if (mem_usage > MEM_THRESHOLD) {
            if (!mem_state.is_over_threshold) {
                // 第一次超过阈值，记录开始时间
                mem_state.is_over_threshold = 1;
                mem_state.start_time = time(NULL);
                printf("内存使用率超过阈值，开始计时...\n");
            } else {
                // 已经超过阈值，检查持续时间
                time_t current_time = time(NULL);
                time_t elapsed_time = current_time - mem_state.start_time;
                
                if (elapsed_time >= DURATION_THRESHOLD && !mem_state.alert_sent) {
                    // 超过5分钟且未发送告警
                    write_resource_alert("内存利用率告警", mem_usage, MEM_THRESHOLD, RISK_LEVEL_MEDIUM);
                    write_resource_log("内存", mem_usage, MEM_THRESHOLD, "10");
                    mem_state.alert_sent = 1;
                    printf("内存持续超过阈值%d秒，已发送告警\n", DURATION_THRESHOLD);
                }
            }
        } else {
            // 内存使用率恢复正常
            if (mem_state.is_over_threshold) {
                mem_state.is_over_threshold = 0;
                mem_state.alert_sent = 0;
                printf("内存使用率恢复正常\n");
            }
        }
        
        // 检查磁盘使用率
        if (disk_usage > DISK_THRESHOLD) {
            if (!disk_state.is_over_threshold) {
                // 第一次超过阈值，记录开始时间
                disk_state.is_over_threshold = 1;
                disk_state.start_time = time(NULL);
                printf("磁盘使用率超过阈值，开始计时...\n");
            } else {
                // 已经超过阈值，检查持续时间
                time_t current_time = time(NULL);
                time_t elapsed_time = current_time - disk_state.start_time;
                
                if (elapsed_time >= DURATION_THRESHOLD && !disk_state.alert_sent) {
                    // 超过5分钟且未发送告警
                    write_resource_alert("磁盘使用容量告警", disk_usage, DISK_THRESHOLD, RISK_LEVEL_MEDIUM);
                    write_resource_log("磁盘", disk_usage, DISK_THRESHOLD, "10");
                    disk_state.alert_sent = 1;
                    printf("磁盘持续超过阈值%d秒，已发送告警\n", DURATION_THRESHOLD);
                }
            }
        } else {
            // 磁盘使用率恢复正常
            if (disk_state.is_over_threshold) {
                disk_state.is_over_threshold = 0;
                disk_state.alert_sent = 0;
                printf("磁盘使用率恢复正常\n");
            }
        }
        
        printf("----------------------------------------\n");
        sleep(MONITOR_INTERVAL);
    }
}

int main() {
    printf("资源监控程序启动...\n");
    printf("告警文件: /var/local/alert_data.txt\n");
    printf("日志文件: %s\n", CRSC_DEFAULT_LOG_PATH);
    
    monitor_resources();
    
    return 0;
}
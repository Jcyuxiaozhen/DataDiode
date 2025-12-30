#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <limits.h>
#include <ctype.h>

#define LOG_FILE "/var/www/goahead/cgi-bin/system_info.log"
#define INTERFACE_CONFIG "/var/www/goahead/cgi-bin/interface_config.json"
#define BUFFER_SIZE 2048

#define FILENAME "/var/www/goahead/cgi-bin/cpu_data.txt"
#define DATA_BUFFER_SIZE 3


// 从文件读取三个整数
int read_numbers(int numbers[]) {
    FILE *file = fopen(FILENAME, "r");
    if (file == NULL) {
        // 如果文件不存在，初始化三个0
        for (int i = 0; i < DATA_BUFFER_SIZE; i++) {
            numbers[i] = 0;
        }
        return 0;
    }
    
    for (int i = 0; i < DATA_BUFFER_SIZE; i++) {
        if (fscanf(file, "%d", &numbers[i]) != 1) {
            numbers[i] = 0;
        }
    }
    fclose(file);
    return 1;
}

// 写入三个整数到文件
void write_numbers(int numbers[]) {
    FILE *file = fopen(FILENAME, "w");
    if (file == NULL) {
       // printf("错误：无法打开文件进行写入\n");
        return;
    }
    
    for (int i = 0; i < DATA_BUFFER_SIZE; i++) {
        fprintf(file, "%d\n", numbers[i]);
    }
    fclose(file);
}

// 找出最小值
int find_min(int numbers[]) {
    int min = INT_MAX;
    for (int i = 0; i < DATA_BUFFER_SIZE; i++) {
        if (numbers[i] < min) {
            min = numbers[i];
        }
    }
    return min;
}


// 日志函数
void log_info(const char *message) {
    FILE *log_file = fopen(LOG_FILE, "a");
    if (log_file) {
        time_t now = time(NULL);
        char time_str[100];
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", localtime(&now));
        
        fprintf(log_file, "[%s] %s\n", time_str, message);
        fclose(log_file);
    }
}

// 安全的命令执行函数
char* execute_command(const char *command) {
    static char buffer[BUFFER_SIZE];
    FILE *fp = popen(command, "r");
    if (fp == NULL) {
        return NULL;
    }
    
    buffer[0] = '\0';
    if (fgets(buffer, sizeof(buffer) - 1, fp) != NULL) {
        // 移除换行符和多余空格
        buffer[strcspn(buffer, "\n")] = 0;
        char *end = buffer + strlen(buffer) - 1;
        while (end > buffer && isspace((unsigned char)*end)) {
            *end-- = '\0';
        }
    }
    
    pclose(fp);
    return buffer;
}

// 获取系统运行时间
char* get_system_uptime() {
    static char uptime_str[100] = "未知";
    FILE *fp = fopen("/proc/uptime", "r");
    if (fp == NULL) {
        return uptime_str;
    }
    
    double uptime_seconds;
    if (fscanf(fp, "%lf", &uptime_seconds) == 1) {
        int days = (int)(uptime_seconds / 86400);
        int hours = (int)((uptime_seconds - days * 86400) / 3600);
        int minutes = (int)((uptime_seconds - days * 86400 - hours * 3600) / 60);
        
        if (days > 0) {
            snprintf(uptime_str, sizeof(uptime_str), "%d天%d小时%d分钟", days, hours, minutes);
        } else if (hours > 0) {
            snprintf(uptime_str, sizeof(uptime_str), "%d小时%d分钟", hours, minutes);
        } else {
            snprintf(uptime_str, sizeof(uptime_str), "%d分钟", minutes);
        }
    }
    
    fclose(fp);
    return uptime_str;
}

// 获取CPU使用率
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

int compute_disk_usage_df(const char *path) {
    struct statvfs buf;
    if (statvfs(path, &buf) != 0) {
        //printf("statvfs(path, &buf) != 0\n");
        return 0;
    }
    unsigned long long total_blocks = buf.f_blocks;
    unsigned long long free_blocks = buf.f_bfree;
    unsigned long long avail_blocks = buf.f_bavail;
    unsigned long long used_blocks = (total_blocks > free_blocks) ? (total_blocks - free_blocks) : 0;
    unsigned long long denom_blocks = used_blocks + avail_blocks;
    if (denom_blocks > 0) {
        double percent = (double)used_blocks * 100.0 / (double)denom_blocks;
        int usage = (int)(percent + 0.5);
        if (usage > 100) usage = 100;
        if (usage < 0) usage = 0;
        //printf("%d\n", usage);
        return usage;
    }
    return 0;
}

static int is_mount_point_mounted(const char *path) {
    FILE *fp = fopen("/proc/mounts", "r");
    if (!fp) return 0;
    char dev[256], mnt[256], type[64], opts[256];
    int dump, pass;
    int mounted = 0;
    while (fscanf(fp, "%255s %255s %63s %255s %d %d\n", dev, mnt, type, opts, &dump, &pass) == 6) {
        if (strcmp(mnt, path) == 0) { mounted = 1; break; }
    }
    fclose(fp);
    return mounted;
}

int get_disk_usagesd(const char *path) {
  
     int found = 0;
    for (char d = 'a'; d <= 'z'; d++) {
        char devpath[32];
        snprintf(devpath, sizeof(devpath), "/dev/sd%c1", d);
        if (access(devpath, F_OK) == 0) { found = 1; break; }
    }
    if (!found) {
        //printf("SD card device not found\n");
        return 0;
    }

    return compute_disk_usage_df(path);
}

// 获取内存使用率
int get_memory_usage() {
    FILE *fp = fopen("/proc/meminfo", "r");
    if (fp == NULL) {
        return 0;
    }
    
    char line[256];
    unsigned long total_mem = 0, free_mem = 0, available_mem = 0;
    
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strstr(line, "MemTotal:") == line) {
            sscanf(line, "MemTotal: %lu kB", &total_mem);
        } else if (strstr(line, "MemFree:") == line) {
            sscanf(line, "MemFree: %lu kB", &free_mem);
        } else if (strstr(line, "MemAvailable:") == line) {
            sscanf(line, "MemAvailable: %lu kB", &available_mem);
        }
    }
    
    fclose(fp);
    
    if (total_mem > 0 && available_mem > 0) {
        int usage = (int)((total_mem - available_mem) * 100 / total_mem);
        return usage > 100 ? 100 : (usage < 0 ? 0 : usage);
    }
    
    return 0;
}

// 获取磁盘使用率
int get_disk_usage(const char *path) {
    return compute_disk_usage_df(path);
    #if 0
    struct statvfs buf;
    if (statvfs(path, &buf) != 0) {
        return 0;
    }

    unsigned long long total_blocks = buf.f_blocks;
    //b使用l 一致avai（户与用d
 行为更一致（非特权用户可用块）ned long long avail_blocks = buf.f_bavail;
    unsigned long long used_blocks = (total_blocks > avail_blocavail? (total_blocks - avail_bloavail : 0;

    if (totalfp(t(t)d_blocks l_blocks;
        int usage = (int)(percent + 0.5); // 四舍五入
        //tdtal 一致：只要有使用块就至少显示 1%
        if (usage == 0 && used_ // 四舍五入
        // 与 df 一致：只要有使用块就至少显示 1%blocks > 0) usage === 0 && used_blocks   0)1usage = ;;
        if (usage > 1
        if (usage > 100) usage = 100;
        if (usage < 0) usage = 0;
        return usage;
    }

    return 0;
    #endif
}

// 检查网卡连接状态
int get_interface_status(const char *ifname) {
    int sockfd;
    struct ifreq ifr;
    
    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        return 0; // 无法创建socket，返回Down
    }
    
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ);
    if (ioctl(sockfd, SIOCGIFFLAGS, &ifr) < 0) {
        close(sockfd);
        return 0; // 无法获取标志，返回Down
    }
    
    close(sockfd);
    return (ifr.ifr_flags & IFF_UP) && (ifr.ifr_flags & IFF_RUNNING);
}

// 获取网卡流量统计
void get_interface_traffic(const char *ifname, unsigned long long *rx, unsigned long long *tx) {
    FILE *fp = fopen("/proc/net/dev", "r");
    if (fp == NULL) {
        *rx = 0;
        *tx = 0;
        return;
    }
    
    char line[512];
    // 跳过前两行标题
    fgets(line, sizeof(line), fp);
    fgets(line, sizeof(line), fp);
    
    *rx = 0;
    *tx = 0;
    
    while (fgets(line, sizeof(line), fp) != NULL) {
        char name[32];
        unsigned long long r, t;
        
        // 解析网卡流量行
        if (sscanf(line, "%31[^:]: %llu %*u %*u %*u %*u %*u %*u %*u %llu", 
                   name, &r, &t) >= 3) {
            // 去除网卡名前的空格
            char *trimmed_name = name;
            while (*trimmed_name == ' ') trimmed_name++;
            
            if (strcmp(trimmed_name, ifname) == 0) {
                *rx = r;
                *tx = t;
                break;
            }
        }
    }
    
    fclose(fp);
}

// 获取工作模式
char* get_operation_mode() {
    static char mode[50] = "未知";
    FILE *fp = fopen(INTERFACE_CONFIG, "r");
    if (fp == NULL) {
        log_info("无法打开interface_config.json文件");
        return mode;
    }
    
    char buffer[BUFFER_SIZE];
    size_t bytes_read = fread(buffer, 1, sizeof(buffer) - 1, fp);
    fclose(fp);
    
    if (bytes_read == 0) {
        log_info("interface_config.json文件为空");
        return mode;
    }
    
    buffer[bytes_read] = '\0';
    
    // 简单解析JSON，查找operation_mode字段
    char *mode_ptr = strstr(buffer, "\"operation_mode\"");
    if (mode_ptr != NULL) {
        mode_ptr = strstr(mode_ptr, ":");
        if (mode_ptr != NULL) {
            mode_ptr++; // 跳过冒号
            // 跳过空格
            while (*mode_ptr && isspace((unsigned char)*mode_ptr)) mode_ptr++;
            
            if (*mode_ptr == '\"') {
                mode_ptr++; // 跳过引号
                char *end_quote = strchr(mode_ptr, '\"');
                if (end_quote != NULL) {
                    size_t mode_len = end_quote - mode_ptr;
                    if (mode_len < sizeof(mode) - 1) {
                        strncpy(mode, mode_ptr, mode_len);
                        mode[mode_len] = '\0';
                    }
                }
            }
        }
    } else {
        log_info("在interface_config.json中未找到operation_mode字段");
    }
    
    return mode;
}

// 读取接口的 rx_packets 是否大于 0
static int has_rx_packets(const char *ifname) {
    char path[128];
    FILE *fp;
    unsigned long long packets = 0;
    snprintf(path, sizeof(path), "/sys/class/net/%s/statistics/rx_packets", ifname);
    fp = fopen(path, "r");
    if (!fp) {
        return 0;
    }
    if (fscanf(fp, "%llu", &packets) != 1) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    return packets > 0;
}

// 生成单端口模式网卡信息
void generate_single_port_interfaces(char *json_buffer, int buffer_size) {
    // 单端口模式网卡配置
    struct interface_config {
        char name[16];
        char device[16];
    } interfaces[] = {
       {"ETH0", "enp1s0f2"},
        {"ETH1", "enp1s0f0"},
        {"ETH2", "fm1-mac5"},
        {"ETH3", "fm1-mac1"},
        {"ETH4", "enp1s0f3"},
        {"ETH5", "enp1s0f1"},
        {"ETH6", "fm1-mac6"},
        {"ETH7", "fm1-mac2"},
        {"ETH8", "fm1-mac4"}
    };
    
    int count = sizeof(interfaces) / sizeof(interfaces[0]);
    int written = 0;
    
    written += snprintf(json_buffer + written, buffer_size - written, "[");
    
    for (int i = 0; i < count; i++) {
        int status = get_interface_status(interfaces[i].device);
        unsigned long long rx, tx;
        get_interface_traffic(interfaces[i].device, &rx, &tx);

        // 针对 fm1-mac1/fm1-mac2/fm1-mac5/fm1-mac6：要求有收包才判定为 Link
        if (strcmp(interfaces[i].device, "fm1-mac1") == 0 ||
            strcmp(interfaces[i].device, "fm1-mac2") == 0 ||
            strcmp(interfaces[i].device, "fm1-mac5") == 0 ||
            strcmp(interfaces[i].device, "fm1-mac6") == 0) {
            status = status && has_rx_packets(interfaces[i].device);
        }
        
        // 转换为KB/s (简化处理，实际应该计算差值)
        int inTraffic = (int)(rx / 1024) % 10000;
        int outTraffic = (int)(tx / 1024) % 10000;
        
        written += snprintf(json_buffer + written, buffer_size - written,
                           "%s{\"name\": \"%s\", \"device\": \"%s\", \"status\": \"%s\", \"inTraffic\": %d, \"outTraffic\": %d}",
                           (i > 0) ? ", " : "",
                           interfaces[i].name,
                           interfaces[i].device,
                           status ? "Link" : "Down",
                           inTraffic,
                           outTraffic);
        
        if (written >= buffer_size - 100) break; // 防止缓冲区溢出
    }
    
    written += snprintf(json_buffer + written, buffer_size - written, "]");
}

// 生成双端口模式网卡信息
void generate_dual_port_interfaces(char *json_buffer, int buffer_size) {
    // 双端口模式网卡配置
    struct bridge_config {
        char name[16];
        char device[16];
        char brbind[32];
    } bridges[] = {

       {"Bridge0", "br0", "ETH1/ETH5"},
        {"Bridge1", "br1", "ETH3/ETH4"},
        {"Bridge2", "br2", "ETH3/ETH7"},
        {"Bridge3", "br3", "ETH2/ETH6"},
        {"Bridge4", "ETH8", " "}
    };
    
    int count = sizeof(bridges) / sizeof(bridges[0]);
    int written = 0;
    
    written += snprintf(json_buffer + written, buffer_size - written, "[");
    
    for (int i = 0; i < count; i++) {
        int status = get_interface_status(bridges[i].device);
        if (strcmp(bridges[i].device, "br2") == 0 || strcmp(bridges[i].device, "br3") == 0) {
            status = status && has_rx_packets(bridges[i].device);
        }
        unsigned long long rx, tx;
        get_interface_traffic(bridges[i].device, &rx, &tx);
        
        // 转换为KB/s (简化处理，实际应该计算差值)
        int inTraffic = (int)(rx / 1024) % 10000;
        int outTraffic = (int)(tx / 1024) % 10000;
        
        written += snprintf(json_buffer + written, buffer_size - written,
                           "%s{\"name\": \"%s\", \"device\": \"%s\", \"brbind\": \"%s\", \"status\": \"%s\", \"inTraffic\": %d, \"outTraffic\": %d}",
                           (i > 0) ? ", " : "",
                           bridges[i].name,
                           bridges[i].device,
                           bridges[i].brbind,
                           status ? "Link" : "Down",
                           inTraffic,
                           outTraffic);
        
        if (written >= buffer_size - 100) break; // 防止缓冲区溢出
    }
    
    written += snprintf(json_buffer + written, buffer_size - written, "]");
}
 

/**
 * 检测进程是否在运行的另一种实现方式（通过cmdline）
 * 这种方式可以获取完整的命令行，更准确
 */
int find_process_by_cmdline(const char *process_name) {
    DIR *dir;
    struct dirent *entry;
    FILE *fp;
    char path[256];
    char buf[512];
    int pid;
    
    dir = opendir("/proc");
    if (dir == NULL) {
     //   perror("无法打开/proc目录");
        return -1;
    }
    
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_type == DT_DIR && isdigit(entry->d_name[0])) {
            pid = atoi(entry->d_name);
            
            // 构建cmdline文件路径
            snprintf(path, sizeof(path), "/proc/%s/cmdline", entry->d_name);
            
            fp = fopen(path, "r");
            if (fp != NULL) {
                if (fgets(buf, sizeof(buf), fp) != NULL) {
                    // 从完整路径中提取进程名
                    char *base_name = strrchr(buf, '/');
                    if (base_name != NULL) {
                        base_name++;  // 跳过'/'
                    } else {
                        base_name = buf;  // 如果没有路径分隔符，直接使用
                    }
                    
                    // 比较进程名
                    if (strcmp(base_name, process_name) == 0) {
                        fclose(fp);
                        closedir(dir);
                        return pid;
                    }
                }
                fclose(fp);
            }
        }
    }
    
    closedir(dir);
    return -1;
}


int main() {
	
    int numbers[DATA_BUFFER_SIZE];
    int new_num;
	
    // 设置HTTP头
    printf("Content-Type: application/json; charset=utf-8\r\n");
    printf("Access-Control-Allow-Origin: *\r\n");
    printf("\r\n"); // 空行结束头部
    
    log_info("开始处理系统信息请求");
    
    // 获取各项系统信息
    char *system_version =  "V1.0.0.0" ;// execute_command("uname -a");
    char *system_uptime = get_system_uptime();
    char *operation_mode = get_operation_mode();

	 // 读取现有数据
    read_numbers(numbers);
	 
    int cpu_usage = get_cpu_usage();
	new_num  =cpu_usage ;
	
  // 更新数据（循环覆盖）
    // 将数组左移，新数据放在最后
    for (int i = 0; i < DATA_BUFFER_SIZE   - 1; i++) {
        numbers[i] = numbers[i + 1];
    }	
	numbers[DATA_BUFFER_SIZE - 1] = new_num;
    // 保存到文件
    write_numbers(numbers);
    
    // 找出并打印最小值
    int min = find_min(numbers);
    cpu_usage = min ;

     
    int memory_usage = get_memory_usage();
    int ssd_usage = compute_disk_usage_df("/");
    int sd_usage = get_disk_usagesd("/mnt/usb/sda");
    
 
    // 构建JSON响应
    printf("{\n");
    printf("  \"system_version\": \"%s\",\n", system_version ? system_version : "未知");
    printf("  \"system_uptime\": \"%s\",\n", system_uptime);


  // 方法2：通过cmdline文件检测（推荐）
  //  int   pid = find_process_by_cmdline("packet_forwarder");  
  int   pid = find_process_by_cmdline("packet_forwarder");
    if (strcmp(operation_mode, "single") == 0) {
    
      if (pid != -1) {
     printf("  \"device_status\": \"正常\",\n");
     //   printf("找到进程 '%s'，PID: %d (通过cmdline文件)\n", target_process, pid);
    } else {
       printf("  \"device_status\": \"异常\",\n");

      //  printf("未找到进程 '%s' (通过cmdline文件)\n", target_process);
    }
        
    } else if (strcmp(operation_mode, "dual") == 0) {
    
        printf("  \"device_status\": \"正常\",\n");
    }
   
  

   
    printf("  \"operation_mode\": \"%s\",\n", operation_mode);
    printf("  \"cpu_usage\": \"%d\",\n", cpu_usage);
    printf("  \"memory_usage\": \"%d\",\n", memory_usage);
    printf("  \"ssd_usage\": \"%d\",\n", ssd_usage);
    printf("  \"sd_usage\": \"%d\",\n", sd_usage);
    
    // 根据工作模式生成网卡信息
    char interfaces_json[4096];
    if (strcmp(operation_mode, "single") == 0) {
        generate_single_port_interfaces(interfaces_json, sizeof(interfaces_json));
        printf("  \"network_interfaces\": %s\n", interfaces_json);
    } else if (strcmp(operation_mode, "dual") == 0) {
        generate_dual_port_interfaces(interfaces_json, sizeof(interfaces_json));
        printf("  \"network_interfaces\": %s\n", interfaces_json);
    } else {
        printf("  \"network_interfaces\": []\n");
    }
    
    printf("}\n");
    
	log_info(interfaces_json);
	
    // 记录日志
    char log_msg[512];
	 
    snprintf(log_msg, sizeof(log_msg), 
             "返回数据: CPU=%d%%, 内存=%d%%, SSD=%d%%, SD卡=%d%%, 模式=%s", 
             cpu_usage, memory_usage, ssd_usage, sd_usage, operation_mode);
    log_info(log_msg);
    
	 log_info("更新后的三个数字：");
	 snprintf(log_msg, sizeof(log_msg), "%d  %d %d  min = %d \n", numbers[0] ,numbers[1],numbers[2],min);
	 log_info ( log_msg ) ;
	 
    log_info("系统信息请求处理完成");
   
    return 0;
}
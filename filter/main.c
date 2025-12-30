#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pcap/pcap.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <time.h>
#include <sys/time.h>
#include <errno.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <linux/sockios.h>

 
#include <sys/socket.h>
#include <linux/if_packet.h>
#include <linux/if_ether.h>
#include <arpa/inet.h>

#include "cJSON.h"

#define MAX_INTERFACES 10
#define MAX_BRIDGES 4
#define CONFIG_FILE "filter_rule.json"
#define STORAGE_CONFIG_FILE "storage_config.json"
#define PCAP_SAVE_PATH "/mnt/usb/sda/pcapfile"
#define MAX_FILE_SIZE (2 * 1024 * 1024) // 2MB
#define DEFAULT_FILE_RETENTION_DAYS 7  // 默认保留天数
#define MAX_PACKET_SIZE 65535  // 支持最大65535字节的数据包
#define PCAP_BUFFER_SIZE (32 * 1024 * 1024)  // 增大到32MB缓冲区

 
//经过验证还是只能转发1458个字节的ping包 ； 

#define     FORWARD_USE_PACP  0  

// 全局变量 - 文件保留天数（从配置文件读取）
int g_file_retention_days = DEFAULT_FILE_RETENTION_DAYS;
// 全局变量 - SD卡是否可用
int g_sd_card_available = 0;

typedef struct {
    int index;
    char interface[32];
    char rule[256];
    pcap_t *handle;
    pcap_dumper_t *dumper;
    char current_filename[256];
    long current_file_size;
    time_t file_create_time;
    pthread_t thread_id;
    int running;
} interface_binding_t;

typedef struct {
    interface_binding_t bindings[MAX_INTERFACES];
    int count;
    pcap_t *forward_handle;
    char forward_interface[32];
    pthread_t cleanup_thread_id;
    int cleanup_running;
} capture_context_t;

capture_context_t g_ctx;

// 桥接相关配置（与原 bridge_manager.sh 保持一致）
static const char *BRIDGE_NAMES[MAX_BRIDGES] = {"br0", "br1", "br2", "br3"};

static void set_sd_led(int on) {
    FILE *fp = popen("i2cget -y -f 1 0x25 0x02", "r");
    if (!fp) return;
    char buf[64];
    unsigned int val = 0;
    if (fgets(buf, sizeof(buf), fp)) {
        // i2cget 输出通常为 0xXX
        val = (unsigned int)strtoul(buf, NULL, 0);
    }
    pclose(fp);
    if (on) {
        val |= (1u << 3);
    } else {
        val &= ~(1u << 3);
    }
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "i2cset -y -f 1 0x25 0x02 0x%02x", val & 0xFF);
    system(cmd);
}
static pthread_t sd_led_thread_id;
static int sd_led_running = 0;
static int sd_led_state = 0;
static unsigned long long sd_last_activity_ms = 0;

static unsigned long long get_ms() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (unsigned long long)tv.tv_sec * 1000ULL + (unsigned long long)tv.tv_usec / 1000ULL;
}

static void sd_led_notify_activity() {
    sd_last_activity_ms = get_ms();
}

static void* sd_led_thread(void* arg) {
    sd_led_running = 1;
    while (sd_led_running) {
        unsigned long long now = get_ms();
        int should_on = (now - sd_last_activity_ms) <= 200; // 活动后保持约200ms亮
        if (should_on && !sd_led_state) { set_sd_led(1); sd_led_state = 1; }
        else if (!should_on && sd_led_state) { set_sd_led(0); sd_led_state = 0; }
        usleep(50000); // 50ms 轮询
    }
    if (sd_led_state) { set_sd_led(0); sd_led_state = 0; }
    return NULL;
}
// ===== 轻量化：直接移植 proc/main.c 的桥管理方式（调用 bridge_manager.sh）=====
static const char *locate_bridge_manager_sh() {
    const char *candidates[] = {
        "./bridge_manager.sh",
        "../proc/bridge_manager.sh",
        "../cgi-bin/bridge_manager.sh"
    };
    for (size_t i = 0; i < sizeof(candidates)/sizeof(candidates[0]); i++) {
        if (access(candidates[i], F_OK) == 0) {
            return candidates[i];
        }
    }
    return NULL;
}

static const char *locate_interface_config_json() {
    const char *candidates[] = {
        "./interface_config.json",
        "../proc/interface_config.json",
        "../cgi-bin/interface_config.json"
    };
    for (size_t i = 0; i < sizeof(candidates)/sizeof(candidates[0]); i++) {
        if (access(candidates[i], F_OK) == 0) {
            return candidates[i];
        }
    }
    return NULL;
}

static int check_bridge_exists_simple(const char *bridge_name) {
    // 与 proc/main.c 的逻辑一致：通过存在 /sys/class/net/<br>/bridge 判断
    char path[256];
    snprintf(path, sizeof(path), "/sys/class/net/%s/bridge", bridge_name);
    return access(path, F_OK) == 0;
}

static void stop_existing_bridges_via_script(const char *script_path) {
    char cmd[256];
    for (int i = 0; i < MAX_BRIDGES; i++) {
        if (check_bridge_exists_simple(BRIDGE_NAMES[i])) {
            printf("Bridge %s: EXISTS\n", BRIDGE_NAMES[i]);
            snprintf(cmd, sizeof(cmd), "%s %s stop", script_path, BRIDGE_NAMES[i]);
            system(cmd);
        } else {
            printf("Bridge %s: NOT EXISTS\n", BRIDGE_NAMES[i]);
        }
    }
}

static void start_selected_bridges_via_script(const char *script_path,
                                              cJSON *traffic_bridges) {
    char cmd[256];
    printf("traffic_bridges: ");
    cJSON *bridge;
    cJSON_ArrayForEach(bridge, traffic_bridges) {
        if (cJSON_IsString(bridge) && bridge->valuestring) {
            printf("%s ", bridge->valuestring);
            snprintf(cmd, sizeof(cmd), "%s %s start", script_path, bridge->valuestring);
            system(cmd);
        }
    }
    printf("\n");
}

static void apply_bridges_by_interface_config_via_script() {
    const char *script_path = locate_bridge_manager_sh();
    if (!script_path) {
        fprintf(stderr, "bridge_manager.sh not found, skipping bridge operations.\n");
        return;
    }

    const char *config_path = locate_interface_config_json();
    if (!config_path) {
        fprintf(stderr, "interface_config.json not found, skipping bridge operations.\n");
        return;
    }

    FILE *file = fopen(config_path, "r");
    if (!file) {
        fprintf(stderr, "Cannot open %s\n", config_path);
        return;
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    char *json_data = (char*)malloc(file_size + 1);
    if (!json_data) { fclose(file); return; }
    fread(json_data, 1, file_size, file);
    json_data[file_size] = '\0';
    fclose(file);

    cJSON *root = cJSON_Parse(json_data);
    if (!root) { free(json_data); return; }

    cJSON *operation_mode   = cJSON_GetObjectItem(root, "operation_mode");
    cJSON *output_direction = cJSON_GetObjectItem(root, "output_direction");
    cJSON *target_ip        = cJSON_GetObjectItem(root, "target_ip");
    cJSON *target_mac       = cJSON_GetObjectItem(root, "target_mac");

    if (operation_mode && cJSON_IsString(operation_mode))
        printf("operation_mode: %s\n", operation_mode->valuestring);
    if (output_direction && cJSON_IsString(output_direction))
        printf("output_direction: %s\n", output_direction->valuestring);
    if (target_ip && cJSON_IsString(target_ip))
        printf("target_ip: %s\n", target_ip->valuestring);
    if (target_mac && cJSON_IsString(target_mac))
        printf("target_mac: %s\n", target_mac->valuestring);

    // 先关闭当前所有桥接对（与 proc/main.c 相同）
    stop_existing_bridges_via_script(script_path);

    // dual 模式下，按 traffic_bridges 启动选择的桥
    if (operation_mode && cJSON_IsString(operation_mode) &&
        strcmp(operation_mode->valuestring, "dual") == 0) {
        cJSON *traffic_bridges = cJSON_GetObjectItem(root, "traffic_bridges");
        if (traffic_bridges && cJSON_IsArray(traffic_bridges)) {
            start_selected_bridges_via_script(script_path, traffic_bridges);
        }
    }

    cJSON_Delete(root);
    free(json_data);
}

// 读取存储配置文件
int read_storage_config(const char *filename) {
    FILE *file = fopen(filename, "r");
    if (!file) {
        fprintf(stderr, "Warning: Could not open storage config file: %s, using default retention days: %d\n", 
                filename, DEFAULT_FILE_RETENTION_DAYS);
        g_file_retention_days = DEFAULT_FILE_RETENTION_DAYS;
        return -1;
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char *json_data = malloc(file_size + 1);
    if (!json_data) {
        fclose(file);
        return -1;
    }

    fread(json_data, 1, file_size, file);
    json_data[file_size] = '\0';
    fclose(file);

    cJSON *root = cJSON_Parse(json_data);
    if (!root) {
        fprintf(stderr, "Error parsing storage config JSON, using default retention days: %d\n", 
                DEFAULT_FILE_RETENTION_DAYS);
        free(json_data);
        g_file_retention_days = DEFAULT_FILE_RETENTION_DAYS;
        return -1;
    }

    cJSON *storage_period = cJSON_GetObjectItem(root, "storage_period");
    if (storage_period && cJSON_IsNumber(storage_period)) {
        g_file_retention_days = storage_period->valueint;
        printf("Loaded storage period from config: %d days\n", g_file_retention_days);
    } else {
        fprintf(stderr, "No storage_period found in config, using default: %d days\n", 
                DEFAULT_FILE_RETENTION_DAYS);
        g_file_retention_days = DEFAULT_FILE_RETENTION_DAYS;
    }

    cJSON_Delete(root);
    free(json_data);
    return 0;
}

// 检测SD卡是否可用
int check_sd_card_available() {
    int found = 0;
    for (char d = 'a'; d <= 'z'; d++) {
        char devpath[32];
        snprintf(devpath, sizeof(devpath), "/dev/sd%c1", d);
        if (access(devpath, F_OK) == 0) { found = 1; break; }
    }
    if (!found) {
        printf("SD card device not found\n");
        return 0;
    }
    
    // 检查挂载点是否存在
    struct stat st;
    if (stat("/mnt/usb", &st) == -1) {
        printf("Mount point /mnt/usb does not exist\n");
        return 0;
    }
    #if 0
    // 尝试挂载SD卡
    printf("Attempting to mount SD card...\n");
    int mount_result = system("mount /dev/sda1 /mnt/usb 2>/dev/null");
    
    if (mount_result != 0) {
        // 挂载失败，检查是否已经挂载
        FILE *mounts = fopen("/proc/mounts", "r");
        if (!mounts) {
            printf("Cannot open /proc/mounts to check mount status\n");
            return 0;
        }
        
        char line[256];
        int already_mounted = 0;
        while (fgets(line, sizeof(line), mounts)) {
            if (strstr(line, "/dev/sdb") && strstr(line, "/mnt/sd")) {
                already_mounted = 1;
                break;
            }
        }
        fclose(mounts);
        
        if (!already_mounted) {
            printf("SD card mount failed and not already mounted\n");
            return 0;
        }
    }
    #endif 
    // 检查挂载点是否可写
    if (access("/mnt/usb", W_OK) != 0) {
        printf("SD card mount point is not writable\n");
        return 0;
    }
    
    printf("SD card is available and mounted at /mnt/usb\n");
    return 1;
}

// 创建目录
int create_directory(const char *path) {
    struct stat st = {0};
    if (stat(path, &st) == -1) {
        if (mkdir(path, 0755) == -1) {
            fprintf(stderr, "Error creating directory %s: %s\n", path, strerror(errno));
            return -1;
        }
        printf("Created directory: %s\n", path);
    }
    return 0;
}

// 生成文件名：网口名称+年月日时分秒.pcap
void generate_filename(char *buffer, size_t buffer_size, const char *interface) {
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    
    snprintf(buffer, buffer_size, "%s/%s_%04d%02d%02d%02d%02d%02d.pcap",
             PCAP_SAVE_PATH, interface,
             tm_info->tm_year + 1900, tm_info->tm_mon + 1, tm_info->tm_mday,
             tm_info->tm_hour, tm_info->tm_min, tm_info->tm_sec);
}

// 创建新的pcap文件
int create_new_pcap_file(interface_binding_t *binding) {
    if (!g_sd_card_available) {
        return 0; // SD卡不可用，不创建文件
    }
    
    if (binding->dumper) {
        pcap_dump_close(binding->dumper);
        binding->dumper = NULL;
    }
    
    generate_filename(binding->current_filename, sizeof(binding->current_filename), 
                     binding->interface);
    
    binding->dumper = pcap_dump_open(binding->handle, binding->current_filename);
    if (!binding->dumper) {
        fprintf(stderr, "Error creating pcap file %s: %s\n", 
                binding->current_filename, pcap_geterr(binding->handle));
        return -1;
    }
    
    binding->current_file_size = 0;
    binding->file_create_time = time(NULL);
    
    printf("Created new pcap file: %s\n", binding->current_filename);
    return 0;
}

// 检查文件大小并决定是否创建新文件
int check_file_size(interface_binding_t *binding) {
    if (!g_sd_card_available) {
        return 0; // SD卡不可用，不检查文件大小
    }
    
    if (binding->current_file_size >= MAX_FILE_SIZE) {
        printf("File %s reached size limit (%ld bytes), creating new file\n",
               binding->current_filename, binding->current_file_size);
        return create_new_pcap_file(binding);
    }
    return 0;
}

// 删除超过指定天数的文件
void cleanup_old_files() {
    if (!g_sd_card_available) {
        return; // SD卡不可用，不清理文件
    }
    
    DIR *dir;
    struct dirent *entry;
    struct stat file_stat;
    char filepath[512];
    time_t now = time(NULL);
    
    dir = opendir(PCAP_SAVE_PATH);
    if (!dir) {
        fprintf(stderr, "Error opening directory %s: %s\n", PCAP_SAVE_PATH, strerror(errno));
        return;
    }
    
    int deleted_count = 0;
    while ((entry = readdir(dir)) != NULL) {
        if (strstr(entry->d_name, ".pcap") == NULL) {
            continue;
        }
        
        snprintf(filepath, sizeof(filepath), "%s/%s", PCAP_SAVE_PATH, entry->d_name);
        
        if (stat(filepath, &file_stat) == 0) {
            double days_old = difftime(now, file_stat.st_mtime) / (60 * 60 * 24);
            
            if (days_old > g_file_retention_days) {
                if (remove(filepath) == 0) {
                    printf("Deleted old file: %s (%.1f days old, retention: %d days)\n", 
                           entry->d_name, days_old, g_file_retention_days);
                    deleted_count++;
                } else {
                    fprintf(stderr, "Error deleting file %s: %s\n", filepath, strerror(errno));
                }
            }
        }
    }
    
    closedir(dir);
    if (deleted_count > 0) {
        printf("Cleaned up %d old pcap files (retention: %d days)\n", 
               deleted_count, g_file_retention_days);
    }
}

// 清理线程函数
void *cleanup_thread(void *arg) {
    printf("Cleanup thread started, will run every hour (retention: %d days)\n", 
           g_file_retention_days);
    
    cleanup_old_files();
    while (g_ctx.cleanup_running) {
        sleep(3600); // 每小时运行一次
        cleanup_old_files();
    }
    
    return NULL;
}

// 读取JSON配置文件
int read_config_file(const char *filename, capture_context_t *ctx) {
    FILE *file = fopen(filename, "r");
    if (!file) {
        fprintf(stderr, "Error opening config file: %s\n", filename);
        return -1;
    }

    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char *json_data = malloc(file_size + 1);
    if (!json_data) {
        fclose(file);
        return -1;
    }

    fread(json_data, 1, file_size, file);
    json_data[file_size] = '\0';
    fclose(file);

    cJSON *root = cJSON_Parse(json_data);
    if (!root) {
        fprintf(stderr, "Error parsing JSON\n");
        free(json_data);
        return -1;
    }

    cJSON *bindings = cJSON_GetObjectItem(root, "bindings");
    if (!bindings) {
        fprintf(stderr, "No bindings found in config\n");
        cJSON_Delete(root);
        free(json_data);
        return -1;
    }

    ctx->count = 0;
    cJSON *binding;
    cJSON_ArrayForEach(binding, bindings) {
        if (ctx->count >= MAX_INTERFACES) {
            fprintf(stderr, "Too many bindings, maximum is %d\n", MAX_INTERFACES);
            break;
        }

        interface_binding_t *ib = &ctx->bindings[ctx->count];
        
        cJSON *index = cJSON_GetObjectItem(binding, "index");
        cJSON *interface = cJSON_GetObjectItem(binding, "interface");
        cJSON *rule = cJSON_GetObjectItem(binding, "rule");

        if (index && interface && rule) {
            ib->index = index->valueint;
            strncpy(ib->interface, interface->valuestring, sizeof(ib->interface) - 1);
            strncpy(ib->rule, rule->valuestring, sizeof(ib->rule) - 1);
            ib->handle = NULL;
            ib->dumper = NULL;
            ib->current_file_size = 0;
            ib->running = 0;
            
			if(!strcmp(ib->interface,"ETH0"))  strncpy(ib->interface, "enp1s0f2", sizeof(ib->interface) - 1);
			if(!strcmp(ib->interface,"ETH1"))  strncpy(ib->interface, "enp1s0f0", sizeof(ib->interface) - 1);	
			if(!strcmp(ib->interface,"ETH2"))  strncpy(ib->interface, "fm1-mac5", sizeof(ib->interface) - 1);
			if(!strcmp(ib->interface,"ETH3"))  strncpy(ib->interface, "fm1-mac1", sizeof(ib->interface) - 1);
			if(!strcmp(ib->interface,"ETH4"))  strncpy(ib->interface, "enp1s0f3", sizeof(ib->interface) - 1);
			if(!strcmp(ib->interface,"ETH5"))  strncpy(ib->interface, "enp1s0f1", sizeof(ib->interface) - 1);
			if(!strcmp(ib->interface,"ETH6"))  strncpy(ib->interface, "fm1-mac6", sizeof(ib->interface) - 1);
			if(!strcmp(ib->interface,"ETH7"))  strncpy(ib->interface, "fm1-mac2", sizeof(ib->interface) - 1);
		 
            printf("Loaded binding %d: interface=%s, rule=%s\n", 
                   ib->index, ib->interface, ib->rule);
            ctx->count++;
        }
    }

    cJSON_Delete(root);
    free(json_data);
    return ctx->count;
}

// 获取接口MTU
int get_interface_mtu(const char *interface) {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("socket");
        return -1;
    }
    
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, interface, IFNAMSIZ - 1);
    
    if (ioctl(sock, SIOCGIFMTU, &ifr) < 0) {
        perror("ioctl SIOCGIFMTU");
        close(sock);
        return -1;
    }
    
    close(sock);
    return ifr.ifr_mtu;
}

// 设置接口MTU（需要root权限）
int set_interface_mtu(const char *interface, int mtu) {
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("socket");
        return -1;
    }
    
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, interface, IFNAMSIZ - 1);
    ifr.ifr_mtu = mtu;
    
    if (ioctl(sock, SIOCSIFMTU, &ifr) < 0) {
        perror("ioctl SIOCSIFMTU");
        close(sock);
        return -1;
    }
    
    close(sock);
    return 0;
}

// 配置pcap参数以支持大包
int configure_pcap_for_large_packets(pcap_t *handle, const char *interface) {
    int ret;
    
    // 设置snaplen为65535以捕获完整数据包
    ret = pcap_set_snaplen(handle, MAX_PACKET_SIZE);
    if (ret != 0) {
        fprintf(stderr, "Warning: Could not set snaplen for %s: %s\n", 
                interface, pcap_geterr(handle));
    }
    
    // 设置更大的缓冲区大小
    ret = pcap_set_buffer_size(handle, PCAP_BUFFER_SIZE);
    if (ret != 0) {
        fprintf(stderr, "Warning: Could not set buffer size for %s: %s\n", 
                interface, pcap_geterr(handle));
    }
    
    // 设置立即模式（减少延迟）
    ret = pcap_set_immediate_mode(handle, 1);
    if (ret != 0) {
        fprintf(stderr, "Warning: Could not set immediate mode for %s: %s\n", 
                interface, pcap_geterr(handle));
    }
    
    // 设置更长的超时时间
    ret = pcap_set_timeout(handle, 100); // 100毫秒超时
    if (ret != 0) {
        fprintf(stderr, "Warning: Could not set timeout for %s: %s\n", 
                interface, pcap_geterr(handle));
    }
    
    // 尝试设置混杂模式（可能有助于大包处理）
    if (pcap_set_promisc(handle, 1) != 0) {
        fprintf(stderr, "Warning: Could not set promiscuous mode for %s: %s\n",
                interface, pcap_geterr(handle));
    }
    
    return 0;
}


// 全局发送套接字和地址结构
int sock_send;
struct sockaddr_ll saddr;
// 初始化发送套接字
int init_send_socket() {
    struct ifreq ifr;
    char *NetInterface = "fm1-mac4";
    sock_send = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if(sock_send < 0) {
        perror("发送套接字创建失败");
        return -1;
    }
    
    // 设置发送接口为eth8
    memset(&ifr, 0, sizeof(ifr));
	printf("Tx ifname:%s \n",NetInterface);
    strncpy(ifr.ifr_name, NetInterface, IFNAMSIZ);
    if(ioctl(sock_send, SIOCGIFINDEX, &ifr) < 0) {
        perror("获取fm1-mac4接口索引失败");
        close(sock_send);
        return -1;
    }
    
    memset(&saddr, 0, sizeof(saddr));
    saddr.sll_family = AF_PACKET;
    saddr.sll_ifindex = ifr.ifr_ifindex;
    saddr.sll_halen = ETH_ALEN;
    

	//获取接口MTU 
	int mtu =0 ;
	socklen_t  len = sizeof(mtu);
    getsockopt(sock_send ,IPPROTO_IP,IP_MTU,&mtu,&len);
	printf("Interface %s MTU =%d \n",NetInterface,mtu);
	
	//增加缓冲区大小 
	int buf_size =65535 ; //64KB
	setsockopt(sock_send ,IPPROTO_IP,SO_SNDBUF,&buf_size,sizeof(buf_size));

	//正确处理IP分片
	int on =1 ;
	setsockopt(sock_send ,IPPROTO_IP,IP_HDRINCL,&on,sizeof(on));

    return 0;
}

#if FORWARD_USE_PACP 
 
// 转发数据包 - 增强版本
void forward_packet(const u_char *packet, int length) {
    if (!g_ctx.forward_handle) {
        return;
    }
    
    // 检查数据包长度
    if (length > MAX_PACKET_SIZE) {
        fprintf(stderr, "Packet too large to forward: %d bytes (max: %d)\n", 
                length, MAX_PACKET_SIZE);
        return;
    }
    
    // 使用pcap_sendpacket发送数据包
    int ret = pcap_sendpacket(g_ctx.forward_handle, packet, length);
    if (ret != 0) {
        // 如果发送失败，尝试使用pcap_inject（可能更可靠）
        ret = pcap_inject(g_ctx.forward_handle, packet, length);
        if (ret != length) {
            fprintf(stderr, "Error forwarding packet (%d bytes): %s (inject returned %d)\n", 
                    length, pcap_geterr(g_ctx.forward_handle), ret);
            
            // 如果是大包失败，提供诊断信息
            if (length > 1500) {
                fprintf(stderr, "Large packet forwarding issue detected.\n");
                fprintf(stderr, "Possible solutions:\n");
                fprintf(stderr, "1. Check MTU on forward interface (current: %d)\n", 
                        get_interface_mtu(g_ctx.forward_interface));
                fprintf(stderr, "2. Ensure jumbo frames are enabled if needed\n");
                fprintf(stderr, "3. Check driver and kernel limitations\n");
            }
        } else {
            // pcap_inject成功
            if (length > 1500) {
                printf("Successfully forwarded large packet: %d bytes\n", length);
            }
        }
    } else {
        // pcap_sendpacket成功
        if (length > 1500) {
            printf("Successfully forwarded large packet: %d bytes\n", length);
        }
    }
}

#else 

// 套接字 转发数据包
void forward_packet(const u_char *buffer, int data_size)
{
	// 通过eth8发送数据包
	if(sendto(sock_send, buffer, data_size, 0, (struct sockaddr*)&saddr, sizeof(saddr)) < 0) {
		perror("发送数据包失败");
	}
}

#endif 


// 数据包处理回调函数
void packet_handler(u_char *user, const struct pcap_pkthdr *h, const u_char *packet) {
    interface_binding_t *binding = (interface_binding_t *)user;
    
    // 检查数据包长度
    if (h->caplen < h->len) {
        printf("[Binding %d] Warning: Captured %d bytes of %d byte packet from %s\n", 
               binding->index, h->caplen, h->len, binding->interface);
    } else {
        printf("[Binding %d] Captured full packet from %s: %d bytes (file: %ld bytes)\n", 
               binding->index, binding->interface, h->len, binding->current_file_size);
    }
    
    // 保存到pcap文件（仅在SD卡可用时）
    if (g_sd_card_available && binding->dumper) {
        pcap_dump((u_char*)binding->dumper, h, packet);
        sd_led_notify_activity();
        binding->current_file_size += sizeof(struct pcap_pkthdr) + h->caplen;
        
        // 检查文件大小，如果超过限制则创建新文件
        check_file_size(binding);
    }
    
    // 转发数据包
    forward_packet(packet, h->len);
}

// 捕获线程函数
void *capture_thread(void *arg) {
    interface_binding_t *binding = (interface_binding_t *)arg;
    char errbuf[PCAP_ERRBUF_SIZE];
    struct bpf_program fp;
    bpf_u_int32 net, mask;
    
    printf("Starting capture on %s with filter: %s\n", 
           binding->interface, binding->rule);
    
    // 获取网络掩码
    if (pcap_lookupnet(binding->interface, &net, &mask, errbuf) == -1) {
        fprintf(stderr, "Couldn't get netmask for device %s: %s\n", 
                binding->interface, errbuf);
        net = 0;
        mask = 0;
    }
    
    // 打开网络接口，设置snaplen为65535
    binding->handle = pcap_open_live(binding->interface, MAX_PACKET_SIZE, 1, 100, errbuf);
    if (!binding->handle) {
        fprintf(stderr, "Couldn't open device %s: %s\n", binding->interface, errbuf);
        return NULL;
    }
    
    // 配置pcap参数以支持大包
    configure_pcap_for_large_packets(binding->handle, binding->interface);
    
    // 获取实际配置的参数
    int snaplen = pcap_snapshot(binding->handle);
    printf("Interface %s configured with snaplen: %d\n", binding->interface, snaplen);
	
	//不是null  
    if(strcmp(binding->rule,"null")) 
	{
		// 编译和设置过滤器
		if (pcap_compile(binding->handle, &fp, binding->rule, 0, net) == -1) {
			fprintf(stderr, "Couldn't parse filter %s: %s\n", 
					binding->rule, pcap_geterr(binding->handle));
			pcap_close(binding->handle);
			return NULL;
		}
		
		if (pcap_setfilter(binding->handle, &fp) == -1) {
			fprintf(stderr, "Couldn't install filter %s: %s\n", 
					binding->rule, pcap_geterr(binding->handle));
			pcap_close(binding->handle);
			return NULL;
		}
    }
    
    // 仅在SD卡可用时创建pcap文件
    if (g_sd_card_available) {
        if (create_new_pcap_file(binding) != 0) {
            fprintf(stderr, "Failed to create pcap file for %s\n", binding->interface);
            pcap_close(binding->handle);
            return NULL;
        }
    } else {
        printf("SD card not available, pcap files will not be saved for %s\n", binding->interface);
    }
    
    binding->running = 1;
    
    // 开始捕获数据包
    printf("Capture thread for %s is running...\n", binding->interface);
    pcap_loop(binding->handle, 0, packet_handler, (u_char*)binding);
    
    // 清理资源
    if (binding->dumper) {
        pcap_dump_close(binding->dumper);
        binding->dumper = NULL;
    }
    
    pcap_close(binding->handle);
    binding->handle = NULL;
    
    printf("Capture thread for %s has stopped.\n", binding->interface);
    return NULL;
}

// 初始化转发接口
int init_forward_interface(const char *interface) {
    char errbuf[PCAP_ERRBUF_SIZE];
    
    strncpy(g_ctx.forward_interface, interface, sizeof(g_ctx.forward_interface) - 1);
    
    // 检查并设置MTU
    int current_mtu = get_interface_mtu(interface);
    if (current_mtu > 0) {
        printf("Current MTU for %s: %d\n", interface, current_mtu);
        
        // 如果MTU小于9000，尝试设置为9000以支持大包
        if (current_mtu < 9000) {
            printf("Attempting to set MTU to 9000 for jumbo frames support...\n");
            if (set_interface_mtu(interface, 9000) == 0) {
                printf("Successfully set MTU to 9000 for %s\n", interface);
            } else {
                printf("Warning: Could not set MTU to 9000, using current MTU: %d\n", current_mtu);
                printf("Large packets may not be forwarded correctly.\n");
            }
        }
    } else {
        printf("Warning: Could not determine MTU for %s\n", interface);
    }
    
    // 转发接口也需要支持大包
    g_ctx.forward_handle = pcap_open_live(interface, MAX_PACKET_SIZE, 1, 100, errbuf);
    if (!g_ctx.forward_handle) {
        fprintf(stderr, "Couldn't open forward device %s: %s\n", interface, errbuf);
        return -1;
    }
    
    // 配置转发接口
    configure_pcap_for_large_packets(g_ctx.forward_handle, interface);
    
    printf("Forward interface initialized: %s (snaplen: %d)\n", 
           interface, pcap_snapshot(g_ctx.forward_handle));
    return 0;
}

// 启动所有捕获线程
int start_all_captures() {
    for (int i = 0; i < g_ctx.count; i++) {
        if (pthread_create(&g_ctx.bindings[i].thread_id, NULL, 
                          capture_thread, &g_ctx.bindings[i]) != 0) {
            fprintf(stderr, "Error creating thread for binding %d\n", i);
            return -1;
        }
        // 给线程一点启动时间
        usleep(100000);
    }
    return 0;
}

// 停止所有捕获
void stop_all_captures() {
    printf("\nStopping all captures...\n");
    
    // 停止清理线程
    g_ctx.cleanup_running = 0;
    if (g_ctx.cleanup_thread_id) {
        pthread_join(g_ctx.cleanup_thread_id, NULL);
    }
    sd_led_running = 0;
    if (sd_led_thread_id) {
        pthread_join(sd_led_thread_id, NULL);
    }
    
    for (int i = 0; i < g_ctx.count; i++) {
        if (g_ctx.bindings[i].handle && g_ctx.bindings[i].running) {
            pcap_breakloop(g_ctx.bindings[i].handle);
            g_ctx.bindings[i].running = 0;
        }
    }
    
    // 等待所有线程结束
    for (int i = 0; i < g_ctx.count; i++) {
        if (g_ctx.bindings[i].thread_id) {
            pthread_join(g_ctx.bindings[i].thread_id, NULL);
        }
    }
    
    if (g_ctx.forward_handle) {
        pcap_close(g_ctx.forward_handle);
        g_ctx.forward_handle = NULL;
    }
}

// 信号处理函数
void signal_handler(int sig) {
    printf("\nReceived signal %d, shutting down...\n", sig);
    stop_all_captures();
    // 轻量化：退出时也按脚本关闭桥接
    const char *script_path = locate_bridge_manager_sh();
    if (script_path) {
        stop_existing_bridges_via_script(script_path);
    }
    exit(0);
}

// 显示系统信息
void display_system_info() {
    printf("=== Packet Capture System Info ===\n");
    printf("Max packet size: %d bytes\n", MAX_PACKET_SIZE);
    printf("Pcap buffer size: %d MB\n", PCAP_BUFFER_SIZE / (1024 * 1024));
    printf("File size limit: %d MB\n", MAX_FILE_SIZE / (1024 * 1024));
    printf("File retention: %d days\n", g_file_retention_days);
    printf("Save path: %s\n", PCAP_SAVE_PATH);
    printf("SD card available: %s\n", g_sd_card_available ? "Yes" : "No");
    printf("==================================\n");
}

// 检查系统配置
void check_system_configuration() {
    printf("=== System Configuration Check ===\n");
    
    // 检查最大MTU支持
    FILE *mtu_max = fopen("/sys/class/net/fma-mac4/mtu", "r");
    if (mtu_max) {
        char buf[32];
        if (fgets(buf, sizeof(buf), mtu_max)) {
            printf("Forward interface fma-mac4 supports MTU up to: %s", buf);
        }
        fclose(mtu_max);
    }
    
    printf("=== End Configuration Check ===\n");
}

int main() {
    // 设置信号处理
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    // 初始化上下文
    memset(&g_ctx, 0, sizeof(g_ctx));
    g_ctx.cleanup_running = 1;
    
    // 读取存储配置文件
    read_storage_config(STORAGE_CONFIG_FILE);
    
    // 检测SD卡
    g_sd_card_available = check_sd_card_available();
    
    // 显示系统信息
    display_system_info();
    
    // 检查系统配置
    check_system_configuration();
    
    // 仅在SD卡可用时创建保存目录
    if (g_sd_card_available) {
        if (create_directory(PCAP_SAVE_PATH) != 0) {
            printf("Warning: Could not create save directory, pcap files will not be saved\n");
            g_sd_card_available = 0;
        }
    } else {
        printf("SD card not available, pcap files will not be saved\n");
    }
    
    // 读取配置文件
    if (read_config_file(CONFIG_FILE, &g_ctx) <= 0) {
        fprintf(stderr, "Failed to load configuration\n");
        return 1;
    }
    
    printf("Loaded %d binding rules\n", g_ctx.count);
    // 轻量化：直接调用 bridge_manager.sh 完成桥管理（移植自 proc/main.c）
    apply_bridges_by_interface_config_via_script();
    
  
     #if FORWARD_USE_PACP
    // 初始化转发接口
    if (init_forward_interface("fm1-mac4") != 0) {
        fprintf(stderr, "Failed to initialize forward interface\n");
        return 1;
    }
    #else
	init_send_socket();
	
	#endif 
    
    // 仅在SD卡可用时启动清理线程
    if (g_sd_card_available) {
        if (pthread_create(&g_ctx.cleanup_thread_id, NULL, cleanup_thread, NULL) != 0) {
            fprintf(stderr, "Error creating cleanup thread\n");
            stop_all_captures();
            return 1;
        }
        if (pthread_create(&sd_led_thread_id, NULL, sd_led_thread, NULL) != 0) {
            fprintf(stderr, "Error creating SD LED thread\n");
        }
    } else {
        printf("Cleanup thread not started (SD card not available)\n");
    }
    
    // 启动所有捕获
    if (start_all_captures() != 0) {
        fprintf(stderr, "Failed to start captures\n");
        stop_all_captures();
        return 1;
    }
    
    printf("\nAll captures started successfully!\n");
    printf("Press Ctrl+C to stop.\n");
    printf("Monitoring %d interfaces for large packets (up to %d bytes)...\n", 
           g_ctx.count, MAX_PACKET_SIZE);
    printf("Pcap file storage: %s\n", g_sd_card_available ? "Enabled" : "Disabled");
    
    // 主线程等待
    while (1) {
        sleep(5); // 每5秒检查一次
        
        // 检查是否有线程异常退出
        int all_running = 1;
        for (int i = 0; i < g_ctx.count; i++) {
            if (!g_ctx.bindings[i].running && g_ctx.bindings[i].thread_id) {
                fprintf(stderr, "Capture thread for %s has stopped unexpectedly\n", 
                       g_ctx.bindings[i].interface);
                all_running = 0;
            }
        }
        
        // 如果部分线程停止，继续运行其余线程，避免整体停机
        if (!all_running) {
            fprintf(stderr, "Some capture threads have stopped, continuing with remaining captures...\n");
        }
        
        // 显示运行状态
        static int counter = 0;
        if (++counter % 12 == 0) { // 每分钟显示一次状态
            printf("System running normally... (%d minutes)\n", counter / 12);
            printf("  - SD card: %s\n", g_sd_card_available ? "Available" : "Not available");
            printf("  - File retention: %d days\n", g_file_retention_days);
        }
    }
    
    stop_all_captures();
    return 0;
}
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <errno.h>
#include "write_alert.h"
#include "write_log.h"

#define MAX_INTERFACES 10
#define MAX_IFNAME_LEN 16
#define ALERT_INTERVAL 3    // 告警间隔
#define LOG_INTERVAL 3       // 日志间隔
#define CHECK_INTERVAL 3      // 3秒检测间隔

// 网卡名称映射表
typedef struct {
    char friendly_name[8];  // ETH0, ETH1, etc.
    char real_name[MAX_IFNAME_LEN];  // 实际网卡名称
} interface_mapping;

static interface_mapping eth_mapping[] = {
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

#define ETH_MAPPING_COUNT (sizeof(eth_mapping) / sizeof(eth_mapping[0]))

// 网卡状态记录结构
typedef struct {
    char ifname[MAX_IFNAME_LEN];
    int last_status;           // 上次状态 (1=up, 0=down)
    time_t status_change_time; // 状态变化时间
    time_t last_alert_time;    // 上次告警时间
    time_t last_log_time;      // 上次日志时间
    int consecutive_down_count; // 连续断开次数
    int is_active;             // 是否激活监控
} interface_record;

// 全局变量
static interface_record interfaces[MAX_INTERFACES];
static int interface_count = 0;

// 获取网卡状态
int get_interface_status(const char *ifname) {
    int sockfd;
    struct ifreq ifr;

    sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) {
        return 0;
    }

    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);

    if (ioctl(sockfd, SIOCGIFFLAGS, &ifr) < 0) {
        close(sockfd);
        return 0;
    }

    close(sockfd);
    return (ifr.ifr_flags & IFF_UP) && (ifr.ifr_flags & IFF_RUNNING);
}

// 根据实际网卡名称获取友好名称
const char* get_friendly_name(const char *real_name) {
    for (int i = 0; i < ETH_MAPPING_COUNT; i++) {
        if (strcmp(eth_mapping[i].real_name, real_name) == 0) {
            return eth_mapping[i].friendly_name;
        }
    }
    return real_name;  // 如果没找到映射，返回原名称
}

// 添加监控的网卡
int add_interface(const char *ifname) {
    if (interface_count >= MAX_INTERFACES) {
        fprintf(stderr, "错误: 超过最大监控网卡数量 %d\n", MAX_INTERFACES);
        return -1;
    }

    // 检查是否已存在
    for (int i = 0; i < interface_count; i++) {
        if (strcmp(interfaces[i].ifname, ifname) == 0) {
            interfaces[i].is_active = 1;
            return i;
        }
    }

    // 添加新的网卡记录
    interface_record *record = &interfaces[interface_count];
    strncpy(record->ifname, ifname, MAX_IFNAME_LEN - 1);
    record->ifname[MAX_IFNAME_LEN - 1] = '\0';
    record->last_status = -1;  // 初始状态未知
    record->status_change_time = time(NULL);
    record->last_alert_time = 0;
    record->last_log_time = 0;
    record->consecutive_down_count = 0;
    record->is_active = 1;

    interface_count++;
    printf("添加网卡监控: %s\n", ifname);
    return interface_count - 1;
}

// 检测单个网卡状态并处理告警/日志
// 获取中国时区时间字符串的简化版本
const char* get_current_time_string() {
    static char time_str[32];
    get_china_time_string(time_str, sizeof(time_str), NULL);
    return time_str;
}

void check_interface_status(interface_record *record) {
    if (!record->is_active) {
        return;
    }

    int current_status = get_interface_status(record->ifname);
    time_t current_time = time(NULL);

    // 状态变化检测
    if (record->last_status != current_status) {
        printf("[%s] 网卡 %s 状态变化: %s -> %s\n", 
               get_current_time_string(), get_friendly_name(record->ifname),
               (record->last_status == 1) ? "UP" : (record->last_status == 0) ? "DOWN" : "UNKNOWN",
               current_status ? "UP" : "DOWN");

        // 只有从连接状态(1)变为断开状态(0)时才写入告警和日志
        if (record->last_status == 1 && current_status == 0) {
            // 网卡从连接变为断开 - 发送告警和日志
            char alert_msg[256];
            snprintf(alert_msg, sizeof(alert_msg), "网卡 %s 断开连接", get_friendly_name(record->ifname));
            add_alert(alert_msg, "low", "网卡掉线告警", NULL);
            record->last_alert_time = current_time;

            char log_msg[256];
            snprintf(log_msg, sizeof(log_msg), "网卡 %s 状态变为断开", get_friendly_name(record->ifname));
            write_crsc_log(CRSC_DEFAULT_LOG_PATH, 50, "CRSC", "IFW", "system", 2, NULL, "SYSLOG(1)", log_msg, NULL);
            record->last_log_time = current_time;

            printf("[%s] 网卡 %s 断开，已发送告警和日志\n", 
                   get_current_time_string(), get_friendly_name(record->ifname));
        } else if (current_status == 1) {
            // 网卡恢复连接 - 只记录状态变化，不写日志
            printf("[%s] 网卡 %s 恢复正常\n", 
                   get_current_time_string(), get_friendly_name(record->ifname));
        } else if (record->last_status == -1 && current_status == 0) {
            // 第一次检测到断开状态 - 只记录状态，不写告警和日志
            printf("[%s] 网卡 %s 初始状态为断开\n", 
                   get_current_time_string(), get_friendly_name(record->ifname));
        }

        record->last_status = current_status;
        record->status_change_time = current_time;
        record->consecutive_down_count = current_status ? 0 : 1;
    } else if (!current_status) {
        // 网卡持续断开状态 - 只更新计数，不发送告警和日志
        record->consecutive_down_count++;
    }
}

// 守护进程化
void daemonize() {
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "fork失败: %s\n", strerror(errno));
        exit(1);
    }
    if (pid > 0) {
        // 父进程退出
        printf("网卡监控守护进程启动，PID: %d\n", pid);
        exit(0);
    }

    // 子进程继续
    if (setsid() < 0) {
        fprintf(stderr, "setsid失败: %s\n", strerror(errno));
        exit(1);
    }

    // 改变工作目录
    chdir("/");

    // 关闭标准输入输出（可选，这里保留用于调试）
    // close(STDIN_FILENO);
    // close(STDOUT_FILENO);
    // close(STDERR_FILENO);
}

// 显示使用帮助
void show_usage(const char *program_name) {
    printf("用法: %s [选项] <网卡名1> [网卡名2] ...\n", program_name);
    printf("选项:\n");
    printf("  -d, --daemon    以守护进程模式运行\n");
    printf("  -h, --help      显示此帮助信息\n");
    printf("  -i <秒数>       设置检测间隔 (默认: %d 秒)\n", CHECK_INTERVAL);
    printf("\n");
    printf("示例:\n");
    printf("  %s eth0 eth1           # 监控 eth0 和 eth1\n", program_name);
    printf("  %s -d br0 br1          # 以守护进程模式监控 br0 和 br1\n", program_name);
    printf("  %s -i 10 enp1s0f0      # 每10秒检测一次 enp1s0f0\n", program_name);
}

int main(int argc, char *argv[]) {
    int daemon_mode = 0;
    int check_interval = CHECK_INTERVAL;
    int opt_index = 1;

    // 解析命令行参数
    while (opt_index < argc) {
        if (strcmp(argv[opt_index], "-d") == 0 || strcmp(argv[opt_index], "--daemon") == 0) {
            daemon_mode = 1;
            opt_index++;
        } else if (strcmp(argv[opt_index], "-h") == 0 || strcmp(argv[opt_index], "--help") == 0) {
            show_usage(argv[0]);
            return 0;
        } else if (strcmp(argv[opt_index], "-i") == 0) {
            if (opt_index + 1 < argc) {
                check_interval = atoi(argv[opt_index + 1]);
                if (check_interval <= 0) {
                    fprintf(stderr, "错误: 检测间隔必须大于0\n");
                    return 1;
                }
                opt_index += 2;
            } else {
                fprintf(stderr, "错误: -i 选项需要指定间隔秒数\n");
                return 1;
            }
        } else {
            opt_index++;
        }
    }



    // 直接添加九个网口进行监控
    const char* interfaces_to_monitor[] = {"fm1-mac1", "fm1-mac2", "fm1-mac4", "fm1-mac5", "fm1-mac6", "enp1s0f0", "enp1s0f1", "enp1s0f2", "enp1s0f3"};
    int num_interfaces = sizeof(interfaces_to_monitor) / sizeof(interfaces_to_monitor[0]);

    for (int i = 0; i < num_interfaces; i++) {
        if (add_interface(interfaces_to_monitor[i]) < 0) {
            fprintf(stderr, "警告: 无法添加网卡 %s 到监控列表\n", interfaces_to_monitor[i]);
        }
    }

    if (interface_count == 0) {
        fprintf(stderr, "错误: 没有可监控的网卡\n");
        return 1;
    }

    // 守护进程化
    if (daemon_mode) {
        daemonize();
    }

    printf("网卡监控程序启动，检测间隔: %d 秒\n", check_interval);
    printf("监控的网卡: ");
    for (int i = 0; i < interface_count; i++) {
        printf("%s ", get_friendly_name(interfaces[i].ifname));
    }
    printf("\n");

    // 主监控循环
    while (1) {
        for (int i = 0; i < interface_count; i++) {
            check_interface_status(&interfaces[i]);
        }
        sleep(check_interval);
    }
    return 0;
}
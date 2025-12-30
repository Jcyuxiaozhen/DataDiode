#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <linux/sockios.h>
#include <linux/ethtool.h>
#include <netinet/in.h>
#include <net/ethernet.h>
#include <errno.h>
#include <time.h>

// ===================== 核心配置（按需修改）=====================
#define CHECK_INTERVAL  5               // 检测间隔（秒），建议5-10秒
#define RX_CHECK_TIME   2               // 首次收包验证等待时间（秒）
#define RX_MIN_CHANGE   1               // 收包数最小变化量（>0=有数据）
#define IFACE_COUNT     4               // 固定网口数量（编译期常量）

// 待检测的网口列表（直接加/删，需同步修改IFACE_COUNT）
static const char *CHECK_IFACES[] = {"fm1-mac1", "fm1-mac2", "fm1-mac5", "fm1-mac6"};

// ===================== 每个网口的独立缓存 =====================
typedef struct {
    int first_check_done;  // 首次检测完成标记（0=未做，1=已做）
    int real_connected;    // 真实连接状态（0=未连，1=已连）
} IfaceCache;
static IfaceCache g_iface_cache[IFACE_COUNT] = {0};  // 现在用常量长度，无编译错误

// ===================== 控制台打印（带时间戳）=====================
void print_info(const char *format, ...) {
    va_list args;
    // 时间戳
    time_t now = time(NULL);
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", localtime(&now));

    // 控制台打印
    printf("[%s] ", time_str);
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    printf("\n");
}

// ===================== 基础检测函数 =====================
/**
 * 读取网口收包数（rx_packets）
 */
int get_rx_packets(const char *ifname, unsigned long long *packets) {
    char path[128];
    FILE *fp;
    snprintf(path, sizeof(path), "/sys/class/net/%s/statistics/rx_packets", ifname);
    
    fp = fopen(path, "r");
    if (!fp) {
        print_info("[%s] 读取收包数失败：%s", ifname, strerror(errno));
        return -1;
    }
    if (fscanf(fp, "%llu", packets) != 1) {
        print_info("[%s] 解析收包数失败", ifname);
        fclose(fp);
        return -1;
    }
    fclose(fp);
    return 0;
}

/**
 * 检测PHY物理链路状态（0=断，1=通，-1=失败）
 */
int check_phy_link(const char *ifname) {
    int fd, ret = -1;
    struct ifreq ifr;
    struct ethtool_value edata;

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        print_info("[%s] 创建socket失败：%s", ifname, strerror(errno));
        return -1;
    }

    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    edata.cmd = ETHTOOL_GLINK;
    ifr.ifr_data = (void *)&edata;

    if (ioctl(fd, SIOCETHTOOL, &ifr) >= 0) {
        ret = edata.data;
    } else {
        print_info("[%s] 获取PHY状态失败：%s", ifname, strerror(errno));
    }
    close(fd);
    return ret;
}

/**
 * 检测网口是否UP且有有效MAC（0=否，1=是，-1=失败）
 */
int check_if_up(const char *ifname) {
    int fd, ret = -1;
    struct ifreq ifr;

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        print_info("[%s] 创建socket失败：%s", ifname, strerror(errno));
        return -1;
    }

    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    if (ioctl(fd, SIOCGIFFLAGS, &ifr) >= 0) {
        // 检测网口是否UP+RUNNING
        if (!(ifr.ifr_flags & IFF_UP) || !(ifr.ifr_flags & IFF_RUNNING)) {
            ret = 0;
        } else {
            // 检测MAC是否非全0
            memset(&ifr, 0, sizeof(ifr));
            strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
            if (ioctl(fd, SIOCGIFHWADDR, &ifr) >= 0) {
                unsigned char *mac = (unsigned char *)ifr.ifr_hwaddr.sa_data;
                ret = (mac[0] || mac[1] || mac[2] || mac[3] || mac[4] || mac[5]) ? 1 : 0;
            } else {
                ret = 0;
            }
        }
    } else {
        print_info("[%s] 获取网口状态失败：%s", ifname, strerror(errno));
    }
    close(fd);
    return ret;
}

/**
 * 首次收包验证（仅执行一次）
 */
int check_rx_activity_once(const char *ifname) {
    unsigned long long rx1, rx2;
    if (get_rx_packets(ifname, &rx1) != 0) return -1;
    
    sleep(RX_CHECK_TIME);  // 等待2秒让网口收包
    
    if (get_rx_packets(ifname, &rx2) != 0) return -1;
    int change = (rx2 - rx1) >= RX_MIN_CHANGE ? 1 : 0;
    
    print_info("[%s] 收包验证：初始=%llu → 最终=%llu，变化=%llu → %s",
              ifname, rx1, rx2, rx2 - rx1, change ? "有数据" : "无数据");
    return change;
}

// ===================== 单个网口检测逻辑 =====================
void check_single_iface(const char *ifname, int idx) {
    int phy_link = check_phy_link(ifname);
    int if_up = check_if_up(ifname);

    // 场景1：网口DOWN/PHY断 → 重置缓存，标记未连接
    if (if_up == 0 || phy_link == 0) {
        g_iface_cache[idx].first_check_done = 0;
        g_iface_cache[idx].real_connected = 0;
        print_info("[%s] 状态：未连接（网口DOWN/PHY断开）", ifname);
        return;
    }

    // 场景2：网口UP+PHY通
    if (if_up == 1 && phy_link == 1) {
        // 首次检测 → 执行收包验证，缓存结果
        if (g_iface_cache[idx].first_check_done == 0) {
            print_info("[%s] 首次检测到UP，开始收包验证...", ifname);
            int rx_ret = check_rx_activity_once(ifname);
            if (rx_ret == -1) {
                print_info("[%s] 收包验证失败，标记为未连接", ifname);
                g_iface_cache[idx].real_connected = 0;
            } else {
                g_iface_cache[idx].real_connected = rx_ret;
            }
            g_iface_cache[idx].first_check_done = 1;
            print_info("[%s] 首次验证完成 → %s", ifname, 
                      g_iface_cache[idx].real_connected ? "已连接" : "未连接（假链路）");
        } 
        // 非首次检测 → 直接复用缓存
        else {
            print_info("[%s] 复用缓存 → %s", ifname, 
                      g_iface_cache[idx].real_connected ? "已连接" : "未连接（假链路）");
        }
    }
}

// ===================== 主循环（核心：一直跑）=====================
int main() {
    // 启动提示
    print_info("多网口持续检测程序启动，检测间隔=%d秒", CHECK_INTERVAL);
    print_info("待检测网口：%s、%s、%s、%s", 
              CHECK_IFACES[0], CHECK_IFACES[1], CHECK_IFACES[2], CHECK_IFACES[3]);
    print_info("----------------------------------------\n");

    // 无限循环检测（一直跑）
    while (1) {
        print_info("---------------- 开始本轮检测 ----------------");
        // 逐个检测网口
        for (int i = 0; i < IFACE_COUNT; i++) {
            check_single_iface(CHECK_IFACES[i], i);
        }
        print_info("---------------- 本轮检测结束 ----------------\n");
        
        // 等待指定间隔后，开始下一轮检测
        sleep(CHECK_INTERVAL);
    }

    return 0;  // 永远不会执行到这里
}
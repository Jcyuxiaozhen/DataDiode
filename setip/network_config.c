#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>
#include "cJSON.h"

#define MAX_CMD_LENGTH 256
#define MAX_INTERFACE_LENGTH 32
#define MAX_IP_LENGTH 16
#define CONFIG_FILE "network_config.json"

// 网络配置结构体
typedef struct {
    char ip[MAX_IP_LENGTH];
    char netmask[MAX_IP_LENGTH];
    char gateway[MAX_IP_LENGTH];
} NetworkConfig;

// 函数声明
bool read_config_file(const char *filename, char **buffer);
bool parse_network_config(const char *json_str);
void set_network_interface(const char *interface, const NetworkConfig *config);
void execute_command(const char *command);
bool validate_ip_address(const char *ip);
bool validate_interface(const char *interface);
void show_interface_info(const char *interface);

// 读取配置文件
bool read_config_file(const char *filename, char **buffer) {
    FILE *file = fopen(filename, "r");
    if (!file) {
        printf("Error: Cannot open config file %s\n", filename);
        return false;
    }

    // 获取文件大小
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    // 分配内存
    *buffer = (char *)malloc(file_size + 1);
    if (!*buffer) {
        printf("Error: Memory allocation failed\n");
        fclose(file);
        return false;
    }

    // 读取文件内容
    size_t bytes_read = fread(*buffer, 1, file_size, file);
    (*buffer)[bytes_read] = '\0';

    fclose(file);
    return true;
}

// 解析网络配置
bool parse_network_config(const char *json_str) {
    cJSON *root = cJSON_Parse(json_str);
    if (!root) {
        printf("Error: JSON parsing failed: %s\n", cJSON_GetErrorPtr());
        return false;
    }
	
    // 处理ETH0到ETH7
    for (int i = 0; i <= 7; i++) {
        char interface_name[8];
        snprintf(interface_name, sizeof(interface_name), "ETH%d", i);
        
        cJSON *eth_config = cJSON_GetObjectItemCaseSensitive(root, interface_name);
        if (eth_config && cJSON_IsObject(eth_config)) {
            NetworkConfig config = {0};
            
            // 解析IP地址
            cJSON *ip_item = cJSON_GetObjectItemCaseSensitive(eth_config, "ip");
            if (cJSON_IsString(ip_item) && ip_item->valuestring != NULL) {
                strncpy(config.ip, ip_item->valuestring, sizeof(config.ip) - 1);
            }
            
            // 解析子网掩码
            cJSON *netmask_item = cJSON_GetObjectItemCaseSensitive(eth_config, "netmask");
            if (cJSON_IsString(netmask_item) && netmask_item->valuestring != NULL) {
                strncpy(config.netmask, netmask_item->valuestring, sizeof(config.netmask) - 1);
            }
            
            // 解析网关
            cJSON *gateway_item = cJSON_GetObjectItemCaseSensitive(eth_config, "gateway");
            if (cJSON_IsString(gateway_item) && gateway_item->valuestring != NULL) {
                strncpy(config.gateway, gateway_item->valuestring, sizeof(config.gateway) - 1);
            }
            
            // 设置网络接口
            if (strlen(config.ip) > 0 && strlen(config.netmask) > 0) {
                printf("\n=== Configuring %s ===\n", interface_name);
                printf("IP: %s, Netmask: %s, Gateway: %s\n", 
                       config.ip, config.netmask, config.gateway);
                set_network_interface(interface_name, &config);
            } else {
                printf("Warning: Incomplete configuration for %s\n", interface_name);
            }
        } else {
            printf("Warning: No configuration found for %s\n", interface_name);
        }
    }
    
    // 处理ETH8的mgmt配置
    cJSON *eth8_config = cJSON_GetObjectItemCaseSensitive(root, "ETH8");
    if (eth8_config && cJSON_IsObject(eth8_config)) {
        cJSON *mgmt_config = cJSON_GetObjectItemCaseSensitive(eth8_config, "mgmt");
        if (mgmt_config && cJSON_IsObject(mgmt_config)) {
            NetworkConfig config = {0};
            
            // 解析mgmt的IP地址
            cJSON *ip_item = cJSON_GetObjectItemCaseSensitive(mgmt_config, "ip");
            if (cJSON_IsString(ip_item) && ip_item->valuestring != NULL) {
                strncpy(config.ip, ip_item->valuestring, sizeof(config.ip) - 1);
            }
            
            // 解析mgmt的子网掩码
            cJSON *netmask_item = cJSON_GetObjectItemCaseSensitive(mgmt_config, "netmask");
            if (cJSON_IsString(netmask_item) && netmask_item->valuestring != NULL) {
                strncpy(config.netmask, netmask_item->valuestring, sizeof(config.netmask) - 1);
            }
            
            // 解析mgmt的网关
            cJSON *gateway_item = cJSON_GetObjectItemCaseSensitive(mgmt_config, "gateway");
            if (cJSON_IsString(gateway_item) && gateway_item->valuestring != NULL) {
                strncpy(config.gateway, gateway_item->valuestring, sizeof(config.gateway) - 1);
            }
            
            // 设置ETH8的mgmt配置
            if (strlen(config.ip) > 0 && strlen(config.netmask) > 0) {
                printf("\n=== Configuring ETH8 (mgmt) ===\n");
                printf("IP: %s, Netmask: %s, Gateway: %s\n", 
                       config.ip, config.netmask, config.gateway);
                set_network_interface("ETH8", &config);
            } else {
                printf("Warning: Incomplete mgmt configuration for ETH8\n");
            }
        }
    }
    
    cJSON_Delete(root);
    return true;
}

char *NetInterface[9]={"enp1s0f2","enp1s0f0","fm1-mac5","fm1-mac1", \
						"enp1s0f3",  "enp1s0f1", "fm1-mac6",  "fm1-mac2","fm1-mac4"};

					 
// 设置网络接口
void set_network_interface(const char *interface, const NetworkConfig *config) {
	int i=0 ;
    if (!validate_interface(interface)) {
        printf("Error: Invalid interface name %s\n", interface);
        return;
    }
    
    if (!validate_ip_address(config->ip)) {
        printf("Error: Invalid IP address %s for %s\n", config->ip, interface);
        return;
    }
    
    if (!validate_ip_address(config->netmask)) {
        printf("Error: Invalid netmask %s for %s\n", config->netmask, interface);
        return;
    }
    
    char command[MAX_CMD_LENGTH];
	for(i=0;i<9;i++)
	{
		char eth[8];
		sprintf(eth,"ETH%d",i);		
		if(!strcmp(interface,eth))
		{
			interface=NetInterface[i];
			break ; 
		}	
	}
 
	
    
    // 启用接口
    printf("Enabling interface %s...\n", interface);
    snprintf(command, sizeof(command), "ip link set %s up", interface);
    execute_command(command);
    
    // 清除现有IP地址
    printf("Clearing existing IP configuration for %s...\n", interface);
    snprintf(command, sizeof(command), "ip addr flush dev %s", interface);
    execute_command(command);
    
    // 设置IP地址和子网掩码
    printf("Setting IP address for %s...\n", interface);
    snprintf(command, sizeof(command), "ip addr add %s/%s dev %s", 
             config->ip, config->netmask, interface);
    execute_command(command);
    
    // 设置网关（如果提供）
    if (strlen(config->gateway) > 0 && validate_ip_address(config->gateway)) {
        printf("Setting gateway for %s...\n", interface);
        
        // 删除现有默认网关
        snprintf(command, sizeof(command), "ip route del default 2>/dev/null");
        system(command);
        
        // 添加新的默认网关
        snprintf(command, sizeof(command), "ip route add default via %s dev %s", 
                 config->gateway, interface);
        execute_command(command);
    }
    
    // 显示配置结果
    show_interface_info(interface);
}

// 执行命令并显示结果
void execute_command(const char *command) {
    printf("Executing: %s\n", command);
    int result = system(command);
    
    if (result != 0) {
        printf("Warning: Command returned non-zero exit code: %d\n", result);
    }
}

// 简单的IP地址格式验证
bool validate_ip_address(const char *ip) {
    if (ip == NULL || strlen(ip) == 0) return false;
    
    int dots = 0;
    int digits = 0;
    
    for (int i = 0; ip[i] != '\0'; i++) {
        if (ip[i] == '.') {
            dots++;
            digits = 0;
        } else if (ip[i] >= '0' && ip[i] <= '9') {
            digits++;
            if (digits > 3) return false;
        } else {
            return false;
        }
    }
    
    return (dots == 3);
}

// 简单的接口名称验证
bool validate_interface(const char *interface) {
    if (interface == NULL || strlen(interface) == 0) return false;
    
    // 检查长度
    if (strlen(interface) >= MAX_INTERFACE_LENGTH) return false;
    
	#if 0 
    // 检查是否只包含允许的字符
    for (int i = 0; interface[i] != '\0'; i++) {
        if (!((interface[i] >= 'a' && interface[i] <= 'z') ||
              (interface[i] >= '0' && interface[i] <= '9') ||
              interface[i] == '-' || interface[i] == '_')) {
            return false;
        }
    }
    #endif 
    return true;
}
 

// 显示接口信息
void show_interface_info(const char *interface) {
    if (!validate_interface(interface)) {
        printf("Error: Invalid interface name\n");
        return;
    }
    
    char command[MAX_CMD_LENGTH];
    
    printf("\n--- %s Current Configuration ---\n", interface);
    
    // 显示IP配置
    snprintf(command, sizeof(command), "ip addr show %s", interface);
    printf("IP Configuration:\n");
    system(command);
    
    // 显示路由信息
    printf("\nRouting Information:\n");
    snprintf(command, sizeof(command), "ip route show dev %s", interface);
    system(command);
    
    printf("--------------------------------\n\n");
}

// 显示所有接口状态
void show_all_interfaces_status() {
    printf("\n=== All Network Interfaces Status ===\n");
    system("ip addr show | grep -E '^[0-9]+:' | awk '{print $2}'");
    printf("=====================================\n");
}

int main() {
    // 检查root权限
    if (geteuid() != 0) {
        printf("Error: This program must be run as root\n");
        return 1;
    }
    
    printf("Network Configuration Tool\n");
    printf("Config file: %s\n", CONFIG_FILE);
    printf("==========================\n");
    
    // 读取配置文件
    char *json_buffer = NULL;
    if (!read_config_file(CONFIG_FILE, &json_buffer)) {
        return 1;
    }
    
    // 显示当前接口状态
    show_all_interfaces_status();
    
    // 解析并应用配置
    if (!parse_network_config(json_buffer)) {
        free(json_buffer);
        return 1;
    }
    
    // 清理内存
    free(json_buffer);
    
    printf("\nNetwork configuration completed successfully!\n");
    
    // 显示最终接口状态
    show_all_interfaces_status();
    
    return 0;
}
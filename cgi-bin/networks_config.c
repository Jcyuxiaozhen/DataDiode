#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdbool.h>
#include "cJSON.h"

char log_buffer[512];

#define MAX_CMD_LENGTH 256
#define MAX_INTERFACE_LENGTH 32
#define MAX_IP_LENGTH 16

// rc.local 路径常量
#define RC_LOCAL_PATH "/etc/rc.local"

// 函数声明
void set_ip_address(const char *interface, const char *ip_address, const char *netmask);
void set_gateway(const char *interface, const char *gateway);
void flush_interface(const char *interface);
void show_interface_info(const char *interface);
bool validate_ip_address(const char *ip);
bool validate_interface(const char *interface);

// 更新 rc.local 中的 GOAHEAD_IP
int update_goahead_ip_in_rc_local(const char *rc_local_path, const char *new_ip);

// 日志函数
void log_info(const char *message) {
    FILE *log_file = fopen("/var/www/goahead/cgi-bin/log.txt", "a");

    if (log_file) {
        time_t now = time(NULL);
        struct tm *t = localtime(&now);
        
        fprintf(log_file, "[%04d-%02d-%02d %02d:%02d:%02d] %s\n",
                t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
                t->tm_hour, t->tm_min, t->tm_sec, message);
        fclose(log_file);
    }
	memset(log_buffer,0,512);
}


// 设置IP地址和子网掩码
void set_ip_address(const char *interface, const char *ip_address, const char *netmask) {
    if (!validate_interface(interface)) {
        log_info("Error: Invalid interface name\n");
        return;
    }
    
    if (!validate_ip_address(ip_address)) {
        log_info("Error: Invalid IP address format\n");
        return;
    }
    
    if (!validate_ip_address(netmask)) {
        log_info("Error: Invalid netmask format\n");
        return;
    }
    
    char command[MAX_CMD_LENGTH];
    
    // 方法1: 使用ip命令（推荐）
	sprintf(log_buffer,"Setting IP address for %s: %s/%s\n", interface, ip_address, netmask);
    log_info(log_buffer);
    
    // 先清除现有IP地址
    snprintf(command, sizeof(command), "ip addr flush dev %s 2>/dev/null", interface);
    system(command);
    
    // 设置新的IP地址
    snprintf(command, sizeof(command), "ip addr add %s/%s dev %s", ip_address, netmask, interface);
    int result = system(command);
    
    if (result != 0) {
        // 方法2: 如果ip命令失败，尝试使用ifconfig（旧系统）
        log_info("Trying ifconfig method...\n");
        snprintf(command, sizeof(command), "ifconfig %s %s netmask %s", interface, ip_address, netmask);
        result = system(command);
    }
    
    if (result == 0) {
		sprintf(log_buffer,"Successfully set IP address for %s\n", interface);
		log_info(log_buffer);
    } else {
         
		sprintf(log_buffer,"Failed to set IP address for %s\n", interface);
		log_info(log_buffer);
    }
}


// 设置网关
void set_gateway(const char *interface, const char *gateway) {
    if (!validate_interface(interface)) {
        log_info("Error: Invalid interface name\n");
        return;
    }
    
    if (!validate_ip_address(gateway)) {
        log_info("Error: Invalid gateway address format\n");
        return;
    }
    
    char command[MAX_CMD_LENGTH];
    char backup_gateway[MAX_IP_LENGTH] = {0};
    char backup_interface[MAX_INTERFACE_LENGTH] = {0};
    
    sprintf(log_buffer,"Setting gateway for %s: %s\n", interface, gateway);
    log_info(log_buffer);
    
    // 备份当前默认网关信息
    FILE *route_info = popen("ip route show default 2>/dev/null", "r");
    if (route_info) {
        char line[256];
        if (fgets(line, sizeof(line), route_info)) {
            // 解析当前默认路由: "default via 192.168.1.1 dev eth0"
            char *via_pos = strstr(line, "via ");
            char *dev_pos = strstr(line, " dev ");
            if (via_pos && dev_pos) {
                via_pos += 4; // 跳过 "via "
                int ip_len = dev_pos - via_pos;
                if (ip_len > 0 && ip_len < MAX_IP_LENGTH) {
                    strncpy(backup_gateway, via_pos, ip_len);
                    backup_gateway[ip_len] = '\0';
                    
                    dev_pos += 5; // 跳过 " dev "
                    char *space_pos = strchr(dev_pos, ' ');
                    int dev_len = space_pos ? (space_pos - dev_pos) : strlen(dev_pos);
                    if (dev_len > 0 && dev_len < MAX_INTERFACE_LENGTH) {
                        strncpy(backup_interface, dev_pos, dev_len);
                        backup_interface[dev_len] = '\0';
                        // 移除可能的换行符
                        char *newline = strchr(backup_interface, '\n');
                        if (newline) *newline = '\0';
                        
                        sprintf(log_buffer, "Backup current gateway: %s via %s\n", backup_gateway, backup_interface);
                        log_info(log_buffer);
                    }
                }
            }
        }
        pclose(route_info);
    }
    
    // 尝试添加新的默认网关（不先删除旧的）
    snprintf(command, sizeof(command), "ip route add default via %s dev %s 2>/dev/null", gateway, interface);
    int result = system(command);
    
    if (result != 0) {
        // 如果添加失败，可能是因为已存在默认路由，先删除再添加
        log_info("Default route exists, replacing...\n");
        
        // 添加新的默认网关（使用metric参数避免冲突）
        snprintf(command, sizeof(command), "ip route add default via %s dev %s metric 100 2>/dev/null", gateway, interface);
        result = system(command);
        
        if (result != 0) {
            // 如果仍然失败，才删除现有默认网关并重新添加
            snprintf(command, sizeof(command), "ip route del default 2>/dev/null");
            system(command);
            
            // 添加新的默认网关
            snprintf(command, sizeof(command), "ip route add default via %s dev %s", gateway, interface);
            result = system(command);
        }
        
        if (result != 0) {
            // 备用方法：使用route命令
            log_info("Trying route command...\n");
            snprintf(command, sizeof(command), "route add default gw %s %s", gateway, interface);
            result = system(command);
        }
        
        // 如果新网关设置失败，尝试恢复备份的网关
        if (result != 0 && strlen(backup_gateway) > 0 && strlen(backup_interface) > 0) {
            log_info("New gateway failed, restoring backup gateway...\n");
            snprintf(command, sizeof(command), "ip route add default via %s dev %s 2>/dev/null", backup_gateway, backup_interface);
            int restore_result = system(command);
            if (restore_result != 0) {
                snprintf(command, sizeof(command), "route add default gw %s %s 2>/dev/null", backup_gateway, backup_interface);
                system(command);
            }
            sprintf(log_buffer, "Restored backup gateway: %s via %s\n", backup_gateway, backup_interface);
            log_info(log_buffer);
        }
    }
    
    if (result == 0) {
        sprintf(log_buffer,"Successfully set gateway for %s: %s\n", interface, gateway);
        log_info(log_buffer);
    } else {
        sprintf(log_buffer,"Failed to set gateway for %s: %s\n", interface, gateway);
        log_info(log_buffer);
    }
}



// 清除接口配置
void flush_interface(const char *interface) {
    if (!validate_interface(interface)) {
        log_info("Error: Invalid interface name\n");
        return;
    }
    
    char command[MAX_CMD_LENGTH];

	sprintf(log_buffer,"Flushing interface %s...\n", interface);
	log_info(log_buffer);
		 
    // 清除IP地址
    snprintf(command, sizeof(command), "ip addr flush dev %s", interface);
    system(command);
    
    // 删除相关路由
    snprintf(command, sizeof(command), "ip route flush dev %s", interface);
    system(command);
  
	sprintf(log_buffer,"Interface %s flushed\n", interface);
	log_info(log_buffer);
	 
}

// 显示接口信息
void show_interface_info(const char *interface) {
    if (!validate_interface(interface)) {
        log_info("Error: Invalid interface name\n");
        return;
    }
    
    char command[MAX_CMD_LENGTH];
    
	sprintf(log_buffer,"\n=== Interface %s Information ===\n", interface);
	log_info(log_buffer);
	 
    // 显示IP配置
    snprintf(command, sizeof(command), "ip addr show %s", interface);
    log_info("IP Configuration:\n");
    system(command);
    
    // 显示路由信息
    log_info("\nRouting Table:\n");
    snprintf(command, sizeof(command), "ip route show dev %s", interface);
    system(command);
    
    log_info("\nDefault Gateway:\n");
    system("ip route | grep default");
}


 
// 简单的IP地址格式验证
bool validate_ip_address(const char *ip) {
    if (ip == NULL) return false;
    
    // 简单的格式检查
    int dots = 0;
    int digits = 0;
    
    for (int i = 0; ip[i] != '\0'; i++) {
        if (ip[i] == '.') {
            dots++;
            digits = 0;
        } else if (ip[i] >= '0' && ip[i] <= '9') {
            digits++;
            if (digits > 3) return false; // 每个段最多3位数字
        } else {
            return false; // 非法字符
        }
    }
    
    return (dots == 3); // 必须有3个点
}

// 简单的接口名称验证
bool validate_interface(const char *interface) {
    if (interface == NULL || strlen(interface) == 0) return false;
    
    // 检查长度
    if (strlen(interface) >= MAX_INTERFACE_LENGTH) return false;
    
    // 检查是否只包含允许的字符
    for (int i = 0; interface[i] != '\0'; i++) {
        if (!((interface[i] >= 'a' && interface[i] <= 'z') ||
              (interface[i] >= '0' && interface[i] <= '9') ||
              interface[i] == '-' || interface[i] == '_')) {
            return false;
        }
    }
    
    return true;
}


// 使用system命令并检查返回值
int execute_command(const char *command) {
 
	sprintf(log_buffer,"Executing: %s\n", command);
	log_info(log_buffer);
	
	int result = system(command);
    
    if (WIFEXITED(result)) {
        return WEXITSTATUS(result);
    }
    return -1;
}

// 更新 /etc/rc.local 中的 GOAHEAD_IP（替换或插入）
int update_goahead_ip_in_rc_local(const char *rc_local_path, const char *new_ip) {
    FILE *in = fopen(rc_local_path, "r");
    if (!in) {
        log_info("rc.local not found, skip updating GOAHEAD_IP");
        return 0;
    }

    // 第一遍扫描：检测是否存在 GOAHEAD_IP 变量
    int found_var = 0;
    char scan_line[1024];
    while (fgets(scan_line, sizeof(scan_line), in)) {
        if (strstr(scan_line, "GOAHEAD_IP=") != NULL) {
            found_var = 1;
            break;
        }
    }
    fclose(in);

    // 第二遍写入：替换或插入变量
    in = fopen(rc_local_path, "r");
    if (!in) {
        log_info("Failed to reopen rc.local for writing");
        return 0;
    }

    char tmp_path[256];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", rc_local_path);
    FILE *out = fopen(tmp_path, "w");
    if (!out) {
        fclose(in);
        log_info("Failed to create temporary rc.local file");
        return 0;
    }

    int replaced = 0;
    int inserted = 0;
    int shebang_seen = 0;
    char line[1024];
    while (fgets(line, sizeof(line), in)) {
        if (strncmp(line, "#!", 2) == 0) {
            shebang_seen = 1;
            fputs(line, out);
            // 若变量不存在，紧随 shebang 插入
            if (!found_var && !inserted) {
                fprintf(out, "GOAHEAD_IP=\"%s\"\n", new_ip);
                inserted = 1;
            }
            continue;
        }

        if (strstr(line, "GOAHEAD_IP=") != NULL) {
            fprintf(out, "GOAHEAD_IP=\"%s\"\n", new_ip);
            replaced = 1;
        } else {
            fputs(line, out);
        }
    }

    // 若无 shebang 且变量不存在，追加到文件末尾
    if (!found_var && !inserted) {
        fprintf(out, "GOAHEAD_IP=\"%s\"\n", new_ip);
        inserted = 1;
    }

    fclose(in);
    fclose(out);

    if (rename(tmp_path, rc_local_path) != 0) {
        remove(tmp_path);
        log_info("Failed to replace rc.local with temporary file");
        return 0;
    }

    if (replaced) {
        log_info("Replaced GOAHEAD_IP in rc.local successfully");
    } else if (inserted) {
        log_info("Inserted GOAHEAD_IP into rc.local successfully");
    } else {
        log_info("No changes made to rc.local (GOAHEAD_IP unchanged)");
    }
    return 1;
}


// 一次性设置所有网络参数
void configure_network(const char *interface, const char *ip_address, 
                      const char *netmask, const char *gateway) {
 
    sprintf(log_buffer,"=== Configuring Network Interface %s ===\n", interface);
    log_info(log_buffer);
    // 验证参数
    if (!validate_interface(interface) || 
        !validate_ip_address(ip_address) || 
        !validate_ip_address(netmask) || 
        !validate_ip_address(gateway)) {
        log_info("Error: Invalid parameters\n");
        return;
    }
    
    // 启用接口
    char command[MAX_CMD_LENGTH];
    snprintf(command, sizeof(command), "ip link set %s up", interface);
    execute_command(command);
    
    // 设置IP地址和子网掩码
    set_ip_address(interface, ip_address, netmask);
    
    // 设置网关  --del
    set_gateway(interface, gateway);
    
    // 显示配置结果
    show_interface_info(interface);
    
	sprintf(log_buffer,"Network configuration completed for %s\n", interface);
	log_info(log_buffer);
	 
}

// 读取现有配置文件
cJSON* read_existing_config() {
    FILE *config_file = fopen("/var/www/goahead/cgi-bin/network_config.json", "r");
    if (!config_file) {
        // 文件不存在，返回空JSON对象
        return cJSON_CreateObject();
    }
    
    // 获取文件大小
    fseek(config_file, 0, SEEK_END);
    long file_size = ftell(config_file);
    fseek(config_file, 0, SEEK_SET);
    
    if (file_size <= 0) {
        fclose(config_file);
        return cJSON_CreateObject();
    }
    
    // 读取文件内容
    char *file_content = malloc(file_size + 1);
    if (!file_content) {
        fclose(config_file);
        return cJSON_CreateObject();
    }
    
    size_t bytes_read = fread(file_content, 1, file_size, config_file);
    file_content[bytes_read] = '\0';
    fclose(config_file);
    
    // 解析JSON
    cJSON *config = cJSON_Parse(file_content);
    free(file_content);
    
    if (!config) {
        return cJSON_CreateObject();
    }
    
    return config;
}

// 保存配置到文件
int save_config(cJSON *config) {
    // 创建临时文件
    FILE *temp_file = fopen("/var/www/goahead/cgi-bin/network_config.json.tmp", "w");
    if (!temp_file) {
        return 0;
    }
    
    char *json_str = cJSON_Print(config);
    if (!json_str) {
        fclose(temp_file);
        return 0;
    }
    
    fprintf(temp_file, "%s", json_str);
    free(json_str);
    fclose(temp_file);
    
    // 原子替换原文件
    if (rename("/var/www/goahead/cgi-bin/network_config.json.tmp", "/var/www/goahead/cgi-bin/network_config.json") != 0) {
        remove("/var/www/goahead/cgi-bin/network_config.json.tmp");
        return 0;
    }
    
    return 1;
}

// 更新ETH0-ETH7的配置
void update_regular_interface(cJSON *config, const char *interface, 
                             const char *ip, const char *netmask, const char *gateway) {
    // 检查是否已存在该接口的配置
    cJSON *iface_obj = cJSON_GetObjectItemCaseSensitive(config, interface);
    log_info("11");
	log_info(interface);
    if (!iface_obj) {
        // 不存在则创建新对象
        iface_obj = cJSON_CreateObject();
        cJSON_AddItemToObject(config, interface, iface_obj);
    }
      log_info("22");
    // 更新IP地址
    cJSON *ip_item = cJSON_GetObjectItemCaseSensitive(iface_obj, "ip");
    if (ip_item) {
        cJSON_SetValuestring(ip_item, ip);
    } else {
        cJSON_AddStringToObject(iface_obj, "ip", ip);
    }
      log_info("33");
    // 更新子网掩码
    cJSON *netmask_item = cJSON_GetObjectItemCaseSensitive(iface_obj, "netmask");
    if (netmask_item) {
        cJSON_SetValuestring(netmask_item, netmask);
    } else {
        cJSON_AddStringToObject(iface_obj, "netmask", netmask);
    }
    
    // 更新网关
    cJSON *gateway_item = cJSON_GetObjectItemCaseSensitive(iface_obj, "gateway");
    if (gateway_item) {
        cJSON_SetValuestring(gateway_item, gateway);
    } else {
        cJSON_AddStringToObject(iface_obj, "gateway", gateway);
    }
	  log_info("44");
         sprintf(log_buffer, " 11 Received configuration for %s  : IP=%s, Netmask=%s, Gateway=%s", 
               iface_obj->valuestring, ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring);
	 log_info(log_buffer);

	//更新ETH0 -ETH8 网口 
	if(strcmp("ETH0",interface)==0) 
		configure_network("enp1s0f2", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;
	if(strcmp("ETH1",interface)==0) 
		configure_network("enp1s0f0", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;
	if(strcmp("ETH2",interface)==0) 
		configure_network("fm1-mac5", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;
	if(strcmp("ETH3",interface)==0) 
		configure_network("fm1-mac1", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;
	if(strcmp("ETH4",interface)==0) 
		configure_network("enp1s0f3", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;
	if(strcmp("ETH5",interface)==0) 
		configure_network("enp1s0f1", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;
	if(strcmp("ETH6",interface)==0) 
		configure_network("fm1-mac6", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;
	if(strcmp("ETH7",interface)==0) 
		configure_network("fm1-mac2", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;						
		
}

// 更新ETH8的配置
void update_eth8_interface(cJSON *config, const char *type, 
                          const char *ip, const char *netmask, const char *gateway) {
    // 检查是否已存在ETH8的配置
    cJSON *eth8_obj = cJSON_GetObjectItemCaseSensitive(config, "ETH8");
    
    if (!eth8_obj) {
        // 不存在则创建新对象
        eth8_obj = cJSON_CreateObject();
        cJSON_AddItemToObject(config, "ETH8", eth8_obj);
    }
    
    // 检查是否已存在对应类型的配置
    cJSON *type_obj = cJSON_GetObjectItemCaseSensitive(eth8_obj, type);
    
    if (!type_obj) {
        // 不存在则创建新对象
        type_obj = cJSON_CreateObject();
        cJSON_AddItemToObject(eth8_obj, type, type_obj);
    }
    
    // 更新IP地址
    cJSON *ip_item = cJSON_GetObjectItemCaseSensitive(type_obj, "ip");
    if (ip_item) {
        cJSON_SetValuestring(ip_item, ip);
    } else {
        cJSON_AddStringToObject(type_obj, "ip", ip);
    }
    
    // 更新子网掩码
    cJSON *netmask_item = cJSON_GetObjectItemCaseSensitive(type_obj, "netmask");
    if (netmask_item) {
        cJSON_SetValuestring(netmask_item, netmask);
    } else {
        cJSON_AddStringToObject(type_obj, "netmask", netmask);
    }
    
    // 更新网关
    cJSON *gateway_item = cJSON_GetObjectItemCaseSensitive(type_obj, "gateway");
    if (gateway_item) {
        cJSON_SetValuestring(gateway_item, gateway);
    } else {
        cJSON_AddStringToObject(type_obj, "gateway", gateway);
    }
	
    // 同步更新 rc.local 中的 GOAHEAD_IP（仅在 mgmt 更新时）
	// if (strcmp("mgmt", type) == 0) {
	// 	update_goahead_ip_in_rc_local(RC_LOCAL_PATH, ip_item->valuestring);
	// }

	if(strcmp("mgmt", type )==0) 
		configure_network("fm1-mac4", ip_item->valuestring, netmask_item->valuestring, gateway_item->valuestring) 	;
}

int main() {
    // 设置响应头
    printf("Content-Type: application/json\r\n\r\n");
    
    // 记录启动信息
    log_info("networks_config.cgi started");
    
    // 读取CONTENT_LENGTH
    char *content_length_str = getenv("CONTENT_LENGTH");
    int content_length = 0;
    
    if (content_length_str) {
        content_length = atoi(content_length_str);
        char log_msg[100];
        sprintf(log_msg, "Content length: %d", content_length);
        log_info(log_msg);
    } else {
        log_info("CONTENT_LENGTH is NULL");
    }
    
    if (content_length <= 0) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "No data received");
        
        char *response_str = cJSON_Print(response);
        printf("%s\n", response_str);
        
        log_info("No data received from client");
        
        cJSON_Delete(response);
        free(response_str);
        return 1;
    }
    
    // 读取POST数据
    char *post_data = malloc(content_length + 1);
    if (!post_data) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "Memory allocation failed");
        
        char *response_str = cJSON_Print(response);
        printf("%s\n", response_str);
        
        log_info("Memory allocation failed for post_data");
        
        cJSON_Delete(response);
        free(response_str);
        return 1;
    }
    
    size_t bytes_read = fread(post_data, 1, content_length, stdin);
    post_data[bytes_read] = '\0';
    
    log_info("Received POST data");
    log_info(post_data);
    
    // 解析JSON
    cJSON *root = cJSON_Parse(post_data);
    free(post_data);
    
    if (!root) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "Invalid JSON data");
        
        char *response_str = cJSON_Print(response);
        printf("%s\n", response_str);
        
        log_info("Failed to parse JSON data");
        
        cJSON_Delete(response);
        free(response_str);
        return 1;
    }
    
    // 提取配置数据
    cJSON *interface = cJSON_GetObjectItemCaseSensitive(root, "interface");
    cJSON *ip = cJSON_GetObjectItemCaseSensitive(root, "ip");
    cJSON *netmask = cJSON_GetObjectItemCaseSensitive(root, "netmask");
    cJSON *gateway = cJSON_GetObjectItemCaseSensitive(root, "gateway");
    cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "type"); // 对于ETH8
    
    // 验证必需字段
    if (!interface || !ip || !netmask || !gateway) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "Missing required fields");
        
        char *response_str = cJSON_Print(response);
        printf("%s\n", response_str);
        
        log_info("Missing required fields in request");
        
        cJSON_Delete(root);
        cJSON_Delete(response);
        free(response_str);
        return 1;
    }
    
    // 记录接收到的配置
   // char log_buffer[512];
    
    if (type) {
        // ETH8配置
        sprintf(log_buffer, "Received configuration for %s (%s): IP=%s, Netmask=%s, Gateway=%s", 
                interface->valuestring, type->valuestring, 
                ip->valuestring, netmask->valuestring, gateway->valuestring);
    } else {
        // 普通网口配置
        sprintf(log_buffer, "Received configuration for %s: IP=%s, Netmask=%s, Gateway=%s", 
                interface->valuestring, 
                ip->valuestring, netmask->valuestring, gateway->valuestring);
    }
    
    log_info(log_buffer);
    
    // 读取现有配置
    cJSON *existing_config = read_existing_config();
    
    // 更新配置
    if (type) {
        // ETH8配置
        update_eth8_interface(existing_config, type->valuestring, 
                             ip->valuestring, netmask->valuestring, gateway->valuestring);
    } else {
        // 普通网口配置 (ETH0-ETH7)
        update_regular_interface(existing_config, interface->valuestring, 
                                ip->valuestring, netmask->valuestring, gateway->valuestring);
    }
    
    // 保存配置到文件
    int save_result = save_config(existing_config);
    
    // 记录保存结果
    if (save_result) {
        log_info("Configuration saved successfully");
    } else {
        log_info("Failed to save configuration");
    }
    
    // 发送响应
    cJSON *response = cJSON_CreateObject();
    if (save_result) {
        cJSON_AddBoolToObject(response, "success", 1);
        cJSON_AddStringToObject(response, "message", "Network configuration saved successfully");
    } else {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "Failed to save configuration");
    }
    
    char *response_str = cJSON_Print(response);
    printf("%s\n", response_str);
    log_info(response_str);
    // 清理
    cJSON_Delete(root);
    cJSON_Delete(existing_config);
    cJSON_Delete(response);
    free(response_str);
    
    return 0;
}
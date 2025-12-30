#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

#include "main.h"
// 读取JSON文件内容
char* read_file(const char* filename) {
    FILE* file = fopen(filename, "r");
    if (!file) {
        return NULL;
    }
    
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    char* content = malloc(file_size + 1);
    if (!content) {
        fclose(file);
        return NULL;
    }
    
    fread(content, 1, file_size, file);
    content[file_size] = '\0';
    
    fclose(file);
    return content;
}

int main() {
	
 
	log_message("config_replay_status start  \n");
	
    // 设置响应头
    printf("Content-Type: application/json\r\n\r\n");
    
    // 创建主响应对象
    cJSON* response = cJSON_CreateObject();
    
    // 读取接口配置文件
    char* interface_config_content = read_file("/var/www/goahead/cgi-bin/interface_config.json");
    if (interface_config_content) {
        cJSON* interface_config = cJSON_Parse(interface_config_content);
        if (interface_config) {
            cJSON_AddItemToObject(response, "interface_config", interface_config);
        }
        free(interface_config_content);
    } else {
        // 如果文件不存在，创建一个空的配置对象
        cJSON_AddItemToObject(response, "interface_config", cJSON_CreateObject());
    }
    
    // 读取网络配置文件
    char* network_config_content = read_file("/var/www/goahead/cgi-bin/network_config.json");
    if (network_config_content) {
        cJSON* network_config = cJSON_Parse(network_config_content);
        if (network_config) {
            cJSON_AddItemToObject(response, "network_config", network_config);
        }
        free(network_config_content);
    } else {
        // 如果文件不存在，创建一个空的配置对象
        cJSON_AddItemToObject(response, "network_config", cJSON_CreateObject());
    }
    
	//读取数据存储配置文件
	char* storage_config_content = read_file("/var/www/goahead/cgi-bin/storage_config.json");
    if (network_config_content) {
        cJSON* network_config = cJSON_Parse(storage_config_content);
        if (network_config) {
            cJSON_AddItemToObject(response, "storage_config", network_config);
        }
        free(storage_config_content);
    } else {
        // 如果文件不存在，创建一个空的配置对象
        cJSON_AddItemToObject(response, "storage_config", cJSON_CreateObject());
    }
	
    // 输出JSON响应
    char* response_str = cJSON_Print(response);
    printf("%s", response_str);
    
	 
	log_message(response_str);
    // 清理内存
    cJSON_Delete(response);
    free(response_str);
    
    return 0;
}
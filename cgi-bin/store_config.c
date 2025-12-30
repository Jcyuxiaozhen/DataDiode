#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include "cJSON.h"
#include <sys/wait.h>
// 日志函数声明
void log_info(const char *message);
void log_error(const char *message);

// 配置文件路径
#define CONFIG_FILE "/var/www/goahead/cgi-bin/storage_config.json"
#define LOG_FILE "/var/www/goahead/cgi-bin/storage_config.log"
    char log_msg[256];
// 日志函数实现
void log_info(const char *message) {
    FILE *log_file = fopen(LOG_FILE, "a");
    if (log_file) {
        time_t now = time(NULL);
        struct tm *tm_info = localtime(&now);
        char timestamp[20];
        strftime(timestamp, 20, "%Y-%m-%d %H:%M:%S", tm_info);
        fprintf(log_file, "%s [INFO] %s\n", timestamp, message);
        fclose(log_file);
    }
}

void log_error(const char *message) {
    FILE *log_file = fopen(LOG_FILE, "a");
    if (log_file) {
        time_t now = time(NULL);
        struct tm *tm_info = localtime(&now);
        char timestamp[20];
        strftime(timestamp, 20, "%Y-%m-%d %H:%M:%S", tm_info);
        fprintf(log_file, "%s [ERROR] %s\n", timestamp, message);
        fclose(log_file);
    }
}

// 读取整个POST数据
char* read_post_data() {
    char *content_length_str = getenv("CONTENT_LENGTH");
    if (!content_length_str) {
        return NULL;
    }
    
    int content_length = atoi(content_length_str);
    if (content_length <= 0) {
        return NULL;
    }
    
    char *post_data = malloc(content_length + 1);
    if (!post_data) {
        return NULL;
    }
    
    int bytes_read = fread(post_data, 1, content_length, stdin);
    post_data[bytes_read] = '\0';
    
    return post_data;
}

// 读取配置文件
cJSON* read_config_file() {
    FILE *file = fopen(CONFIG_FILE, "r");
    if (!file) {
        // 文件不存在，创建默认配置
        cJSON *config = cJSON_CreateObject();
        cJSON_AddNumberToObject(config, "storage_period", 30); // 默认30天
        cJSON_AddStringToObject(config, "last_export_time", "从未导出");
        return config;
    }
    
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    char *file_content = malloc(file_size + 1);
    if (!file_content) {
        fclose(file);
        return NULL;
    }
    
    fread(file_content, 1, file_size, file);
    file_content[file_size] = '\0';
    fclose(file);
    
    cJSON *config = cJSON_Parse(file_content);
    free(file_content);
    
    if (!config) {
        // 解析失败，创建默认配置
        config = cJSON_CreateObject();
        cJSON_AddNumberToObject(config, "storage_period", 30);
        cJSON_AddStringToObject(config, "last_export_time", "从未导出");
    }
    
    return config;
}

// 保存配置文件
int save_config_file(cJSON *config) {
    // 确保配置目录存在
   // system("mkdir -p /etc/config");
    
    FILE *file = fopen(CONFIG_FILE, "w");
    if (!file) {
        return 0;
    }
    
    char *json_str = cJSON_Print(config);
    if (!json_str) {
        fclose(file);
        return 0;
    }
    
    fprintf(file, "%s", json_str);
    free(json_str);
    fclose(file);
    
    return 1;
}

// 处理导出操作
void handle_export(cJSON *response) {
    log_info("收到从SSD导出到SD卡的命令");
    
    // 获取当前时间戳
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    char time_str[20];
    strftime(time_str, 20, "%Y-%m-%d %H:%M:%S", tm_info);
    
    // 更新配置文件中的最后导出时间
    cJSON *config = read_config_file();
    if (config) {
        cJSON *last_export = cJSON_GetObjectItem(config, "last_export_time");
        if (last_export) {
            cJSON_SetValuestring(last_export, time_str);
        } else {
            cJSON_AddStringToObject(config, "last_export_time", time_str);
        }
        
        save_config_file(config);
        cJSON_Delete(config);
    }
    
    // 这里可以添加实际的导出逻辑
    // 例如调用系统命令或执行导出操作
    
    // 模拟导出操作
    log_info("开始执行从SSD到SD卡的导出操作");
    // system("/path/to/export_script.sh"); // 实际执行导出脚本
    
    // 记录导出完成
    log_info("从SSD到SD卡的导出操作完成");
    
    cJSON_AddBoolToObject(response, "success", 1);
    cJSON_AddStringToObject(response, "message", "导出命令执行成功");
}

// 处理保存配置操作
void handle_save(cJSON *request, cJSON *response) {
    cJSON *storage_period_item = cJSON_GetObjectItem(request, "storage_period");
    if (!storage_period_item || !cJSON_IsNumber(storage_period_item)) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无效的存储周期参数");
        return;
    }
    
    int storage_period = storage_period_item->valueint;
    
    // 验证存储周期范围
    if (storage_period < 1 || storage_period > 365) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "存储周期必须在1-365天之间");
        return;
    }
    

    snprintf(log_msg, sizeof(log_msg), "收到存储配置保存请求，存储周期: %d天", storage_period);
    log_info(log_msg);
    
    // 读取现有配置
    cJSON *config = read_config_file();
    if (!config) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "读取现有配置失败");
        return;
    }
    
    // 更新存储周期
    cJSON *period_item = cJSON_GetObjectItem(config, "storage_period");
    if (period_item) {
		 cJSON_SetIntValue(period_item, storage_period);
       // period_item->valueint = storage_period;
    } else {
        cJSON_AddNumberToObject(config, "storage_period", storage_period);
    }
      
    
    // 保存配置
    if (save_config_file(config)) {
        snprintf(log_msg, sizeof(log_msg), "存储配置保存成功，存储周期: %d天", storage_period);
        log_info(log_msg);
    
        cJSON_AddBoolToObject(response, "success", 1);
        cJSON_AddStringToObject(response, "message", "存储配置保存成功");

       pid_t status;
  status = system("pkill -9 -f packet_forwarder");
  if (status == -1) {
    fprintf(stderr, "system error: pkill failed to execute\n");
  } else {
    if (WIFEXITED(status)) {
      int exit_code = WEXITSTATUS(status);
      if (exit_code == 0) {
        fprintf(stderr, "pkill成功杀死进程\n");
      } else if (exit_code == 1) {
        fprintf(stderr,
                "pkill: 没有匹配的进程（无需处理）\n"); // 进程本来就没运行
      } else {
        fprintf(stderr, "pkill执行失败，退出码: %d\n", exit_code);
      }
    } else if (WIFSIGNALED(status)) {
      // 若pkill自身被信号终止（罕见），才视为失败
      fprintf(stderr, "pkill被信号终止: %d\n", WTERMSIG(status));
    } else {
      // 其他情况（如pkill正常杀死进程）视为成功
      fprintf(stderr, "pkill成功强制终止进程\n");
    }
  }

    const char *target_dir = "/var/www/goahead/cgi-bin";
    if (chdir(target_dir) != 0) {
      fprintf(stderr, "chdir failed\n");
    }
    int result = system("./packet_forwarder > /dev/null 2>&1 &");
    if (result == 0) {
      fprintf(stderr, "Application started successfully\n");
    } else {
      fprintf(stderr, "Failed to start application\n");
    }

    } else {
        log_error("保存存储配置到文件失败");
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "保存配置文件失败");
    }
    
    cJSON_Delete(config);
}

int main() {
    // 设置响应头
    printf("Content-type: application/json\n\n");
    
    // 创建响应JSON
    cJSON *response = cJSON_CreateObject();
    
    // 检查请求方法
    char *request_method = getenv("REQUEST_METHOD");
    
    if (!request_method) {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "无法确定请求方法");
    } else if (strcmp(request_method, "POST") == 0) {
        char *post_data = read_post_data();
        if (!post_data) {
            cJSON_AddBoolToObject(response, "success", 0);
            cJSON_AddStringToObject(response, "message", "无法读取POST数据");
        } else {
	 
            log_info(post_data); // 记录收到的POST数据
     	   
            cJSON *request = cJSON_Parse(post_data);
            if (!request) {
			
		 
                cJSON_AddBoolToObject(response, "success", 0);
                cJSON_AddStringToObject(response, "message", "解析JSON数据失败");
            } else {
                cJSON *action = cJSON_GetObjectItem(request, "action");
                if (!action) {
					
		 
                    cJSON_AddBoolToObject(response, "success", 0);
                    cJSON_AddStringToObject(response, "message", "缺少action字段");
                } else {
					
						 snprintf(log_msg, sizeof(log_msg), "%s:line=%d ", __FUNCTION__,__LINE__);
						 log_info(log_msg);
		 
                    const char *action_str = action->valuestring;
                     if (strcmp(action_str, "start") == 0){
						//处理开启抓包的线程 
						   log_info("start 1111 ");
							
						const char *target_dir = "/var/www/goahead/cgi-bin";	 
							 	// 切换到目标目录
						if (chdir(target_dir) != 0) {
							log_info("chdir failed");
							return 1;
						}		
						log_info("Successfully changed to directory /var/www/goahead/cgi-bin \n");
					  int result  = system("./packet_forwarder &");
					 if (result == 0) {
						log_info("run  packet_forwarder  successfully\n");
						 cJSON_AddBoolToObject(response, "success", 1);
							cJSON_AddStringToObject(response, "message", "运行抓包线程成功"); 
					} else {
						   log_info("Failed to run packet_forwarder\n");
							cJSON_AddBoolToObject(response, "success", 0);
							cJSON_AddStringToObject(response, "message", "运行抓包线程失败");  
					}	
					 }else if (strcmp(action_str, "stop") == 0)
					 {
							int result  = system("killall -9 packet_forwarder");
							 if (result == 0) {
								log_info("killall  packet_forwarder  successfully\n");
								cJSON_AddBoolToObject(response, "success", 1);
								cJSON_AddStringToObject(response, "message", "杀死抓包线程成功"); 
							} else {
							    log_info("Failed to killall packet_forwarder\n");
								cJSON_AddBoolToObject(response, "success", 0);
								cJSON_AddStringToObject(response, "message", "杀死抓包线程失败");  
							}	
							
						//处理结束抓包的线程  
						log_info("stop 2222    ");
					 }
                    if (strcmp(action_str, "export") == 0) {
                        handle_export(response);
                    } else if (strcmp(action_str, "save") == 0) {
                        handle_save(request, response);
                    } else {
                      //  cJSON_AddBoolToObject(response, "success", 0);
                       // cJSON_AddStringToObject(response, "message", "未知的操作类型");
                    }
                }
                cJSON_Delete(request);
            }
            free(post_data);
        }
    } else {
        cJSON_AddBoolToObject(response, "success", 0);
        cJSON_AddStringToObject(response, "message", "不支持的请求方法");
    }
    
    // 输出响应
    char *response_str = cJSON_Print(response);
    printf("%s", response_str);
    free(response_str);
    
    // 清理
    cJSON_Delete(response);
    
    return 0;
}
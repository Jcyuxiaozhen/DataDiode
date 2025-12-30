#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <signal.h>
#include <sys/wait.h>
#include "cJSON.h"
#include "main.h"

#define FILTER_RULE_FILE "/var/www/goahead/cgi-bin/filter_rule.json"

// 端口名称映射表
typedef struct {
  char *port_name;
  char *eth_name;
} port_mapping_t;

port_mapping_t port_mappings[] = {
    {"ETH0", "enp1s0f2"}, {"ETH1", "enp1s0f0"}, {"ETH2", "fm1-mac5"},
    {"ETH3", "fm1-mac1"}, {"ETH4", "enp1s0f3"}, {"ETH5", "enp1s0f1"},
    {"ETH6", "fm1-mac6"}, {"ETH7", "fm1-mac2"},
    {NULL, NULL} // 数组结束标记
};

// 检查进程是否运行（简化版）
int is_app_running(char *app_name) {
  char command[512];
  snprintf(command, sizeof(command), "pgrep -f %s > /dev/null", app_name);
  return system(command) == 0;
}

// 将端口名称转换为ETH名称
char *port_to_eth_name(const char *port_name) {
  for (int i = 0; port_mappings[i].port_name != NULL; i++) {
    if (strcmp(port_mappings[i].port_name, port_name) == 0) {
      return port_mappings[i].eth_name;
    }
  }
  return NULL;
}

// 将物理端口名转换为逻辑端口名（ETH0-ETH7）
char *eth_to_port_name(const char *eth_name) {
  for (int i = 0; port_mappings[i].port_name != NULL; i++) {
    if (strcmp(port_mappings[i].eth_name, eth_name) == 0) {
      return port_mappings[i].port_name;
    }
  }
  return NULL;
}

// 更新filter_rule.json配置
// mode 参数用于区分默认回填逻辑：
// single 模式默认生成 ETH0-ETH7；dual 模式默认生成 br0-br3
int update_filter_rule_config(cJSON *traffic_ports, const char *mode) {
  FILE *file = fopen(FILTER_RULE_FILE, "r");
  cJSON *filter_config = NULL;

  if (file) {
    // 读取现有配置
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);

    char *file_content = malloc(file_size + 1);
    if (file_content) {
      fread(file_content, 1, file_size, file);
      file_content[file_size] = '\0';
      filter_config = cJSON_Parse(file_content);
      free(file_content);
    }
    fclose(file);
  }

  if (!filter_config) {
    // 创建新的配置
    filter_config = cJSON_CreateObject();
    cJSON_AddItemToObject(filter_config, "bindings", cJSON_CreateArray());
    cJSON_AddItemToObject(filter_config, "rules", cJSON_CreateArray());
  }

  cJSON *bindings = cJSON_GetObjectItem(filter_config, "bindings");
  if (!bindings) {
    bindings = cJSON_CreateArray();
    cJSON_AddItemToObject(filter_config, "bindings", bindings);
  }
  if (!cJSON_GetObjectItem(filter_config, "rules")) {
    cJSON_AddItemToObject(filter_config, "rules", cJSON_CreateArray());
  }

  // 清空现有绑定
  cJSON_DeleteItemFromObject(filter_config, "bindings");
  bindings = cJSON_CreateArray();
  cJSON_AddItemToObject(filter_config, "bindings", bindings);

  // 根据选择的端口添加绑定
  int index = 1;
  if (traffic_ports && cJSON_IsArray(traffic_ports)) {
    cJSON *port;
    cJSON_ArrayForEach(port, traffic_ports) {
      if (cJSON_IsString(port)) {
        char *interface_name = NULL;
        
        // 检查是否为桥接口名称（br0, br1, br2, br3）
        if (strncmp(port->valuestring, "br", 2) == 0) {
          // 双端模式：直接使用桥接口名称
          interface_name = port->valuestring;
        } else {
          // 单端模式：前端传来的是物理端口名，需要转换为逻辑端口名（ETH0-ETH7）
          interface_name = eth_to_port_name(port->valuestring);
        }
        
        if (interface_name) {
          cJSON *binding = cJSON_CreateObject();
          cJSON_AddNumberToObject(binding, "index", index++);
          cJSON_AddStringToObject(binding, "interface", interface_name);
          cJSON_AddStringToObject(binding, "rule", "null");
          cJSON_AddItemToArray(bindings, binding);
        }
      }
    }
  }

  // 如果没有选择端口，添加默认的null配置
  if (cJSON_GetArraySize(bindings) == 0) {
    if (mode && strcmp(mode, "dual") == 0) {
      // 双端模式默认生成 br0-br3
      const char *default_bridges[] = {"br0", "br1", "br2", "br3"};
      for (int i = 0; i < 4; i++) {
        cJSON *binding = cJSON_CreateObject();
        cJSON_AddNumberToObject(binding, "index", index++);
        cJSON_AddStringToObject(binding, "interface", default_bridges[i]);
        cJSON_AddStringToObject(binding, "rule", "null");
        cJSON_AddItemToArray(bindings, binding);
      }
    } else {
      // 单端模式默认生成 ETH0-ETH7
      for (int i = 0; port_mappings[i].port_name != NULL; i++) {
        cJSON *binding = cJSON_CreateObject();
        cJSON_AddNumberToObject(binding, "index", index++);
        cJSON_AddStringToObject(binding, "interface", port_mappings[i].port_name); // 使用port_name (ETH0-ETH7)
        cJSON_AddStringToObject(binding, "rule", "null");
        cJSON_AddItemToArray(bindings, binding);
      }
    }
  }

  // 保存配置
  file = fopen(FILTER_RULE_FILE, "w");
  if (file) {
    char *json_str = cJSON_Print(filter_config);
    if (json_str) {
      fprintf(file, "%s", json_str);
      free(json_str);
    }
    fclose(file);
    log_message("filter_rule.json updated successfully\n");
  } else {
    log_message("Failed to write filter_rule.json\n");
    cJSON_Delete(filter_config);
    return 0;
  }

  cJSON_Delete(filter_config);
  return 1;
}

int main() {
  char tmp[256];
  memset(tmp, 0, 256);
  log_message("config_file start  \n");
  // 设置响应头

  printf("Content-Type: application/json\r\n\r\n");

  // 读取POST数据
  char *content_length_str = getenv("CONTENT_LENGTH");
  int content_length = 0;

  if (content_length_str) {
    content_length = atoi(content_length_str);
  }

  if (content_length <= 0) {
    cJSON *response = cJSON_CreateObject();
    cJSON_AddBoolToObject(response, "success", 0);
    cJSON_AddStringToObject(response, "message", "No data received");
    printf("%s\n", cJSON_Print(response));
    cJSON_Delete(response);
    log_message("11\n");
    return 1;
  }

  char *post_data = malloc(content_length + 1);
  fread(post_data, 1, content_length, stdin);
  post_data[content_length] = '\0';

  // 解析JSON数据
  cJSON *root = cJSON_Parse(post_data);
  free(post_data);

  if (!root) {
    cJSON *response = cJSON_CreateObject();
    cJSON_AddBoolToObject(response, "success", 0);
    cJSON_AddStringToObject(response, "message", "Invalid JSON data");

    printf("%s\n", cJSON_Print(response));
    log_message(cJSON_Print(response));
    cJSON_Delete(response);
    log_message("22\n");
    return 1;
  }

  // 提取配置数据
  cJSON *operation_mode =
      cJSON_GetObjectItemCaseSensitive(root, "operation_mode");
  cJSON *output_direction =
      cJSON_GetObjectItemCaseSensitive(root, "output_direction");
  cJSON *target_ip = cJSON_GetObjectItemCaseSensitive(root, "target_ip");
  cJSON *target_mac = cJSON_GetObjectItemCaseSensitive(root, "target_mac");

  // 打印接收到的配置

  log_message("Received configuration:\n");
  memset(tmp, 0, 256);
  sprintf(tmp, "Operation Mode: %s\n",
          operation_mode ? operation_mode->valuestring : "N/A");
  log_message(tmp);
  memset(tmp, 0, 256);
  sprintf(tmp, "Output Direction: %s\n",
          output_direction ? output_direction->valuestring : "N/A");
  log_message(tmp);
  memset(tmp, 0, 256);
  sprintf(tmp, "Target IP: %s\n", target_ip ? target_ip->valuestring : "N/A");
  log_message(tmp);
  memset(tmp, 0, 256);
  sprintf(tmp, "Target MAC: %s\n",
          target_mac ? target_mac->valuestring : "N/A");
  log_message(tmp);

  // 处理流量采集端口
  if (operation_mode && strcmp(operation_mode->valuestring, "single") == 0) {
    cJSON *traffic_ports =
        cJSON_GetObjectItemCaseSensitive(root, "traffic_ports");
    if (traffic_ports && cJSON_IsArray(traffic_ports)) {

      log_message("Traffic Ports: ");
      cJSON *port;
      cJSON_ArrayForEach(port, traffic_ports) {
        log_message(port->valuestring);
      }
      log_message(" \n");

      // 在单端模式下更新filter_rule.json配置
      if (!update_filter_rule_config(traffic_ports, "single")) {
        log_message("Failed to update filter_rule.json\n");
      }
    }
  } else {
    cJSON *traffic_bridges =
        cJSON_GetObjectItemCaseSensitive(root, "traffic_bridges");
    if (traffic_bridges && cJSON_IsArray(traffic_bridges)) {

      log_message("Traffic Bridges: ");
      cJSON *bridge;
      cJSON_ArrayForEach(bridge, traffic_bridges) {

        log_message(bridge->valuestring);
      }
      log_message(" \n");

      // 在双端模式下也更新filter_rule.json配置，直接使用桥接口名称
      if (!update_filter_rule_config(traffic_bridges, "dual")) {
        log_message("Failed to update filter_rule.json\n");
      }
    }
  }

  // 保存配置到文件（这里以打印到控制台代替实际文件保存）
  //  FILE *config_file = fopen("/etc/data_diode/interface_config.json", "w");
  FILE *config_file =
      fopen("/var/www/goahead/cgi-bin/interface_config.json", "w+");
  if (config_file) {
    char *json_str = cJSON_Print(root);
    fprintf(config_file, "%s", json_str);
    free(json_str);
    fclose(config_file);
    log_message("config_file save ok \n");
  }

  // 发送响应
  cJSON *response = cJSON_CreateObject();
  cJSON_AddBoolToObject(response, "success", 1);
  cJSON_AddStringToObject(response, "message",
                          "Configuration saved successfully");
  printf("%s\n", cJSON_Print(response));
  log_message(cJSON_Print(response));

  log_message("clear ok\n");
  // 清理
  cJSON_Delete(root);
  log_message("33\n");
  cJSON_Delete(response);
  log_message("44\n");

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
    log_message("chdir failed");
  }
  // system("./port_forwad > /var/log/port_forwad.log 2>&1 &");
  
  // sleep(1);
  //usleep(500000);//500ms
  int result = system("./packet_forwarder > /var/log/packet_forwarderlog.txt 2>&1 &");

  if (result == 0) {
    log_message("Application started successfully");
    // printf("Log file: %s\n", log_file);
  } else {
    log_message("Failed to start application");
  }

  return 0;
}
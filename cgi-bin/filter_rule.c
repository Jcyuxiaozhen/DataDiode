#include "cJSON.h"
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
// 日志函数声明
void log_info(const char *message);
void log_error(const char *message);

// 配置文件路径
#define CONFIG_FILE "/var/www/goahead/cgi-bin/filter_rule.json"
#define LOG_FILE "/var/www/goahead/cgi-bin/filter_rule.log"

// 全局变量
cJSON *g_config = NULL;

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
char *read_post_data() {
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
int read_config_file() {
  FILE *file = fopen(CONFIG_FILE, "r");
  if (!file) {
    // 文件不存在，创建空的配置
    g_config = cJSON_CreateObject();
    cJSON_AddItemToObject(g_config, "bindings", cJSON_CreateArray());
    // 初始化规则数组
    cJSON_AddItemToObject(g_config, "rules", cJSON_CreateArray());
    return 1;
  }

  fseek(file, 0, SEEK_END);
  long file_size = ftell(file);
  fseek(file, 0, SEEK_SET);

  char *file_content = malloc(file_size + 1);
  if (!file_content) {
    fclose(file);
    return 0;
  }

  fread(file_content, 1, file_size, file);
  file_content[file_size] = '\0';
  fclose(file);

  g_config = cJSON_Parse(file_content);
  free(file_content);

  if (!g_config) {
    // 解析失败，创建空的配置
    g_config = cJSON_CreateObject();
    cJSON_AddItemToObject(g_config, "bindings", cJSON_CreateArray());
    // 初始化规则数组
    cJSON_AddItemToObject(g_config, "rules", cJSON_CreateArray());
    return 1;
  }

  // 确保有bindings数组
  cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
  if (!bindings) {
    cJSON_AddItemToObject(g_config, "bindings", cJSON_CreateArray());
  }

  // 确保有rules数组
  cJSON *rules = cJSON_GetObjectItem(g_config, "rules");
  if (!rules) {
    cJSON_AddItemToObject(g_config, "rules", cJSON_CreateArray());
  }

  return 1;
}

// 保存配置文件
int save_config_file() {
  // 确保配置目录存在
  // system("mkdir -p /etc/config");

  FILE *file = fopen(CONFIG_FILE, "w");
  if (!file) {
    return 0;
  }

  char *json_str = cJSON_Print(g_config);
  if (!json_str) {
    fclose(file);
    return 0;
  }

  fprintf(file, "%s", json_str);
  free(json_str);
  fclose(file);

  return 1;
}

// 检查规则是否重复（相同的网卡和规则内容）
int is_duplicate_binding(const char *interface, const char *rule) {
  cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
  if (!bindings)
    return 0;

  cJSON *binding;
  cJSON_ArrayForEach(binding, bindings) {
    cJSON *interface_item = cJSON_GetObjectItem(binding, "interface");
    cJSON *rule_item = cJSON_GetObjectItem(binding, "rule");

    if (interface_item && rule_item &&
        strcmp(interface_item->valuestring, interface) == 0 &&
        strcmp(rule_item->valuestring, rule) == 0) {
      return 1; // 找到重复
    }
  }

  return 0; // 没有重复
}

// 查找绑定规则（通过网卡和规则内容）
cJSON *find_binding_by_interface_and_rule(const char *interface,
                                          const char *rule) {
  cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
  if (!bindings)
    return NULL;

  cJSON *binding;
  cJSON_ArrayForEach(binding, bindings) {
    cJSON *interface_item = cJSON_GetObjectItem(binding, "interface");
    cJSON *rule_item = cJSON_GetObjectItem(binding, "rule");

    if (interface_item && rule_item &&
        strcmp(interface_item->valuestring, interface) == 0 &&
        strcmp(rule_item->valuestring, rule) == 0) {
      return binding;
    }
  }

  return NULL;
}

// 查找绑定规则（通过索引）
cJSON *find_binding_by_index(int index) {
  cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
  if (!bindings)
    return NULL;

  cJSON *binding;
  cJSON_ArrayForEach(binding, bindings) {
    cJSON *index_item = cJSON_GetObjectItem(binding, "index");
    if (index_item && index_item->valueint == index) {
      return binding;
    }
  }

  return NULL;
}

// 获取下一个可用的索引
int get_next_available_index() {
  cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
  if (!bindings || cJSON_GetArraySize(bindings) == 0) {
    return 1;
  }

  int max_index = 0;
  cJSON *binding;
  cJSON_ArrayForEach(binding, bindings) {
    cJSON *index_item = cJSON_GetObjectItem(binding, "index");
    if (index_item && index_item->valueint > max_index) {
      max_index = index_item->valueint;
    }
  }

  return max_index + 1;
}

// 处理保存操作
void handle_save(cJSON *request) {
  log_info("开始处理保存绑定规则请求");

  cJSON *bindings_array = cJSON_GetObjectItem(request, "bindings");
  if (!bindings_array || !cJSON_IsArray(bindings_array)) {
    cJSON_AddStringToObject(g_config, "error", "无效的bindings数据");
    return;
  }

  cJSON *binding;
  int processed_count = 0;
  int added_count = 0;
  int updated_count = 0;
  int skipped_count = 0;

  cJSON_ArrayForEach(binding, bindings_array) {
    cJSON *index_item = cJSON_GetObjectItem(binding, "index");
    cJSON *interface_item = cJSON_GetObjectItem(binding, "interface");
    cJSON *rule_item = cJSON_GetObjectItem(binding, "rule");

    if (!interface_item || !rule_item) {
      skipped_count++;
      continue;
    }

    const char *interface = interface_item->valuestring;
    const char *rule = rule_item->valuestring;

    // 检查是否重复
    if (is_duplicate_binding(interface, rule)) {
      char log_msg[256];
      snprintf(log_msg, sizeof(log_msg), "跳过重复规则: 接口=%s, 规则=%s",
               interface, rule);
      log_info(log_msg);
      skipped_count++;
      continue;
    }

    int index;
    if (index_item) {
      index = index_item->valueint;

      // 检查索引是否已存在
      cJSON *existing_binding = find_binding_by_index(index);
      if (existing_binding) {
        // 更新现有规则
        cJSON *existing_interface =
            cJSON_GetObjectItem(existing_binding, "interface");
        cJSON *existing_rule = cJSON_GetObjectItem(existing_binding, "rule");

        if (existing_interface)
          cJSON_SetValuestring(existing_interface, interface);
        if (existing_rule)
          cJSON_SetValuestring(existing_rule, rule);

        char log_msg[256];
        snprintf(log_msg, sizeof(log_msg), "更新规则 #%d: 接口=%s, 规则=%s",
                 index, interface, rule);
        log_info(log_msg);
        updated_count++;
      } else {
        // 添加新规则
        cJSON *new_binding = cJSON_CreateObject();
        cJSON_AddNumberToObject(new_binding, "index", index);
        cJSON_AddStringToObject(new_binding, "interface", interface);
        cJSON_AddStringToObject(new_binding, "rule", rule);

        cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
        cJSON_AddItemToArray(bindings, new_binding);

        char log_msg[256];
        snprintf(log_msg, sizeof(log_msg), "添加规则 #%d: 接口=%s, 规则=%s",
                 index, interface, rule);
        log_info(log_msg);
        added_count++;
      }
    } else {
      // 没有提供索引，自动分配下一个可用索引
      index = get_next_available_index();

      // 添加新规则
      cJSON *new_binding = cJSON_CreateObject();
      cJSON_AddNumberToObject(new_binding, "index", index);
      cJSON_AddStringToObject(new_binding, "interface", interface);
      cJSON_AddStringToObject(new_binding, "rule", rule);

      cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
      cJSON_AddItemToArray(bindings, new_binding);

      char log_msg[256];
      snprintf(log_msg, sizeof(log_msg), "添加新规则 #%d: 接口=%s, 规则=%s",
               index, interface, rule);
      log_info(log_msg);
      added_count++;
    }

    processed_count++;
  }

  // 保存到文件



  if (save_config_file()) {
    char log_msg[256];
    snprintf(
        log_msg, sizeof(log_msg),
        "绑定规则处理完成: 共处理 %d 条规则 (添加: %d, 更新: %d, 跳过重复: %d)",
        processed_count, added_count, updated_count, skipped_count);
    log_info(log_msg);

    cJSON_AddBoolToObject(g_config, "success", 1);
    cJSON_AddNumberToObject(g_config, "processed", processed_count);
    cJSON_AddNumberToObject(g_config, "added", added_count);
    cJSON_AddNumberToObject(g_config, "updated", updated_count);
    cJSON_AddNumberToObject(g_config, "skipped", skipped_count);
    cJSON_AddStringToObject(g_config, "message", "绑定规则处理成功");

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
 }
else {
  log_error("写入配置文件失败");
  cJSON_AddBoolToObject(g_config, "success", 0);
  cJSON_AddStringToObject(g_config, "message", "写入配置文件失败");
}
}

// 处理删除操作
void handle_delete(cJSON *request) {
  log_info("开始处理删除绑定规则请求");

  cJSON *indexes_array = cJSON_GetObjectItem(request, "indexes");
  if (!indexes_array || !cJSON_IsArray(indexes_array)) {
    cJSON_AddStringToObject(g_config, "error", "无效的indexes数据");
    return;
  }

  cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
  if (!bindings) {
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "没有绑定规则可删除");
    return;
  }

  int deleted_count = 0; // 统计置空数量（沿用变量名避免大改）
  cJSON *index_item;

  // 收集要删除的索引
  int *indexes_to_delete =
      malloc(cJSON_GetArraySize(indexes_array) * sizeof(int));
  int indexes_count = 0;

  cJSON_ArrayForEach(index_item, indexes_array) {
    if (cJSON_IsNumber(index_item)) {
      indexes_to_delete[indexes_count++] = index_item->valueint;
    }
  }

  // 将匹配的规则内容置为字符串"null"
  int i = 0;
  cJSON *binding = cJSON_GetArrayItem(bindings, i);

  while (binding) {
    cJSON *binding_index = cJSON_GetObjectItem(binding, "index");
    if (binding_index) {
      int should_delete = 0;
      for (int j = 0; j < indexes_count; j++) {
        if (indexes_to_delete[j] == binding_index->valueint) {
          should_delete = 1;
          break;
        }
      }

      if (should_delete) {
        cJSON *interface_item = cJSON_GetObjectItem(binding, "interface");
        cJSON *rule_item = cJSON_GetObjectItem(binding, "rule");

        // 将规则内容置为字符串"null"，不删除条目
        if (rule_item && cJSON_IsString(rule_item)) {
          cJSON_SetValuestring(rule_item, "null");
        } else {
          // 若不存在rule字段或类型非法，则补充一个字符串"null"
          cJSON_DeleteItemFromObject(binding, "rule");
          cJSON_AddStringToObject(binding, "rule", "null");
        }

        // 记录日志
        char log_msg[256];
        if (interface_item) {
          snprintf(log_msg, sizeof(log_msg), "置空规则 #%d: 接口=%s -> rule=null",
                   binding_index->valueint, interface_item->valuestring);
        } else {
          snprintf(log_msg, sizeof(log_msg), "置空规则 #%d -> rule=null",
                   binding_index->valueint);
        }
        log_info(log_msg);

        deleted_count++;
        // 递增i以继续检查下一个元素
        i++;
      } else {
        i++;
      }
    } else {
      i++;
    }

    binding = cJSON_GetArrayItem(bindings, i);
  }

  free(indexes_to_delete);

  // 不重新编号：保留原有索引，避免前端/运行时引用失效

  // 保存到文件
  if (save_config_file()) {
    char log_msg[128];
    snprintf(log_msg, sizeof(log_msg), "绑定规则置空成功，置空了 %d 条规则",
             deleted_count);
    log_info(log_msg);

    cJSON_AddBoolToObject(g_config, "success", 1);
    cJSON_AddNumberToObject(g_config, "nullified", deleted_count);
    cJSON_AddStringToObject(g_config, "message", "绑定规则置空成功");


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
    log_error("写入配置文件失败");
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "写入配置文件失败");
  }
}

// 处理获取操作
void handle_get() {
  log_info("处理获取绑定规则请求");

  // 直接返回配置文件内容
  FILE *file = fopen(CONFIG_FILE, "r");
  if (!file) {
    // 返回空的绑定数组
    cJSON_AddBoolToObject(g_config, "success", 1);
    cJSON_AddItemToObject(g_config, "bindings", cJSON_CreateArray());
    // 返回空的规则数组
    cJSON_AddItemToObject(g_config, "rules", cJSON_CreateArray());
    return;
  }

  fseek(file, 0, SEEK_END);
  long file_size = ftell(file);
  fseek(file, 0, SEEK_SET);

  char *file_content = malloc(file_size + 1);
  if (file_content) {
    fread(file_content, 1, file_size, file);
    file_content[file_size] = '\0';

    cJSON *file_config = cJSON_Parse(file_content);
    if (file_config) {
      cJSON_AddBoolToObject(g_config, "success", 1);
      cJSON *bindings = cJSON_GetObjectItem(file_config, "bindings");
      if (bindings) {
        cJSON_AddItemToObject(g_config, "bindings",
                              cJSON_Duplicate(bindings, 1));
      } else {
        cJSON_AddItemToObject(g_config, "bindings", cJSON_CreateArray());
      }
      // 同时返回规则数组
      cJSON *rules = cJSON_GetObjectItem(file_config, "rules");
      if (rules) {
        cJSON_AddItemToObject(g_config, "rules", cJSON_Duplicate(rules, 1));
      } else {
        cJSON_AddItemToObject(g_config, "rules", cJSON_CreateArray());
      }
      cJSON_Delete(file_config);
    } else {
      cJSON_AddBoolToObject(g_config, "success", 1);
      cJSON_AddItemToObject(g_config, "bindings", cJSON_CreateArray());
      cJSON_AddItemToObject(g_config, "rules", cJSON_CreateArray());
    }

    free(file_content);
  } else {
    cJSON_AddBoolToObject(g_config, "success", 1);
    cJSON_AddItemToObject(g_config, "bindings", cJSON_CreateArray());
    cJSON_AddItemToObject(g_config, "rules", cJSON_CreateArray());
  }

  fclose(file);
}

// 保存规则列表（非绑定）
void handle_save_rules(cJSON *request) {
  log_info("开始处理保存规则列表请求");

  cJSON *rules_array = cJSON_GetObjectItem(request, "rules");
  if (!rules_array || !cJSON_IsArray(rules_array)) {
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "无效的rules数据");
    return;
  }

  // 构造新的 rules 数组
  cJSON *new_rules = cJSON_CreateArray();
  cJSON *rule_item;
  int count = 0;
  cJSON_ArrayForEach(rule_item, rules_array) {
    cJSON *id_item = cJSON_GetObjectItem(rule_item, "id");
    cJSON *content_item = cJSON_GetObjectItem(rule_item, "content");
    if (!id_item || !cJSON_IsNumber(id_item) || !content_item || !cJSON_IsString(content_item)) {
      continue; // 跳过不合法项
    }
    cJSON *new_rule = cJSON_CreateObject();
    cJSON_AddNumberToObject(new_rule, "id", id_item->valueint);
    cJSON_AddStringToObject(new_rule, "content", content_item->valuestring);
    cJSON_AddItemToArray(new_rules, new_rule);
    count++;
  }

  // 写入 g_config
  cJSON *existing_rules = cJSON_GetObjectItem(g_config, "rules");
  if (existing_rules) {
    cJSON_ReplaceItemInObject(g_config, "rules", new_rules);
  } else {
    cJSON_AddItemToObject(g_config, "rules", new_rules);
  }

  if (save_config_file()) {
    cJSON_AddBoolToObject(g_config, "success", 1);
    cJSON_AddNumberToObject(g_config, "saved", count);
    cJSON_AddStringToObject(g_config, "message", "规则列表保存成功");
  } else {
    log_error("写入配置文件失败(规则列表)");
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "写入配置文件失败");
  }
}

// 处理添加单个规则操作
void handle_add_single(cJSON *request) {
  log_info("开始处理添加单个绑定规则请求");

  cJSON *interface_item = cJSON_GetObjectItem(request, "interface");
  cJSON *rule_item = cJSON_GetObjectItem(request, "rule");

  if (!interface_item || !rule_item) {
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "缺少interface或rule字段");
    return;
  }

  const char *interface = interface_item->valuestring;
  const char *rule = rule_item->valuestring;

  // 检查是否重复
  if (is_duplicate_binding(interface, rule)) {
    char log_msg[256];
    snprintf(log_msg, sizeof(log_msg), "规则重复，跳过添加: 接口=%s, 规则=%s",
             interface, rule);
    log_info(log_msg);

    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "规则重复，无法添加");
    return;
  }

  // 查找是否已存在相同网卡但规则不同的规则
  cJSON *existing_binding = find_binding_by_interface_and_rule(interface, rule);
  if (existing_binding) {
    // 更新现有规则
    cJSON *existing_rule = cJSON_GetObjectItem(existing_binding, "rule");
    if (existing_rule)
      cJSON_SetValuestring(existing_rule, rule);

    char log_msg[256];
    snprintf(log_msg, sizeof(log_msg), "更新规则: 接口=%s, 规则=%s", interface,
             rule);
    log_info(log_msg);

    cJSON_AddBoolToObject(g_config, "success", 1);
    cJSON_AddStringToObject(g_config, "message", "规则更新成功");
  } else {
    // 添加新规则
    int index = get_next_available_index();

    cJSON *new_binding = cJSON_CreateObject();
    cJSON_AddNumberToObject(new_binding, "index", index);
    cJSON_AddStringToObject(new_binding, "interface", interface);
    cJSON_AddStringToObject(new_binding, "rule", rule);

    cJSON *bindings = cJSON_GetObjectItem(g_config, "bindings");
    cJSON_AddItemToArray(bindings, new_binding);

    char log_msg[256];
    snprintf(log_msg, sizeof(log_msg), "添加新规则 #%d: 接口=%s, 规则=%s",
             index, interface, rule);
    log_info(log_msg);

    cJSON_AddBoolToObject(g_config, "success", 1);
    cJSON_AddNumberToObject(g_config, "index", index);
    cJSON_AddStringToObject(g_config, "message", "规则添加成功");
  }

  // 保存到文件
  if (!save_config_file()) {
    log_error("写入配置文件失败");
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "规则处理成功但保存文件失败");
  }
}

int main() {
  // 设置响应头
  printf("Content-type: application/json\n\n");

  // 初始化响应JSON
  g_config = cJSON_CreateObject();

  // 读取现有配置
  if (!read_config_file()) {
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "读取配置文件失败");

    char *response = cJSON_Print(g_config);
    printf("%s", response);
    free(response);
    cJSON_Delete(g_config);
    return 1;
  }

  // 检查请求方法
  char *request_method = getenv("REQUEST_METHOD");
  char *query_string = getenv("QUERY_STRING");

  if (!request_method) {
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "无法确定请求方法");
  } else if (strcmp(request_method, "GET") == 0 && query_string &&
             strstr(query_string, "action=get")) {
    handle_get();
  } else if (strcmp(request_method, "POST") == 0) {
    char *post_data = read_post_data();
    if (!post_data) {
      cJSON_AddBoolToObject(g_config, "success", 0);
      cJSON_AddStringToObject(g_config, "message", "无法读取POST数据");
    } else {
      log_info(post_data); // 记录收到的POST数据

      cJSON *request = cJSON_Parse(post_data);
      if (!request) {
        cJSON_AddBoolToObject(g_config, "success", 0);
        cJSON_AddStringToObject(g_config, "message", "解析JSON数据失败");
      } else {
        cJSON *action = cJSON_GetObjectItem(request, "action");
        if (!action) {
          cJSON_AddBoolToObject(g_config, "success", 0);
          cJSON_AddStringToObject(g_config, "message", "缺少action字段");
        } else {
          const char *action_str = action->valuestring;

          if (strcmp(action_str, "save") == 0) {
            handle_save(request);
          } else if (strcmp(action_str, "delete") == 0) {
            handle_delete(request);
          } else if (strcmp(action_str, "add") == 0) {
            handle_add_single(request);
          } else if (strcmp(action_str, "save_rules") == 0) {
            handle_save_rules(request);
          } else {
            cJSON_AddBoolToObject(g_config, "success", 0);
            cJSON_AddStringToObject(g_config, "message", "未知的操作类型");
          }
        }
        cJSON_Delete(request);
      }
      free(post_data);
    }
  } else {
    cJSON_AddBoolToObject(g_config, "success", 0);
    cJSON_AddStringToObject(g_config, "message", "不支持的请求方法");
  }

  // 输出响应
  char *response = cJSON_Print(g_config);
  printf("%s", response);
  free(response);

  // 清理
  cJSON_Delete(g_config);

  return 0;
}
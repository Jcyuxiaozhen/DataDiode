#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "cJSON.h"
#include "write_log.h"

static void send_http_header(const char *content_type) {
  printf("Content-Type: %s\r\n", content_type);
  printf("Access-Control-Allow-Origin: *\r\n");
  printf("Access-Control-Allow-Methods: POST, GET, OPTIONS\r\n");
  printf("Access-Control-Allow-Headers: Content-Type\r\n\r\n");
}

static char *read_post_data(void) {
  const char *len_str = getenv("CONTENT_LENGTH");
  if (!len_str) return NULL;
  int len = atoi(len_str);
  if (len <= 0) return NULL;
  char *buf = (char *)malloc(len + 1);
  if (!buf) return NULL;
  size_t rd = fread(buf, 1, len, stdin);
  buf[rd] = '\0';
  return buf;
}

static const char *get_client_ip(void) {
  const char *ip = getenv("REMOTE_ADDR");
  if (!ip || !*ip) ip = getenv("HTTP_X_FORWARDED_FOR");
  if (!ip || !*ip) ip = getenv("HTTP_X_REAL_IP");
  if (!ip || !*ip) ip = "unknown";
  return ip;
}

static int map_result_to_severity(const char *result) {
  if (!result) return 2; // 默认信息
  if (strcmp(result, "success") == 0) return 2;
  if (strcmp(result, "warning") == 0) return 3;
  return 4; // 失败/其他
}

int main(void) {
  send_http_header("application/json; charset=utf-8");

  char *post = read_post_data();
  if (!post) {
    printf("{\"success\":false,\"message\":\"无法读取请求数据\"}");
    return 0;
  }

  cJSON *req = cJSON_Parse(post);
  if (!req) {
    free(post);
    printf("{\"success\":false,\"message\":\"JSON解析失败\"}");
    return 0;
  }

  // 支持两种结构：顶层字段或 data 子对象
  cJSON *data = cJSON_GetObjectItem(req, "data");
  cJSON *root = data && cJSON_IsObject(data) ? data : req;

  // 可选 command 字段（不强制）
  const char *command = cJSON_GetStringValue(cJSON_GetObjectItem(req, "command"));
  if (command && strcmp(command, "write_log") != 0) {
    cJSON_Delete(req);
    free(post);
    printf("{\"success\":false,\"message\":\"不支持的命令\"}");
    return 0;
  }

  // 提取字段
  const char *username = cJSON_GetStringValue(cJSON_GetObjectItem(root, "username"));
  const char *device_type = cJSON_GetStringValue(cJSON_GetObjectItem(root, "device_type"));
  const char *module = cJSON_GetStringValue(cJSON_GetObjectItem(root, "module"));
  const char *log_type = cJSON_GetStringValue(cJSON_GetObjectItem(root, "log_type"));
  const char *content = cJSON_GetStringValue(cJSON_GetObjectItem(root, "content"));
  const char *result = cJSON_GetStringValue(cJSON_GetObjectItem(root, "result"));
  int pri = 10; // 默认PRI
  cJSON *pri_json = cJSON_GetObjectItem(root, "pri");
  if (cJSON_IsNumber(pri_json)) pri = pri_json->valueint;

  // 默认值处理
  const char *hostname =  "CRSC"; // 平台日志使用用户名
  const char *dev = (device_type && *device_type) ? device_type : "ISM"; // 平台日志统一写ISM
  const char *mod = (module && *module) ? module : "SYSM"; // 平台模块默认为SYSM（如需区分可传login/user_management等）
  const char *lt = (log_type && *log_type) ? log_type : "OPERLOG(1)"; // 操作事件
  int severity = map_result_to_severity(result);

  // 组合内容并附带IP
  const char *client_ip = get_client_ip();
  char final_content[512];
  const char *user_for_content = (username && *username) ? username : "unknown";
  const char *result_str = (result && *result) ? result : "failure";
  int success_flag = (strcmp(result_str, "success") == 0 || strcmp(result_str, "成功") == 0);
  const char *result_cn = success_flag ? "成功" : "失败";
  int error_code = success_flag ? 0 : 1;

  // 若为登录模块，按规范格式化内容
  if (module && strcmp(module, "login") == 0) {
    snprintf(final_content, sizeof(final_content),
             "client-type(84):web;user-name(85):%s;host-ip(86):%s;error-code(87):%d;用户登录:%s。result:%s",
             user_for_content,
             client_ip,
             error_code,
             success_flag ? "登录成功" : "登录失败",
             result_cn);
  } else if (module && strcmp(module, "logout") == 0) {
    // 登出模块按规范格式化内容
    snprintf(final_content, sizeof(final_content),
             "client-type(84):web;user-name(85):%s;host-ip(86):%s;error-code(87):%d;用户登出:%s。result:%s",
             user_for_content,
             client_ip,
             error_code,
             success_flag ? "登出成功" : "登出失败",
             result_cn);
  } else if (module && strcmp(module, "user_management") == 0) {
    // 用户管理模块按规范格式化内容（使用前端传来的 content 作为动作描述）
    const char *action_msg = (content && *content) ? content : (success_flag ? "操作成功" : "操作失败");
    snprintf(final_content, sizeof(final_content),
             "client-type(84):web;user-name(85):%s;host-ip(86):%s;error-code(87):%d;用户管理:%s。result:%s",
             user_for_content,
             client_ip,
             error_code,
             action_msg,
             result_cn);
  } 
  else if (module && strcmp(module, "system_config") == 0) {
    // 系统配置/设置模块按规范格式化内容
    const char *action_msg = (content && *content) ? content : (success_flag ? "操作成功" : "操作失败");
    snprintf(final_content, sizeof(final_content),
             "client-type(84):web;user-name(85):%s;host-ip(86):%s;error-code(87):%d;系统设置:%s。result:%s",
             user_for_content,
             client_ip,
             error_code,
             action_msg,
             result_cn);
  }
  else if (module && strcmp(module, "operation") == 0) {
    // 系统设置/配置管理模块按规范格式化内容
    const char *action_msg = (content && *content) ? content : (success_flag ? "操作成功" : "操作失败");
    snprintf(final_content, sizeof(final_content),
             "client-type(84):web;user-name(85):%s;host-ip(86):%s;error-code(87):%d;操作设置:%s。result:%s",
             user_for_content,
             client_ip,
             error_code,
             action_msg,
             result_cn);
  } 
  else if (module && strcmp(module, "factory_reset") == 0) {
    // 恢复出厂设置模块按规范格式化内容
    const char *action_msg = (content && *content) ? content : (success_flag ? "恢复出厂设置成功" : "恢复出厂设置失败");
    snprintf(final_content, sizeof(final_content),
             "client-type(84):web;user-name(85):%s;host-ip(86):%s;error-code(87):%d;恢复出厂设置:%s。result:%s",
             user_for_content,
             client_ip,
             error_code,
             action_msg,
             result_cn);
  } 
  else if (module && strcmp(module, "security") == 0) {
    // 安全模块按规范格式化内容
    const char *action_msg = (content && *content) ? content : (success_flag ? "安全事件" : "安全告警");
    snprintf(final_content, sizeof(final_content),
             "client-type(84):web;user-name(85):%s;host-ip(86):%s;error-code(87):%d;%s",
             user_for_content,
             client_ip,
             error_code,
             action_msg);
  } 
  else if (module && strcmp(module, "system") == 0) {
    // 告警模块按指定格式处理：alarmTime:YYYY-MM-DD HH:MM:SS;ip:IP_ADDRESS;type:ALARM_TYPE;msg:ALARM_MESSAGE;
      // 如果没有content，生成默认的告警格式
      time_t now = time(NULL);
      struct tm *tm_info = localtime(&now);
      char timestamp[32];
      strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", tm_info);
      
      snprintf(final_content, sizeof(final_content),
               "user-name:%s;alarmTime:%s;ip:%s;msg:%s;",
               user_for_content, timestamp, client_ip, content);
    
  } 
  else {
    // 其他模块保留原始内容，但统一包含用户名、IP及中文结果
    if (content && *content) {
      snprintf(final_content, sizeof(final_content),
               "username:%s, %s, host-ip(86):%s, result:%s",
               user_for_content, content, client_ip, result_cn);
    } else {
      snprintf(final_content, sizeof(final_content),
               "username:%s, 操作事件, host-ip(86):%s, result:%s",
               user_for_content, client_ip, result_cn);
    }
  }

  // 写入日志（平台类不写MAC）
  int rc = write_crsc_log(CRSC_DEFAULT_LOG_PATH, pri, hostname, dev, mod, severity,
                          NULL, lt, final_content, NULL);

  cJSON_Delete(req);
  free(post);

  if (rc == 0) {
    fprintf(stdout, "{\"success\":true,\"message\":\"日志写入成功\"}");
  } else {
    fprintf(stderr, "{\"success\":false,\"message\":\"日志写入失败\"}");
  }
  return 0;
}
// CGI: Parse CRSC-formatted device logs and interact like audit.cgi
/*
 * 说明：默认日志文件 `/var/log/crsc/cpu_alarm.txt`
 *
 * -
 * 作用：作为设备日志查询的默认数据源，前端无需传入路径，后端直接读取该系统日志。
 * - 位置：Linux 系统绝对路径
 * `/var/log/crsc/cpu_alarm.txt`；为便于在开发环境调试，打开失败时会尝试相对路径回退（见
 * fopen_with_fallback）。
 * - 格式：CRSC 风格设备日志，每行按以下顺序解析：
 *   `<pri>YYYY-MM-DD HH:MM:SS 主机%%--设备/模块/严重级别/可选IP: 日志类型:
 * 内容...` 其中：
 *     - type 映射到 module 字段（前端筛选项“类型”与 module 对应）
 *     - ip/username/result 从内容中提取（若内容缺失 IP，则回退使用 CRSC
 * 字段中的可选 IP）
 * - 可替换（可选）：前端也可通过 POST JSON 的 `file` 字段传入 `/var/log/crsc/`
 * 目录下其他文件（须通过校验）。未提供则使用默认路径。
 * - 安全：仅允许以 `/var/log/crsc/` 开头的绝对路径，拒绝包含 `..`
 * 的路径，以防越权访问。
 */
#include "cJSON.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Forward declaration to avoid implicit declaration when used before definition
static const char *ci_strstr(const char *haystack, const char *needle);

// 默认系统日志路径（前端不需传入路径）
static const char *DEFAULT_LOG_PATH = "/var/log/crsc/log.txt";

typedef struct {
  char pri[10];
  char timestamp[20];
  char hostname[20];
  char device_type[10];
  char module[32];
  char severity[5];
  char ip[45];
  char log_type[20];
  char content[300];
} ParsedLog;

typedef struct {
  char ip[45];
  char username[64];
  char result[20];
} Derived;

static const char *skip_spaces(const char *str) {
  while (*str == ' ')
    str++;
  return str;
}

static void extract_crsc_log_fields(const char *log_line, ParsedLog *parsed) {
  memset(parsed, 0, sizeof(ParsedLog));
  const char *p = log_line;

  if (*p == '<') {
    p++;
    const char *pri_end = strchr(p, '>');
    if (pri_end) {
      int len = (int)(pri_end - p);
      if (len > (int)sizeof(parsed->pri) - 1)
        len = (int)sizeof(parsed->pri) - 1;
      strncpy(parsed->pri, p, len);
      parsed->pri[len] = '\0';
      p = pri_end + 1;
    }
  }

  p = skip_spaces(p);
  if ((int)strlen(p) >= 19) {
    strncpy(parsed->timestamp, p, 19);
    parsed->timestamp[19 - 1] = parsed->timestamp[19 - 1];
    p += 19;
  }

  p = skip_spaces(p);
  const char *host_end = strstr(p, "%%--");
  if (host_end) {
    int len = (int)(host_end - p);
    if (len > (int)sizeof(parsed->hostname) - 1)
      len = (int)sizeof(parsed->hostname) - 1;
    strncpy(parsed->hostname, p, len);
    parsed->hostname[len] = '\0';
    p = host_end + 4;
  }

  const char *aaa_end = strchr(p, '/');
  if (aaa_end) {
    int len = (int)(aaa_end - p);
    if (len > (int)sizeof(parsed->device_type) - 1)
      len = (int)sizeof(parsed->device_type) - 1;
    strncpy(parsed->device_type, p, len);
    parsed->device_type[len] = '\0';
    p = aaa_end + 1;
  }

  const char *bbb_end = strchr(p, '/');
  if (bbb_end) {
    int len = (int)(bbb_end - p);
    if (len > (int)sizeof(parsed->module) - 1)
      len = (int)sizeof(parsed->module) - 1;
    strncpy(parsed->module, p, len);
    parsed->module[len] = '\0';
    p = bbb_end + 1;
  }

  const char *c_end = strchr(p, '/');
  if (c_end) {
    int len = (int)(c_end - p);
    if (len > (int)sizeof(parsed->severity) - 1)
      len = (int)sizeof(parsed->severity) - 1;
    strncpy(parsed->severity, p, len);
    parsed->severity[len] = '\0';
    p = c_end + 1;
  }

  // IP (optional, before ':') — older format may have it here
  const char *ip_end = strchr(p, '/');
  const char *colon_pos = strchr(p, ':');
  if (ip_end && (!colon_pos || ip_end < colon_pos)) {
    int len = (int)(ip_end - p);
    if (len > (int)sizeof(parsed->ip) - 1)
      len = (int)sizeof(parsed->ip) - 1;
    if (len > 0) {
      strncpy(parsed->ip, p, len);
      parsed->ip[len] = '\0';
    }
    p = ip_end + 1;
  } else {
    parsed->ip[0] = '\0';
  }

  const char *logtype_end = strchr(p, ':');
  if (logtype_end) {
    int len = (int)(logtype_end - p);
    if (len > (int)sizeof(parsed->log_type) - 1)
      len = (int)sizeof(parsed->log_type) - 1;
    strncpy(parsed->log_type, p, len);
    parsed->log_type[len] = '\0';
    p = logtype_end + 1;
  }

  p = skip_spaces(p);
  strncpy(parsed->content, p, sizeof(parsed->content) - 1);
  parsed->content[sizeof(parsed->content) - 1] = '\0';
  parsed->content[strcspn(parsed->content, "\n")] = '\0';

  // 在解析完成后对模块进行归一化，修复诸如 "system_co" 截断问题
  // 归一化目标：统一输出为 "system_config"，便于前端分类与展示
  {
    char m[64];
    // 将 module 转为小写以做容错匹配
    size_t ml = strlen(parsed->module);
    size_t i;
    for (i = 0; i < ml && i < sizeof(m) - 1; i++) {
      m[i] = (char)tolower((unsigned char)parsed->module[i]);
    }
    m[i] = '\0';

    // 以内容作为辅助信号，匹配“配置”关键字
    int content_has_config = 0;
    if (ci_strstr(parsed->content, "配置") || ci_strstr(parsed->content, "config")) {
      content_has_config = 1;
    }

    // 容错规则：常见别名/截断统一归入 system_config
    if (
        strcmp(m, "system_config") == 0 ||
        strcmp(m, "sys_config") == 0 ||
        strcmp(m, "config_change") == 0 ||
        strcmp(m, "configuration") == 0 ||
        strcmp(m, "config") == 0 ||
        (strncmp(m, "system_co", 9) == 0) ||
        (strncmp(m, "system_conf", 11) == 0) ||
        (strncmp(m, "sys_conf", 8) == 0) ||
        (strncmp(m, "config_ch", 10) == 0) ||
        (strstr(m, "config") != NULL) ||
        content_has_config) {
      strncpy(parsed->module, "system_config", sizeof(parsed->module) - 1);
      parsed->module[sizeof(parsed->module) - 1] = '\0';
    }
  }
}

static const char *severity_to_result(const char *sev) {
  if (!sev || !*sev)
    return "success";
  int s = atoi(sev);
  if (s <= 1)
    return "failure";
  if (s <= 3)
    return "warning";
  return "success";
}

// ------ Utilities to interact like audit.cgi ------
static void send_http_header(const char *content_type) {
  printf("Content-Type: %s\r\n", content_type);
  printf("Access-Control-Allow-Origin: *\r\n");
  printf("Access-Control-Allow-Methods: POST, GET, OPTIONS\r\n");
  printf("Access-Control-Allow-Headers: Content-Type\r\n\r\n");
}

static char *read_post_data(void) {
  char *content_length_str = getenv("CONTENT_LENGTH");
  if (content_length_str == NULL)
    return NULL;
  size_t content_length = (size_t)atoi(content_length_str);
  if (content_length == 0 || content_length > 200000)
    return NULL;
  char *data = (char *)malloc(content_length + 1);
  if (!data)
    return NULL;
  if (fread(data, 1, content_length, stdin) != content_length) {
    free(data);
    return NULL;
  }
  data[content_length] = '\0';
  return data;
}

// Simple query string parser to get `file` parameter
static void get_query_param(const char *query, const char *name, char *out,
                            size_t out_size) {
  if (!query || !name || !out || out_size == 0)
    return;
  size_t name_len = strlen(name);
  const char *p = query;
  out[0] = '\0';
  while (p && *p) {
    const char *eq = strchr(p, '=');
    if (!eq)
      break;
    size_t key_len = (size_t)(eq - p);
    const char *amp = strchr(eq + 1, '&');
    size_t val_len = amp ? (size_t)(amp - (eq + 1)) : strlen(eq + 1);
    if (key_len == name_len && strncmp(p, name, name_len) == 0) {
      if (val_len >= out_size)
        val_len = out_size - 1;
      memcpy(out, eq + 1, val_len);
      out[val_len] = '\0';
      return;
    }
    p = amp ? amp + 1 : NULL;
  }
}

static int validate_path(const char *path) {
  if (!path || !*path)
    return 0;
  if (strstr(path, ".."))
    return 0;
  // 仅允许以 /var/log/crsc/ 开头的绝对路径，防止越权访问其他目录
  if (strncmp(path, "/var/log/crsc/", 14) != 0)
    return 0;
  return 1;
}

// 打开文件的回退逻辑：
// 1) 优先尝试按传入的绝对路径打开（Linux 路径）
// 2) 若失败，尝试开发环境中的相对路径：
//    - var/log/crsc/<name>
//    - ../var/log/crsc/<name>（CGI 在 cgi-bin/ 工作目录下时）
//    - cgi-bin/../var/log/crsc/<name>（稳妥兼容）
static FILE *fopen_with_fallback(const char *path) {
  FILE *fp = fopen(path, "r");
  if (fp)
    return fp;
  if (strncmp(path, "/var/log/crsc/", 14) == 0) {
    const char *basename = path + 14; // e.g. cpu_alarm.txt
    char rel1[256];
    snprintf(rel1, sizeof(rel1), "var/log/crsc/%s", basename);
    fp = fopen(rel1, "r");
    if (fp)
      return fp;
    char rel2[256];
    snprintf(rel2, sizeof(rel2), "../var/log/crsc/%s", basename);
    fp = fopen(rel2, "r");
    if (fp)
      return fp;
    char rel3[256];
    snprintf(rel3, sizeof(rel3), "cgi-bin/../var/log/crsc/%s", basename);
    fp = fopen(rel3, "r");
    if (fp)
      return fp;
  }
  return NULL;
}

// ---------- Content extraction ----------
static int extract_ipv4_from_content(const char *text, char *out,
                                     size_t out_size) {
  if (!text || !out || out_size == 0)
    return 0;
  for (const char *p = text; *p; p++) {
    int a, b, c, d;
    if (sscanf(p, "%d.%d.%d.%d", &a, &b, &c, &d) == 4) {
      if ((unsigned)a <= 255 && (unsigned)b <= 255 && (unsigned)c <= 255 &&
          (unsigned)d <= 255) {
        snprintf(out, out_size, "%d.%d.%d.%d", a, b, c, d);
        return 1;
      }
    }
  }
  return 0;
}

static const char *ci_strstr(const char *haystack, const char *needle) {
  if (!haystack || !needle)
    return NULL;
  size_t nlen = strlen(needle);
  if (nlen == 0)
    return haystack;
  for (const char *p = haystack; *p; p++) {
    if (tolower((unsigned char)*p) == tolower((unsigned char)needle[0])) {
      size_t i = 1;
      while (i < nlen && p[i] &&
             tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
        i++;
      if (i == nlen)
        return p;
    }
  }
  return NULL;
}

static void trim_token(char *s) {
  if (!s)
    return;
  size_t len = strlen(s);
  while (len > 0 &&
         (s[len - 1] == ' ' || s[len - 1] == ',' || s[len - 1] == ';' ||
          s[len - 1] == '\n' || s[len - 1] == '\r')) {
    s[len - 1] = '\0';
    len--;
  }
}

// 规范化用户名：去掉前导分隔符，提取冒号后的主体
static void normalize_username(char *s) {
  if (!s)
    return;
  // 去除前导的 '-', ':', '=', ' '
  size_t start = 0;
  while (s[start] == '-' || s[start] == ':' || s[start] == '=' || s[start] == ' ')
    start++;
  if (start > 0)
    memmove(s, s + start, strlen(s + start) + 1);
  // 若包含冒号，仅保留最后一个冒号之后的内容（如 name(85):admin -> admin）
  char *last_colon = strrchr(s, ':');
  if (last_colon && *(last_colon + 1)) {
    memmove(s, last_colon + 1, strlen(last_colon + 1) + 1);
  }
  trim_token(s);
}

static int extract_token_value(const char *text, const char *key, char *out,
                               size_t out_size) {
  const char *pos = ci_strstr(text, key);
  if (!pos)
    return 0;
  pos += strlen(key);
  while (*pos == ' ' || *pos == '=' || *pos == ':' || *pos == '-')
    pos++;
  size_t i = 0;
  while (pos[i] && i < out_size - 1) {
    char ch = pos[i];
    if (ch == ' ' || ch == ',' || ch == ';' || ch == '\n' || ch == '\r')
      break;
    out[i++] = ch;
  }
  out[i] = '\0';
  trim_token(out);
  return i > 0;
}

static void derive_from_content(const ParsedLog *p, Derived *d) {
  memset(d, 0, sizeof(*d));
  // IP from content or fallback CRSC field
  if (!extract_ipv4_from_content(p->content, d->ip, sizeof(d->ip))) {
    if (p->ip[0])
      strncpy(d->ip, p->ip, sizeof(d->ip) - 1);
  }
  // Username from tokens
  if (!extract_token_value(p->content, "username", d->username,
                           sizeof(d->username))) {
    if (!extract_token_value(p->content, "user", d->username,
                             sizeof(d->username))) {
      if (!extract_token_value(p->content, "用户名", d->username,
                               sizeof(d->username))) {
        if (!extract_token_value(p->content, "用户", d->username,
                                 sizeof(d->username))) {
          // fallback: hostname
          strncpy(d->username, p->hostname, sizeof(d->username) - 1);
        }
      }
    }
  }
  // 统一用户名展示样式（例如 "-name(85):admin" -> "admin"）
  normalize_username(d->username);
  // Result: success/fail/warning from keywords or severity
  const char *c = p->content;
  if (ci_strstr(c, "成功") || ci_strstr(c, "success") || ci_strstr(c, "ok") ||
      ci_strstr(c, "allowed")) {
    strncpy(d->result, "success", sizeof(d->result) - 1);
  } else if (ci_strstr(c, "失败") || ci_strstr(c, "fail") ||
             ci_strstr(c, "failure") || ci_strstr(c, "error") ||
             ci_strstr(c, "denied") || ci_strstr(c, "拒绝")) {
    strncpy(d->result, "failure", sizeof(d->result) - 1);
  } else if (ci_strstr(c, "告警") || ci_strstr(c, "warning") ||
             ci_strstr(c, "报警")) {
    strncpy(d->result, "warning", sizeof(d->result) - 1);
  } else {
    strncpy(d->result, severity_to_result(p->severity), sizeof(d->result) - 1);
  }
}

// ---------- Time parsing and filtering ----------
static time_t parse_time_yyyy_mm_dd_hh_mm_ss(const char *s) {
  if (!s)
    return -1;
  struct tm tmv;
  memset(&tmv, 0, sizeof(tmv));
  int Y, M, D, h, m, sec = 0;
  
  // 尝试解析完整格式: YYYY-MM-DD HH:MM:SS
  if (sscanf(s, "%d-%d-%d %d:%d:%d", &Y, &M, &D, &h, &m, &sec) == 6) {
    tmv.tm_year = Y - 1900;
    tmv.tm_mon = M - 1;
    tmv.tm_mday = D;
    tmv.tm_hour = h;
    tmv.tm_min = m;
    tmv.tm_sec = sec;
    tmv.tm_isdst = -1;
    return mktime(&tmv);
  }
  
  // 尝试解析HTML5 datetime-local格式: YYYY-MM-DDTHH:MM
  if (sscanf(s, "%d-%d-%dT%d:%d", &Y, &M, &D, &h, &m) == 5) {
    tmv.tm_year = Y - 1900;
    tmv.tm_mon = M - 1;
    tmv.tm_mday = D;
    tmv.tm_hour = h;
    tmv.tm_min = m;
    tmv.tm_sec = 0;  // 默认秒数为0
    tmv.tm_isdst = -1;
    return mktime(&tmv);
  }
  
  // 尝试解析不带秒数的格式: YYYY-MM-DD HH:MM
  if (sscanf(s, "%d-%d-%d %d:%d", &Y, &M, &D, &h, &m) == 5) {
    tmv.tm_year = Y - 1900;
    tmv.tm_mon = M - 1;
    tmv.tm_mday = D;
    tmv.tm_hour = h;
    tmv.tm_min = m;
    tmv.tm_sec = 0;  // 默认秒数为0
    tmv.tm_isdst = -1;
    return mktime(&tmv);
  }
  
  return -1;
}

static int matches_criteria(const ParsedLog *p, const Derived *d,
                            const char *start_time, const char *end_time,
                            const char *log_type, const char *username,
                            const char *ip, const char *content,
                            const char *device_type_filter) {
  // 设备/平台类型筛选（AAA 字段），为空则不过滤
  if (device_type_filter && *device_type_filter) {
    if (strcmp(p->device_type, device_type_filter) != 0)
      return 0;
  }
  if (start_time && *start_time) {
    time_t st = parse_time_yyyy_mm_dd_hh_mm_ss(start_time);
    time_t pt = parse_time_yyyy_mm_dd_hh_mm_ss(p->timestamp);
    if (st != -1 && pt != -1 && pt < st)
      return 0;
  }
  if (end_time && *end_time) {
    time_t et = parse_time_yyyy_mm_dd_hh_mm_ss(end_time);
    time_t pt = parse_time_yyyy_mm_dd_hh_mm_ss(p->timestamp);
    if (et != -1 && pt != -1 && pt > et)
      return 0;
  }
  if (log_type && *log_type) {
    // 类型精确匹配（避免 system_config 落入 system）
    if (strcmp(p->module, log_type) != 0)
      return 0; // type 对应 module，要求完全相等
  }
  if (username && *username) {
    if (!strstr(d->username, username))
      return 0;
  }
  if (ip && *ip) {
    if (!strstr(d->ip, ip))
      return 0;
  }
  if (content && *content) {
    if (!strstr(p->content, content))
      return 0;
  }
  return 1;
}

// 增加 device_type_filter 参数，用于区分设备日志（IFW）与平台日志（ISM）
static cJSON *query_logs_from_file(const char *file_path,
                                   const char *start_time, const char *end_time,
                                   const char *log_type, const char *username,
                                   const char *ip, const char *content,
                                   const char *device_type_filter,
                                   int page, int page_size) {
  // 说明：这里优先尝试按系统绝对路径打开；若失败，进行相对路径回退（见
  // fopen_with_fallback）。
  FILE *fp = fopen_with_fallback(file_path);
  if (!fp)
    return NULL;

  cJSON *logs_array = cJSON_CreateArray();
  cJSON *result = cJSON_CreateObject();
  char line[512];
  int total_count = 0;
  int matched_count = 0;
  int start_index = (page - 1) * page_size;
  int end_index = start_index + page_size;
  
  // 事件类型统计计数器
  int login_count = 0;
  int logout_count = 0;
  int config_count = 0;
  int user_mgmt_count = 0;
  int system_count = 0;
  int security_count = 0;
  int operation_count = 0;

  // First pass: count total and categorize events
  while (fgets(line, sizeof(line), fp)) {
    ParsedLog p;
    extract_crsc_log_fields(line, &p);
    Derived d;
    derive_from_content(&p, &d);
    if (matches_criteria(&p, &d, start_time, end_time, log_type, username, ip,
                         content, device_type_filter)) {
      total_count++;
      
      // 事件类型分类统计（与前端逻辑保持一致）
      const char *module_lower = p.module;
      const char *content_lower = p.content;
      
      // 判断是否为配置变更事件（优先级最高）
      int is_config_type = (
        (module_lower && (strstr(module_lower, "system_config") || 
                         strstr(module_lower, "sys_config") ||
                         strstr(module_lower, "config_change") ||
                         strstr(module_lower, "configuration") ||
                         strstr(module_lower, "config"))) ||
        (content_lower && (strstr(content_lower, "系统设置") ||
                          strstr(content_lower, "配置") ||
                          strstr(content_lower, "config")))
      );
      
      if (is_config_type) {
        config_count++;
      } else if ((module_lower && (strstr(module_lower, "login") || strstr(module_lower, "登录"))) ||
                 (content_lower && (strstr(content_lower, "登录") || strstr(content_lower, "login")))) {
        login_count++;
      } else if ((module_lower && (strstr(module_lower, "logout") || strstr(module_lower, "登出"))) ||
                 (content_lower && (strstr(content_lower, "登出") || strstr(content_lower, "logout")))) {
        logout_count++;
      } else if ((module_lower && (strstr(module_lower, "operation") || strstr(module_lower, "操作"))) ||
                 (content_lower && (strstr(content_lower, "操作") || strstr(content_lower, "operation")))) {
        operation_count++;
      } else if ((module_lower && (strstr(module_lower, "user") || strstr(module_lower, "用户管理"))) ||
                 (content_lower && (strstr(content_lower, "用户") || strstr(content_lower, "user")))) {
        user_mgmt_count++;
      } else if ((module_lower && (strstr(module_lower, "system") || strstr(module_lower, "系统事件") || strstr(module_lower, "系统"))) ||
                 (content_lower && strstr(content_lower, "system"))) {
        system_count++;
      } else if ((module_lower && (strstr(module_lower, "security") || strstr(module_lower, "安全"))) ||
                 (content_lower && (strstr(content_lower, "安全") || strstr(content_lower, "security")))) {
        security_count++;
      } else {
        // 默认归类为操作事件
        operation_count++;
      }
    }
  }
  rewind(fp);

  while (fgets(line, sizeof(line), fp)) {
    ParsedLog p;
    extract_crsc_log_fields(line, &p);
    Derived d;
    derive_from_content(&p, &d);
    if (matches_criteria(&p, &d, start_time, end_time, log_type, username, ip,
                         content, device_type_filter)) {
      if (matched_count >= start_index && matched_count < end_index) {
        cJSON *item = cJSON_CreateObject();
        // 映射到前端审计字段：type 对应 module；ip/username/result 从内容中提取
        cJSON_AddStringToObject(item, "timestamp", p.timestamp);
        cJSON_AddStringToObject(item, "type", p.module);
        // 规则：只要类型为“system”，结果统一显示为 success
        const char *final_result = d.result;
        if (strcmp(p.module, "system") == 0) {
          final_result = "success";
        }
        cJSON_AddStringToObject(item, "result", final_result);
        cJSON_AddStringToObject(item, "username", d.username);
        cJSON_AddStringToObject(item, "ip", d.ip);
        cJSON_AddStringToObject(item, "content", p.content);
        // 根据 AAA 字段映射来源：IFW=设备日志，ISM=平台日志
        if (strcmp(p.device_type, "IFW") == 0) {
          cJSON_AddStringToObject(item, "source", "device");
        } else if (strcmp(p.device_type, "ISM") == 0) {
          cJSON_AddStringToObject(item, "source", "platform");
        } else {
          cJSON_AddStringToObject(item, "source", "unknown");
        }
        cJSON_AddItemToArray(logs_array, item);
      }
      matched_count++;
    }
  }
  fclose(fp);

  // 打印事件类型统计到 stderr
  fprintf(stderr, "=== Event Type Statistics ===\n");
  fprintf(stderr, "Login Events: %d\n", login_count);
  fprintf(stderr, "Logout Events: %d\n", logout_count);
  fprintf(stderr, "Configuration Changes: %d\n", config_count);
  fprintf(stderr, "User Management: %d\n", user_mgmt_count);
  fprintf(stderr, "System Events: %d\n", system_count);
  fprintf(stderr, "Security Events: %d\n", security_count);
  fprintf(stderr, "Operation Events: %d\n", operation_count);
  fprintf(stderr, "Total Events: %d\n", total_count);
  fprintf(stderr, "=============================\n");

  cJSON_AddItemToObject(result, "logs", logs_array);
  cJSON_AddNumberToObject(result, "total", total_count);
  cJSON_AddNumberToObject(result, "page", page);
  cJSON_AddNumberToObject(result, "pageSize", page_size);
  cJSON_AddNumberToObject(result, "totalPages",
                          (total_count + page_size - 1) / page_size);
  return result;
}

// 判断字符串是否为IPv4地址
static int is_ipv4_str(const char *s) {
  if (!s || !*s) return 0;
  int a,b,c,d;
  if (sscanf(s, "%d.%d.%d.%d", &a, &b, &c, &d) == 4) {
    return (unsigned)a <= 255 && (unsigned)b <= 255 && (unsigned)c <= 255 && (unsigned)d <= 255;
  }
  return 0;
}

// 按CRSC字段导出为CSV：PRI,TIMESTAMP,HOSTNAME,AAA,BBB,C,D,EEE,YYYY
static char *export_crsc_csv_from_file(const char *file_path) {
  if (!file_path || !*file_path)
    return NULL;
  FILE *fp = fopen_with_fallback(file_path);
  if (!fp)
    return NULL;
  // 估算缓冲区大小：文件大小的2倍 + 1KB
  if (fseek(fp, 0, SEEK_END) != 0) {
    fclose(fp);
    return NULL;
  }
  long fsize = ftell(fp);
  if (fsize < 0) {
    fclose(fp);
    return NULL;
  }
  if (fseek(fp, 0, SEEK_SET) != 0) {
    fclose(fp);
    return NULL;
  }
  size_t cap = (size_t)fsize * 2 + 1024;
  char *csv = (char *)malloc(cap);
  if (!csv) {
    fclose(fp);
    return NULL;
  }
  size_t len = 0;
  // 写入表头
  const char *header = "<PRI>,时间,主机名,日志类型,事件类型,严重程度,设备MAC地址,日志所属模块类型,日志内容\n";
  size_t hlen = strlen(header);
  memcpy(csv + len, header, hlen);
  len += hlen;

  char line[1024];
  while (fgets(line, sizeof(line), fp)) {
    ParsedLog p;
    extract_crsc_log_fields(line, &p);
    // D 字段：仅在该段不是IPv4时视为MAC
    char d_field[64];
    d_field[0] = '\0';
    if (p.ip[0] && !is_ipv4_str(p.ip)) {
      strncpy(d_field, p.ip, sizeof(d_field) - 1);
      d_field[sizeof(d_field) - 1] = '\0';
    }
    // 构造一行CSV
    char row[1024];
    int n = snprintf(row, sizeof(row),
                     "%s,%s,%s,%s,%s,%s,%s,%s,\"%s\"\n",
                     p.pri[0] ? p.pri : "",
                     p.timestamp[0] ? p.timestamp : "",
                     p.hostname[0] ? p.hostname : "",
                     p.device_type[0] ? p.device_type : "",
                     p.module[0] ? p.module : "",
                     p.severity[0] ? p.severity : "",
                     d_field,
                     p.log_type[0] ? p.log_type : "",
                     p.content[0] ? p.content : "");
    if (n < 0) {
      // 跳过异常行
      continue;
    }
    // 追加到CSV缓冲区，如容量不足则扩大
    if (len + (size_t)n + 1 > cap) {
      cap *= 2;
      char *newcsv = (char *)realloc(csv, cap);
      if (!newcsv) {
        free(csv);
        fclose(fp);
        return NULL;
      }
      csv = newcsv;
    }
    memcpy(csv + len, row, (size_t)n);
    len += (size_t)n;
  }
  fclose(fp);
  csv[len] = '\0';
  return csv;
}

// 按CRSC字段导出为JSON数组：字段为 PRI,TIMESTAMP,HOSTNAME,AAA,BBB,C,D,EEE,YYYY
static cJSON *export_crsc_json_from_file(const char *file_path) {
  if (!file_path || !*file_path)
    return NULL;
  FILE *fp = fopen_with_fallback(file_path);
  if (!fp)
    return NULL;
  cJSON *array = cJSON_CreateArray();
  if (!array) {
    fclose(fp);
    return NULL;
  }
  char line[1024];
  while (fgets(line, sizeof(line), fp)) {
    ParsedLog p;
    extract_crsc_log_fields(line, &p);
    // D 字段：仅在该段不是IPv4时视为MAC
    char d_field[64];
    d_field[0] = '\0';
    if (p.ip[0] && !is_ipv4_str(p.ip)) {
      strncpy(d_field, p.ip, sizeof(d_field) - 1);
      d_field[sizeof(d_field) - 1] = '\0';
    }
    cJSON *obj = cJSON_CreateObject();
    if (!obj)
      continue;
    cJSON_AddStringToObject(obj, "<PRI>", p.pri[0] ? p.pri : "");
    cJSON_AddStringToObject(obj, "时间", p.timestamp[0] ? p.timestamp : "");
    cJSON_AddStringToObject(obj, "主机名", p.hostname[0] ? p.hostname : "");
    cJSON_AddStringToObject(obj, "日志类型", p.log_type[0] ? p.log_type : "");
    cJSON_AddStringToObject(obj, "事件类型", p.module[0] ? p.module : "");
    cJSON_AddStringToObject(obj, "严重程度", p.severity[0] ? p.severity : "");
    cJSON_AddStringToObject(obj, "设备MAC地址", d_field);
    cJSON_AddStringToObject(obj, "日志所属模块类型", p.module[0] ? p.module : "");
    cJSON_AddStringToObject(obj, "日志内容", p.content[0] ? p.content : "");
    cJSON_AddItemToArray(array, obj);
  }
  fclose(fp);
  return array;
}

static void handle_request(cJSON *req) {
  cJSON *cmd = cJSON_GetObjectItem(req, "command");
  const char *scmd = cJSON_GetStringValue(cmd);
  cJSON *resp = cJSON_CreateObject();
  if (!scmd) {
    cJSON_AddStringToObject(resp, "command", "error_response");
    cJSON_AddBoolToObject(resp, "success", 0);
    cJSON_AddStringToObject(resp, "message", "缺少command参数");
  } else if (strcmp(scmd, "query_logs") == 0) {
    cJSON *file = cJSON_GetObjectItem(req, "file");
    const char *file_path = cJSON_GetStringValue(file);
    // 设备/平台类型筛选（前端切换 IFW / ISM）
    const char *device_type =
        cJSON_GetStringValue(cJSON_GetObjectItem(req, "deviceType"));
    char safe_file[256];
    safe_file[0] = '\0';
    if (file_path && validate_path(file_path)) {
      strncpy(safe_file, file_path, sizeof(safe_file) - 1);
    } else {
      // 默认文件：当前端未传入 file 或路径不合法时，回退到系统日志
      // `/var/log/crsc/cpu_alarm.txt`
      strncpy(safe_file, DEFAULT_LOG_PATH, sizeof(safe_file) - 1);
    }
    int page = (int)cJSON_GetNumberValue(cJSON_GetObjectItem(req, "page"));
    if (page <= 0)
      page = 1;
    int pageSize =
        (int)cJSON_GetNumberValue(cJSON_GetObjectItem(req, "pageSize"));
    if (pageSize <= 0)
      pageSize = 15;
    cJSON *result = query_logs_from_file(
        safe_file, cJSON_GetStringValue(cJSON_GetObjectItem(req, "startTime")),
        cJSON_GetStringValue(cJSON_GetObjectItem(req, "endTime")),
        cJSON_GetStringValue(cJSON_GetObjectItem(req, "logType")),
        cJSON_GetStringValue(cJSON_GetObjectItem(req, "username")),
        cJSON_GetStringValue(cJSON_GetObjectItem(req, "ip")),
        cJSON_GetStringValue(cJSON_GetObjectItem(req, "content")),
        device_type,
        page,
        pageSize);
    if (result) {
      cJSON_AddStringToObject(resp, "command", "query_logs_response");
      cJSON_AddBoolToObject(resp, "success", 1);
      cJSON_AddItemToObject(resp, "data", result);
    } else {
      cJSON_AddStringToObject(resp, "command", "query_logs_response");
      cJSON_AddBoolToObject(resp, "success", 0);
      cJSON_AddStringToObject(resp, "message", "查询失败");
    }
  } else if (strcmp(scmd, "export_logs") == 0) {
    // 支持CSV/JSON两种导出格式
    const char *format = cJSON_GetStringValue(cJSON_GetObjectItem(req, "format"));
    const char *req_file = cJSON_GetStringValue(cJSON_GetObjectItem(req, "file"));
    char safe_file[256];
    safe_file[0] = '\0';
    if (req_file && validate_path(req_file)) {
      strncpy(safe_file, req_file, sizeof(safe_file) - 1);
    } else {
      strncpy(safe_file, DEFAULT_LOG_PATH, sizeof(safe_file) - 1);
    }
    if (format && strcmp(format, "json") == 0) {
      cJSON *arr = export_crsc_json_from_file(safe_file);
      if (arr) {
        cJSON_AddStringToObject(resp, "command", "export_logs_response");
        cJSON_AddBoolToObject(resp, "success", 1);
        cJSON_AddItemToObject(resp, "data", arr);
        cJSON_AddStringToObject(resp, "format", "json");
      } else {
        cJSON_AddStringToObject(resp, "command", "export_logs_response");
        cJSON_AddBoolToObject(resp, "success", 0);
        cJSON_AddStringToObject(resp, "message", "导出失败");
      }
    } else { // 默认CSV
      char *csv = export_crsc_csv_from_file(safe_file);
      if (csv) {
        cJSON_AddStringToObject(resp, "command", "export_logs_response");
        cJSON_AddBoolToObject(resp, "success", 1);
        cJSON_AddStringToObject(resp, "data", csv);
        cJSON_AddStringToObject(resp, "format", "csv");
        free(csv);
      } else {
        cJSON_AddStringToObject(resp, "command", "export_logs_response");
        cJSON_AddBoolToObject(resp, "success", 0);
        cJSON_AddStringToObject(resp, "message", "导出失败");
      }
    }
  } else {
    cJSON_AddStringToObject(resp, "command", "error_response");
    cJSON_AddBoolToObject(resp, "success", 0);
    cJSON_AddStringToObject(resp, "message", "未知命令");
  }
  char *s = cJSON_Print(resp);
  printf("%s", s);
  free(s);
  cJSON_Delete(resp);
}

// Legacy GET ?file= fallback used by JS loadDeviceLogs
static void handle_get_file(void) {
  char file_param[256];
  const char *query = getenv("QUERY_STRING");
  get_query_param(query, "file", file_param, sizeof(file_param));
  if (!validate_path(file_param)) {
    // GET 未传 file 或路径非法时，回退至默认系统文件
    // `/var/log/crsc/cpu_alarm.txt` 该方式兼容旧前端的设备日志加载按钮
    strncpy(file_param, DEFAULT_LOG_PATH, sizeof(file_param) - 1);
    file_param[sizeof(file_param) - 1] = '\0';
  }
  // GET 方式不支持 device_type 过滤，传入 NULL；兼容旧前端
  cJSON *data = query_logs_from_file(file_param, NULL, NULL, NULL, NULL, NULL,
                                     NULL, NULL, 1, 10000);
  cJSON *root = cJSON_CreateObject();
  cJSON_AddBoolToObject(root, "success", data ? 1 : 0);
  if (data)
    cJSON_AddItemToObject(root, "data", data);
  else
    cJSON_AddStringToObject(root, "message", "打开日志文件失败");
  char *json = cJSON_PrintUnformatted(root);
  if (json) {
    printf("%s", json);
    free(json);
  }
  cJSON_Delete(root);
}

int main(void) {
  send_http_header("application/json; charset=utf-8");
  char *post = read_post_data();
  if (post && *post) {
    cJSON *req = cJSON_Parse(post);
    if (req) {
      handle_request(req);
      cJSON_Delete(req);
    } else {
      printf("{\"success\":false,\"message\":\"JSON解析失败\"}");
    }
    free(post);
  } else {
    handle_get_file();
  }
  return 0;
}
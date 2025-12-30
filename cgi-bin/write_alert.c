#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "write_alert.h"

// 告警数据文件路径
#define ALERT_DATA_FILE "/var/local/alert_data.txt"
#define MAX_ALERT_ENTRIES 1000       // 最大告警条目数
#define MAX_LINE_LENGTH 1024         // 单行最大长度
#define MAX_RISK_LEVEL_TEXT 50       // 风险等级文本最大长度
#define MAX_ALERT_ID 32              // 告警ID最大长度

int get_china_time_string(char *time_str, size_t buffer_size, const char *format)
{
    if (!time_str || buffer_size == 0)
    {
        return 0;
    }

    time_t now = time(NULL);

    // 设置环境变量TZ为Asia/Shanghai
    putenv("TZ=Asia/Shanghai");
    tzset(); // 重新加载时区信息

    // 获取中国时区的时间
    struct tm *tm_info = localtime(&now);
    if (!tm_info)
    {
        // 重置时区为系统默认
        putenv("TZ=");
        tzset();
        return 0;
    }

    // 使用指定格式或默认格式
    const char *time_format = format ? format : "%Y-%m-%d %H:%M:%S";
    size_t result = strftime(time_str, buffer_size, time_format, tm_info);

    // 重置时区为系统默认
    putenv("TZ=");
    tzset();

    return result > 0 ? 1 : 0;
}

int add_alert(const char *alert_content, const char *risk_level, 
              const char *risk_type, const char *occur_time)
{
    // 1. 验证必需参数（NULL或空字符串检查）
    if (!alert_content || strlen(alert_content) == 0) {
        fprintf(stderr, "添加告警失败：告警内容不能为空\n");
        return 0;
    }
    if (!risk_level || strlen(risk_level) == 0) {
        fprintf(stderr, "添加告警失败：风险等级不能为空\n");
        return 0;
    }
    if (!risk_type || strlen(risk_type) == 0) {
        fprintf(stderr, "添加告警失败：风险类型不能为空\n");
        return 0;
    }

    // 2. 获取当前中国时间（处理时间获取失败的情况）
    char current_time[32];
    if (!get_china_time_string(current_time, sizeof(current_time), "%Y-%m-%d %H:%M:%S")) {
        fprintf(stderr, "添加告警失败：获取时间失败\n");
        return 0;
    }
    const char *event_time = (occur_time && strlen(occur_time) > 0) ? occur_time : current_time;

    // 3. 读取现有告警（使用动态内存避免栈溢出）
    char (*existing_alerts)[MAX_LINE_LENGTH] = malloc(MAX_ALERT_ENTRIES * sizeof(*existing_alerts));
    if (!existing_alerts) {
        fprintf(stderr, "添加告警失败：内存分配失败（existing_alerts）\n");
        return 0;
    }
    int total_alerts = 0;
    int found_existing = 0;
    int existing_index = -1;
    FILE *read_file = fopen(ALERT_DATA_FILE, "r");

    if (read_file != NULL) {
        char line[MAX_LINE_LENGTH];
        while (fgets(line, sizeof(line), read_file) && total_alerts < MAX_ALERT_ENTRIES) {
            // 忽略空行（仅含换行符的行）
            size_t line_len = strlen(line);
            if (line_len <= 1) continue;

            // 保存非空行（去除末尾换行符，避免后续解析问题）
            if (line[line_len - 1] == '\n') {
                line[line_len - 1] = '\0';
            }
            strncpy(existing_alerts[total_alerts], line, MAX_LINE_LENGTH - 1);
            existing_alerts[total_alerts][MAX_LINE_LENGTH - 1] = '\0';

            // 解析告警内容（使用strtok_r确保线程安全）
            char *line_copy = strdup(line);
            if (!line_copy) {
                fprintf(stderr, "添加告警失败：内存分配失败（line_copy）\n");
                free(existing_alerts);
                fclose(read_file);
                return 0;
            }

            char *saveptr;
            char *token = strtok_r(line_copy, "|", &saveptr);  // 第一个字段：ID
            if (token) token = strtok_r(NULL, "|", &saveptr);  // 第二个字段：内容

            if (token && strcmp(token, alert_content) == 0) {
                found_existing = 1;
                existing_index = total_alerts;
            }
            free(line_copy);  // 及时释放临时内存
            total_alerts++;
        }
        fclose(read_file);
    }

    // 4. 转换风险等级文本（避免缓冲区溢出）
    char risk_level_text[MAX_RISK_LEVEL_TEXT];
    if (strcmp(risk_level, "critical") == 0) {
        strncpy(risk_level_text, "严重警告", MAX_RISK_LEVEL_TEXT - 1);
    } else if (strcmp(risk_level, "medium") == 0) {
        strncpy(risk_level_text, "中等警告", MAX_RISK_LEVEL_TEXT - 1);
    } else if (strcmp(risk_level, "low") == 0) {
        strncpy(risk_level_text, "一般警告", MAX_RISK_LEVEL_TEXT - 1);
    } else {
        // 外部输入的风险等级，限制长度
        strncpy(risk_level_text, risk_level, MAX_RISK_LEVEL_TEXT - 1);
    }
    risk_level_text[MAX_RISK_LEVEL_TEXT - 1] = '\0';  // 确保字符串终止

    // 5. 处理现有告警（更新）或新告警（添加）
    int ret = 0;
    if (found_existing) {
        // 5.1 更新现有告警
        char *line = existing_alerts[existing_index];
        char *tokens[8];  // 固定8个字段：ID|内容|等级|类型|次数|首次时间|最后时间|状态
        int token_count = 0;
        char *line_copy = strdup(line);
        if (!line_copy) {
            fprintf(stderr, "添加告警失败：内存分配失败（update line_copy）\n");
            free(existing_alerts);
            return 0;
        }

        // 解析现有字段（使用strtok_r）
        char *saveptr;
        char *token = strtok_r(line_copy, "|", &saveptr);
        while (token && token_count < 8) {
            tokens[token_count] = strdup(token);
            if (!tokens[token_count]) {  // 检查strdup结果
                fprintf(stderr, "添加告警失败：内存分配失败（tokens）\n");
                for (int i = 0; i < token_count; i++) free(tokens[i]);
                free(line_copy);
                free(existing_alerts);
                return 0;
            }
            token = strtok_r(NULL, "|", &saveptr);
            token_count++;
        }
        free(line_copy);

        // 校验字段完整性
        if (token_count < 8) {
            fprintf(stderr, "添加告警失败：现有告警格式错误（字段不足）\n");
            for (int i = 0; i < token_count; i++) free(tokens[i]);
            free(existing_alerts);
            return 0;
        }

        // 更新次数（原次数在第5个字段，索引4）
        int current_count = atoi(tokens[4]) + 1;

        // 写入临时文件（避免直接覆盖原文件导致数据丢失）
        char temp_file[] = "/var/local/alerts_temp.dat";
        FILE *write_file = fopen(temp_file, "w");
        if (!write_file) {
            fprintf(stderr, "添加告警失败：无法创建临时文件\n");
            for (int i = 0; i < token_count; i++) free(tokens[i]);
            free(existing_alerts);
            return 0;
        }

        // 写入所有告警（更新目标条目）
        for (int i = 0; i < total_alerts; i++) {
            if (i == existing_index) {
                // 格式：ID|内容|等级|类型|次数|首次时间|最后时间|状态
                // 当有新告警发生时，将状态重置为"未处理"
                fprintf(write_file, "%s|%s|%s|%s|%d|%s|%s|%s\n",
                        tokens[0], tokens[1], tokens[2], tokens[3],
                        current_count, tokens[5], event_time, "未处理");
            } else {
                fputs(existing_alerts[i], write_file);
                fputc('\n', write_file);  // 恢复换行符
            }
        }
        fclose(write_file);

        // 替换原文件（原子操作，确保数据安全）
        if (rename(temp_file, ALERT_DATA_FILE) != 0) {
            fprintf(stderr, "添加告警失败：无法替换原文件\n");
            remove(temp_file);  // 清理临时文件
            for (int i = 0; i < token_count; i++) free(tokens[i]);
            free(existing_alerts);
            return 0;
        }

        fprintf(stderr, "成功更新告警 - ID:%s, 新次数:%d\n", tokens[0], current_count);
        // 释放字段内存
        for (int i = 0; i < token_count; i++) free(tokens[i]);
        ret = 1;

    } else {
        // 5.2 检查是否需要清理已处理告警
        if (total_alerts >= MAX_ALERT_ENTRIES) {
            // 查找最旧的已处理告警
            int oldest_handled_index = -1;
            char oldest_time[32] = "9999-99-99 99:99:99"; // 初始化为一个很大的时间
            
            for (int i = 0; i < total_alerts; i++) {
                char *line_copy = strdup(existing_alerts[i]);
                if (!line_copy) continue;
                
                char *saveptr;
                char *token = strtok_r(line_copy, "|", &saveptr); // ID
                token = strtok_r(NULL, "|", &saveptr); // 内容
                token = strtok_r(NULL, "|", &saveptr); // 等级
                token = strtok_r(NULL, "|", &saveptr); // 类型
                token = strtok_r(NULL, "|", &saveptr); // 次数
                token = strtok_r(NULL, "|", &saveptr); // 首次时间
                char *last_time = strtok_r(NULL, "|", &saveptr); // 最后时间
                char *status = strtok_r(NULL, "|", &saveptr); // 状态
                
                // 检查是否为已处理状态且时间最旧
                if (status && strcmp(status, "已处理") == 0 && last_time && 
                    strcmp(last_time, oldest_time) < 0) {
                    strcpy(oldest_time, last_time);
                    oldest_handled_index = i;
                }
                
                free(line_copy);
            }
            
            // 如果找到已处理告警，删除最旧的一个
            if (oldest_handled_index != -1) {
                fprintf(stderr, "达到最大告警数量，删除最旧已处理告警: %s\n", oldest_time);
                
                // 创建新数组，跳过要删除的告警
                char (*new_alerts)[MAX_LINE_LENGTH] = malloc((total_alerts - 1) * sizeof(*new_alerts));
                if (new_alerts) {
                    int new_index = 0;
                    for (int i = 0; i < total_alerts; i++) {
                        if (i != oldest_handled_index) {
                            strncpy(new_alerts[new_index], existing_alerts[i], MAX_LINE_LENGTH - 1);
                            new_alerts[new_index][MAX_LINE_LENGTH - 1] = '\0';
                            new_index++;
                        }
                    }
                    
                    // 释放原数组，使用新数组
                    free(existing_alerts);
                    existing_alerts = new_alerts;
                    total_alerts--;
                }
            } else {
                // 如果没有已处理告警，删除最旧的告警（无论状态）
                fprintf(stderr, "达到最大告警数量且无已处理告警，删除最旧告警\n");
                
                // 查找最旧的告警（基于最后时间）
                int oldest_index = 0;
                char oldest_time_all[32] = "9999-99-99 99:99:99";
                
                for (int i = 0; i < total_alerts; i++) {
                    char *line_copy = strdup(existing_alerts[i]);
                    if (!line_copy) continue;
                    
                    char *saveptr;
                    strtok_r(line_copy, "|", &saveptr); // ID
                    strtok_r(NULL, "|", &saveptr); // 内容
                    strtok_r(NULL, "|", &saveptr); // 等级
                    strtok_r(NULL, "|", &saveptr); // 类型
                    strtok_r(NULL, "|", &saveptr); // 次数
                    strtok_r(NULL, "|", &saveptr); // 首次时间
                    char *last_time = strtok_r(NULL, "|", &saveptr); // 最后时间
                    
                    if (last_time && strcmp(last_time, oldest_time_all) < 0) {
                        strcpy(oldest_time_all, last_time);
                        oldest_index = i;
                    }
                    
                    free(line_copy);
                }
                
                // 删除最旧的告警
                char (*new_alerts)[MAX_LINE_LENGTH] = malloc((total_alerts - 1) * sizeof(*new_alerts));
                if (new_alerts) {
                    int new_index = 0;
                    for (int i = 0; i < total_alerts; i++) {
                        if (i != oldest_index) {
                            strncpy(new_alerts[new_index], existing_alerts[i], MAX_LINE_LENGTH - 1);
                            new_alerts[new_index][MAX_LINE_LENGTH - 1] = '\0';
                            new_index++;
                        }
                    }
                    
                    free(existing_alerts);
                    existing_alerts = new_alerts;
                    total_alerts--;
                }
            }
        }
        
        // 5.3 添加新告警（生成唯一ID）
        int max_id = 0;
        // 从现有ID中提取最大编号（格式：alert-XXX）
        for (int i = 0; i < total_alerts; i++) {
            char *prefix = "alert-";
            if (strstr(existing_alerts[i], prefix) == existing_alerts[i]) {
                int id = atoi(existing_alerts[i] + strlen(prefix));
                if (id > max_id) max_id = id;
            }
        }
        // 生成新ID（避免重复）
        char alert_id[MAX_ALERT_ID];
        snprintf(alert_id, sizeof(alert_id), "alert-%03d", max_id + 1);

        // 写入临时文件（包含所有现有告警和新告警）
        char temp_file[] = "/var/local/alerts_temp.dat";
        FILE *write_file = fopen(temp_file, "w");
        if (!write_file) {
            fprintf(stderr, "添加告警失败：无法创建临时文件\n");
            free(existing_alerts);
            return 0;
        }

        // 写入所有现有告警
        for (int i = 0; i < total_alerts; i++) {
            fprintf(write_file, "%s\n", existing_alerts[i]);
        }

        // 写入新告警
        fprintf(write_file, "%s|%s|%s|%s|%d|%s|%s|%s\n",
                alert_id, alert_content, risk_level, risk_type,
                1, event_time, event_time, "未处理");
        fclose(write_file);

        // 替换原文件（原子操作，确保数据安全）
        if (rename(temp_file, ALERT_DATA_FILE) != 0) {
            fprintf(stderr, "添加告警失败：无法替换原文件\n");
            remove(temp_file);  // 清理临时文件
            free(existing_alerts);
            return 0;
        }

        fprintf(stderr, "成功添加新告警 - ID:%s\n", alert_id);
        ret = 1;
    }

    // 释放动态内存
    free(existing_alerts);
    return ret;
}

// 测试函数：生成1010条告警来测试自动删除功能
#ifdef TEST_ALERT_DELETION
int main() {
    printf("开始测试告警自动删除功能...\n");
    
    // 首先清空告警文件
    FILE *file = fopen(ALERT_DATA_FILE, "w");
    if (file) fclose(file);
    
    // 生成1000条告警（达到上限）
    for (int i = 1; i <= 1000; i++) {
        char content[100];
        snprintf(content, sizeof(content), "测试告警内容-%d", i);
        
        // 前500条设为已处理，后500条设为未处理
        const char *status = (i <= 500) ? "已处理" : "未处理";
        
        int result = add_alert(content, "高", "安全", status);
        if (!result) {
            printf("添加第%d条告警失败\n", i);
            return 1;
        }
        
        if (i % 100 == 0) {
            printf("已添加%d条告警...\n", i);
        }
    }
    
    printf("已成功添加1000条告警，达到上限\n");
    
    // 再添加10条新告警，应该触发自动删除
    for (int i = 1001; i <= 1010; i++) {
        char content[100];
        snprintf(content, sizeof(content), "新告警内容-%d", i);
        
        int result = add_alert(content, "中", "网络", "未处理");
        if (!result) {
            printf("添加第%d条新告警失败\n", i);
            return 1;
        }
        
        printf("成功添加第%d条新告警（应触发自动删除）\n", i);
    }
    
    printf("测试完成！系统应自动删除了10条最旧的已处理告警\n");
    
    // 验证最终告警数量
    FILE *final_file = fopen(ALERT_DATA_FILE, "r");
    if (final_file) {
        int count = 0;
        char line[1024];
        while (fgets(line, sizeof(line), final_file)) {
            count++;
        }
        fclose(final_file);
        
        printf("最终告警数量：%d（应为1000条）\n", count);
        
        if (count == 1000) {
            printf("✅ 测试通过：自动删除功能正常工作\n");
        } else {
            printf("❌ 测试失败：告警数量异常\n");
            return 1;
        }
    }
    
    return 0;
}
#endif
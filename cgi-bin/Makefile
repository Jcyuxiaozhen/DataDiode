# 定义编译器和编译选项
CC = gcc
CFLAGS = -Wall -Wextra

# 定义所有 CGI 目标文件
CGI_TARGETS = login.cgi user_management.cgi audit.cgi alert.cgi   

# 定义所有使用 write_alert.c 的程序
WRITE_ALERT_TARGETS = alert.cgi resource_monitor cpu_monitor network_monitor test_alert

# 定义所有使用 write_log.c 的程序
WRITE_LOG_TARGETS = write_log.cgi F_writelog.cgi resource_monitor cpu_monitor network_monitor

# 默认目标：编译所有 CGI 程序
all: $(CGI_TARGETS)
	@echo "所有 CGI 程序已编译（仅更新必要的文件）"

# 编译所有使用 write_alert.c 的程序
alert_all: $(WRITE_ALERT_TARGETS)
	@echo "所有使用 write_alert.c 的程序已编译"

# 编译所有使用 write_log.c 的程序
log_all: $(WRITE_LOG_TARGETS)
	@echo "所有使用 write_log.c 的程序已编译"

# 通用规则：每个 .cgi 文件依赖同名的 .c 文件
%.cgi: %.c cJSON.c
	$(CC) $(CFLAGS) cJSON.c $< -o $@
	@echo "已编译: $@"

# alert.cgi 需要额外的依赖
alert.cgi: alert.c cJSON.c write_alert.c write_alert.h
	$(CC) $(CFLAGS) cJSON.c write_alert.c alert.c -o $@
	@echo "已编译: alert.cgi (包含 write_alert.c)"

# write_log.cgi 需要额外的依赖
write_log.cgi: write_log.c cJSON.c write_log.h
	$(CC) $(CFLAGS) cJSON.c write_log.c -o $@
	@echo "已编译: write_log.cgi"

# F_writelog.cgi 需要额外的依赖
F_writelog.cgi: F_writelog.c cJSON.c write_log.c write_log.h
	$(CC) $(CFLAGS) cJSON.c write_log.c F_writelog.c -o $@
	@echo "已编译: F_writelog.cgi (包含 write_log.c)"

# 资源监控程序
resource_monitor: resource_monitor.c cJSON.c write_alert.c write_alert.h write_log.c write_log.h
	$(CC) $(CFLAGS) cJSON.c write_alert.c write_log.c resource_monitor.c -o $@
	@echo "已编译: resource_monitor (包含 write_alert.c 和 write_log.c)"

# CPU 监控程序
cpu_monitor: cpu_monitor.c cJSON.c write_alert.c write_alert.h write_log.c write_log.h
	$(CC) $(CFLAGS) cJSON.c write_alert.c write_log.c cpu_monitor.c -o $@
	@echo "已编译: cpu_monitor (包含 write_alert.c 和 write_log.c)"

# 网络监控程序
network_monitor: network_monitor.c cJSON.c write_alert.c write_alert.h write_log.c write_log.h
	$(CC) $(CFLAGS) cJSON.c write_alert.c write_log.c network_monitor.c -o $@
	@echo "已编译: network_monitor (包含 write_alert.c 和 write_log.c)"

# 测试告警删除功能
test_alert: write_alert.c cJSON.c write_alert.h
	$(CC) $(CFLAGS) -D TEST_ALERT_DELETION cJSON.c write_alert.c -o $@
	@echo "已编译: test_alert (测试程序)"

# 清理编译文件
clean:
	rm -f $(CGI_TARGETS) $(WRITE_ALERT_TARGETS) $(WRITE_LOG_TARGETS)
	@echo "已清理所有编译文件"

.PHONY: all alert_all log_all clean
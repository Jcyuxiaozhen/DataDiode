#!/bin/bash

# 使用 rc.local 设置 packet_forwarder 和 network_monitor 开机自启动

echo "配置 packet_forwarder 和 network_monitor 通过 rc.local 开机自启动..."

# 检查是否以root权限运行
if [ "$EUID" -ne 0 ]; then
    echo "错误: 请以root权限运行此脚本"
    echo "使用: sudo $0"
    exit 1
fi

# 备份原始 rc.local
if [ -f /etc/rc.local ]; then
    cp /etc/rc.local /etc/rc.local.backup.$(date +%Y%m%d_%H%M%S)
    echo "已备份原始 rc.local 文件"
fi

# 创建或修改 rc.local
cat > /etc/rc.local << 'EOF'
#!/bin/bash
# 
# This script will be executed *after* all the other init scripts.
# You can put your own initialization stuff in here if you don't
# want to do the full Sys V style init stuff.

# 启动 packet_forwarder 服务
cd /var/www/goahead/cgi-bin
nohup ./packet_forwarder > /var/log/packet_forwarder.log 2>&1 &

# 启动 network_monitor 服务
nohup ./network_monitor > /var/log/network_monitor.log 2>&1 &

nohup ./cpu_monitor > /var/log/cpu_monitor.log 2>&1 &
# 记录启动日志
echo "$(date): packet_forwarder started" >> /var/log/packet_forwarder_startup.log
echo "$(date): network_monitor started" >> /var/log/network_monitor_startup.log
echo "$(date): cpu_monitor started" >> /var/log/cpu_monitor_startup.log

exit 0
EOF

# 设置执行权限
chmod +x /etc/rc.local

# 确保 rc.local 服务启用（systemd 系统）
if command -v systemctl >/dev/null 2>&1; then
    systemctl enable rc-local
    echo "已启用 rc-local 服务"
fi

echo "配置完成！"
echo ""
echo "packet_forwarder 和 network_monitor 将在下次重启后自动启动"
echo ""
echo "日志文件:"
echo "  packet_forwarder: /var/log/packet_forwarder.log"
echo "  network_monitor: /var/log/network_monitor.log"
echo "  cpu_monitor: /var/log/cpu_monitor.log"
echo ""
echo "启动日志:"
echo "  packet_forwarder: /var/log/packet_forwarder_startup.log"
echo "  network_monitor: /var/log/network_monitor_startup.log"
echo "  cpu_monitor: /var/log/cpu_monitor_startup.log"
echo ""
echo "如需立即测试，可以运行: /etc/rc.local"
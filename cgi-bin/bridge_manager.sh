#!/bin/bash

# 配置参数
BRIDGE_PAIRS=("enp1s0f0 enp1s0f1" "enp1s0f2 enp1s0f3" "fm1-mac1 fm1-mac2" "fm1-mac5 fm1-mac6")
BRIDGE_NAMES=("br0" "br1" "br2" "br3")
BACKUP_DIR="/var/run/bridge_manager"

# 颜色定义
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

show_usage() {
    echo -e "Usage:"
    echo -e "  $0 [bridge_name] [start|stop]"
    echo -e "  $0 [start|stop]                    # 操作所有桥接"
    echo -e "Example:"
    echo -e "  $0 start                          # 启用所有网卡互通模式"
    echo -e "  $0 stop                           # 禁用所有网卡互通模式"
    echo -e "  $0 br0 start                      # 启用br0网卡互通"
    echo -e "  $0 br0 stop                       # 禁用br0网卡互通"
    echo -e "  $0 br1 start                      # 启用br1网卡互通"
    echo -e "  $0 br1 stop                       # 禁用br1网卡互通"
    echo -e "Available bridges: ${BRIDGE_NAMES[*]}"
}

check_root() {
    [ "$EUID" -ne 0 ] && { echo -e "${RED}Error: This script must be run as root${NC}"; exit 1; }
}

check_tools() {
    ! command -v brctl &>/dev/null && { 
        echo -e "${RED}Error: bridge-utils package is required.\nInstall with: apt-get install bridge-utils${NC}"
        exit 1
    }
}

backup_interface_config() {
    local iface=$1
    mkdir -p "$BACKUP_DIR"
    
    # 备份IP地址
    ip -o addr show dev "$iface" | awk '{print $2,$3,$4}' > "$BACKUP_DIR/${iface}_ip.bak"
    
    # 备份路由
    ip route show dev "$iface" > "$BACKUP_DIR/${iface}_route.bak"
    
    # 备份接口状态
    ip -o link show dev "$iface" | awk '{print $16}' > "$BACKUP_DIR/${iface}_state.bak"
}

restore_interface_config() {
    local iface=$1
    
    # 恢复IP配置
    if [ -f "$BACKUP_DIR/${iface}_ip.bak" ]; then
        while read -r dev type addr; do
            ip addr add $addr dev $dev 2>/dev/null
        done < "$BACKUP_DIR/${iface}_ip.bak"
    fi

    # 恢复路由
    if [ -f "$BACKUP_DIR/${iface}_route.bak" ]; then
        while read -r route; do
            ip route add $route 2>/dev/null
        done < "$BACKUP_DIR/${iface}_route.bak"
    fi

    # 恢复接口状态
    local state=$(cat "$BACKUP_DIR/${iface}_state.bak" 2>/dev/null)
    [ "$state" == "UP" ] && ip link set dev "$iface" up

    # 清理备份文件
    rm -f "$BACKUP_DIR/${iface}"*.bak
}

create_bridge() {
    local bridge=$1
    local if1=$2
    local if2=$3

    # 检查物理接口
    for iface in $if1 $if2; do
        if ! ip link show $iface &>/dev/null; then
            echo -e "${RED}Error: Interface $iface does not exist${NC}"
            return 1
        fi
    done

    # 创建网桥前备份配置
    for iface in $if1 $if2; do
        backup_interface_config "$iface"
        ip addr flush dev "$iface" 2>/dev/null
        ip route flush dev "$iface" 2>/dev/null
    done

    # 创建网桥
    if ! brctl addbr "$bridge"; then
        echo -e "${RED}Error: Failed to create bridge $bridge${NC}"
        return 1
    fi

    # 添加接口到网桥
    for iface in $if1 $if2; do
        if ! brctl addif "$bridge" "$iface"; then
            echo -e "${RED}Error: Failed to add $iface to $bridge${NC}"
            return 1
        fi
        ip link set "$iface" up
    done

    ip link set "$bridge" up
    echo -e "${GREEN}Created bridge $bridge with $if1 and $if2${NC}"
    return 0
}

destroy_bridge() {
    local bridge=$1
    local if1=$2
    local if2=$3

    if ip link show "$bridge" &>/dev/null; then
        ip link set "$bridge" down
        
        # 移出网桥成员
        for iface in $if1 $if2; do
            brctl delif "$bridge" "$iface"
            ip link set "$iface" down
            restore_interface_config "$iface"
            ip link set "$iface" up
        done

        brctl delbr "$bridge"
        echo -e "${GREEN}Removed bridge $bridge${NC}"
        return 0
    else
        echo -e "${YELLOW}Bridge $bridge does not exist, skipping${NC}"
        return 1
    fi
}

start_single_bridge() {
    local bridge_name=$1
    echo -e "${YELLOW}=== Starting Bridge $bridge_name ===${NC}"
    
    # 查找对应的网卡对
    for i in "${!BRIDGE_NAMES[@]}"; do
        if [ "${BRIDGE_NAMES[$i]}" = "$bridge_name" ]; then
            pair=(${BRIDGE_PAIRS[$i]})
            create_bridge "$bridge_name" "${pair[0]}" "${pair[1]}" || return 1
            return 0
        fi
    done
    
    echo -e "${RED}Error: Bridge $bridge_name not found in configuration${NC}"
    return 1
}

stop_single_bridge() {
    local bridge_name=$1
    echo -e "${YELLOW}=== Stopping Bridge $bridge_name ===${NC}"
    
    # 查找对应的网卡对
    for i in "${!BRIDGE_NAMES[@]}"; do
        if [ "${BRIDGE_NAMES[$i]}" = "$bridge_name" ]; then
            pair=(${BRIDGE_PAIRS[$i]})
            destroy_bridge "$bridge_name" "${pair[0]}" "${pair[1]}"
            return 0
        fi
    done
    
    echo -e "${RED}Error: Bridge $bridge_name not found in configuration${NC}"
    return 1
}

start_mode() {
    echo -e "${YELLOW}=== Starting All Bridges ===${NC}"
    rm -rf "$BACKUP_DIR"/*
    for i in "${!BRIDGE_NAMES[@]}"; do
        pair=(${BRIDGE_PAIRS[$i]})
        create_bridge "${BRIDGE_NAMES[$i]}" "${pair[0]}" "${pair[1]}" || exit 1
    done
}

stop_mode() {
    echo -e "${YELLOW}=== Stopping All Bridges ===${NC}"
    for i in "${!BRIDGE_NAMES[@]}"; do
        pair=(${BRIDGE_PAIRS[$i]})
        destroy_bridge "${BRIDGE_NAMES[$i]}" "${pair[0]}" "${pair[1]}"
    done
}

# 主程序
case "$#" in
    1)
        # 旧用法：操作所有桥接
        case "$1" in
            start)
                check_root
                check_tools
                start_mode
                ;;
            stop)
                check_root
                check_tools
                stop_mode
                ;;
            *)
                show_usage
                exit 1
                ;;
        esac
        ;;
    2)
        # 新用法：操作单个桥接
        bridge_name=$1
        action=$2
        case "$action" in
            start)
                check_root
                check_tools
                start_single_bridge "$bridge_name"
                ;;
            stop)
                check_root
                check_tools
                stop_single_bridge "$bridge_name"
                ;;
            *)
                show_usage
                exit 1
                ;;
        esac
        ;;
    *)
        show_usage
        exit 1
        ;;
esac

echo -e "${GREEN}Operation completed successfully${NC}"
exit 0
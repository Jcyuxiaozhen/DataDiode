// 审计日志前端交互脚本

// 全局变量
let currentPage = 1;
let pageSize = 15;
let totalPages = 1;
let currentSearchParams = {};

// 初始化页面
document.addEventListener('DOMContentLoaded', function() {
    // 默认平台日志（ISM 在先）
    const platformRadio = document.querySelector('input[name="deviceType"][value="ISM"]');
    if (platformRadio) {
        platformRadio.checked = true;
    }
    const defaultDeviceType = document.querySelector('input[name="deviceType"]:checked')?.value || '';
    const defaultParams = defaultDeviceType ? { deviceType: defaultDeviceType } : {};
    loadAuditLogs(1, defaultParams);
    updateIpColumnVisibility();
    setupEventListeners();
});

// 设置事件监听器
function setupEventListeners() {
    // 搜索按钮
    const searchBtn = document.getElementById('searchBtn');
    if (searchBtn) {
        searchBtn.addEventListener('click', performSearch);
    }
    
    // 重置按钮
    const resetBtn = document.getElementById('resetBtn');
    if (resetBtn) {
        resetBtn.addEventListener('click', resetSearch);
    }
    
    // 导出按钮
    const exportBtn = document.getElementById('exportBtn');
    if (exportBtn) {
        exportBtn.addEventListener('click', showExportModal);
    }
    
    // 刷新按钮
    const refreshBtn = document.getElementById('refreshBtn');
    if (refreshBtn) {
        refreshBtn.addEventListener('click', refreshLogs);
    }

    // 设备日志按钮移除：统一从同一接口加载
    // 日志来源切换（设备 IFW / 平台 ISM）
    const deviceTypeRadios = document.querySelectorAll('input[name="deviceType"]');
    if (deviceTypeRadios && deviceTypeRadios.length) {
        deviceTypeRadios.forEach(r => r.addEventListener('change', () => {
            performSearch();
            updateIpColumnVisibility();
        }));
    }
    
    // 分页按钮
    setupPaginationListeners();
    
    // 导出模态框
    setupExportModal();
}

// 加载设备日志功能移除：统一通过 readlogtest.cgi 的 POST 交互加载

// 加载审计日志
function loadAuditLogs(page = 1, searchParams = {}) {
    currentPage = page;
    currentSearchParams = searchParams;
    
    const requestData = {
        command: 'query_logs',
        page: page,
        pageSize: pageSize,
        ...searchParams
    };
    
    // 简单的时间调试信息
    if (searchParams.startTime || searchParams.endTime) {
        console.log('=== 发送给后端的时间参数 ===');
        if (searchParams.startTime) {
            console.log('startTime:', searchParams.startTime);
        }
        if (searchParams.endTime) {
            console.log('endTime:', searchParams.endTime);
        }
        console.log('完整请求数据:', JSON.stringify(requestData, null, 2));
        console.log('==============================');
    }

    // 显示加载状态
    showLoading(true);
    

    fetch('/cgi-bin/audit.cgi', {
        method: 'POST',
        headers: {
            'Content-Type': 'application/json',
        },
        body: JSON.stringify(requestData)
    })
    .then(response => {
        console.log('响应状态:', response.status, response.statusText);
        
        if (!response.ok) {
            throw new Error(`HTTP错误: ${response.status} ${response.statusText}`);
        }
        
        // 检查响应内容类型
        const contentType = response.headers.get('content-type');
        if (!contentType || !contentType.includes('application/json')) {
            // 如果不是JSON，先获取文本内容查看错误信息
            return response.text().then(text => {
                console.log('非JSON响应内容:', text);
                throw new Error('服务器返回非JSON响应: ' + text.substring(0, 200));
            });
        }
        
        return response.json();
    })
    .then(data => {
        showLoading(false);
        
        // 调试信息：打印后端返回的完整数据
        // console.log('后端返回的完整数据:', JSON.stringify(data, null, 2));
        // console.log('data.success:', data.success);
        // console.log('data.data:', data.data);
        if (data.data) {
            console.log('data.data.logs:', data.data.logs);
            console.log('logs数组长度:', data.data.logs ? data.data.logs.length : 'undefined');
        }
        
        if (data.success) {
            displayLogs(data.data.logs);
            updatePagination(data.data);
            
            // 显示调试信息（如果有）
            if (data.debug && data.debug.length > 0) {
                console.log('调试信息:', data.debug);
            }
        } else {
            showError('加载日志失败: ' + (data.message || '未知错误'));
        }
    })
    .catch(error => {
        showLoading(false);
        showError('网络错误: ' + error.message);
        console.error('Error:', error);
    });

}

// 显示日志数据
function displayLogs(logs) {
    const tbody = document.querySelector('#logTable tbody');
    if (!tbody) return;
    
    tbody.innerHTML = '';
    const allLogs = logs || [];
    let visibleLogs = allLogs;
    if (currentSearchParams && currentSearchParams.logType) {
        const selectedType = normalizeTypeKey(currentSearchParams.logType);
        visibleLogs = allLogs.filter(l => normalizeTypeKey(l.type) === selectedType);
    }

    if (visibleLogs.length === 0) {
        const row = tbody.insertRow();
        const cell = row.insertCell();
        cell.colSpan = 6;
        cell.textContent = '暂无日志数据';
        cell.style.textAlign = 'center';
        cell.style.color = '#999';
        return;
    }
    
    visibleLogs.forEach(log => {
        const row = tbody.insertRow();
        
        // 类型
        const typeCell = row.insertCell();
        typeCell.textContent = getLogTypeDisplay(log.type);
        typeCell.className = 'log-type-' + log.type;
        
        // 结果
        const resultCell = row.insertCell();
        resultCell.textContent = getResultDisplay(log.result);
        resultCell.className = 'log-result-' + log.result;
        
        // 用户名
        const usernameCell = row.insertCell();
        usernameCell.textContent = log.username || '-';
        
        // IP地址
        const ipCell = row.insertCell();
        ipCell.textContent = log.ip || '-';
        
        // 内容
        const contentCell = row.insertCell();
        const processedContent = processLogContent(log.content);
        contentCell.textContent = processedContent || '-';
        contentCell.title = processedContent; // 鼠标悬停显示完整内容
        
        // 时间
        const timeCell = row.insertCell();
        timeCell.textContent = formatDateTime(log.timestamp);
    });
    // 根据设备/平台来源隐藏或显示IP列
    updateIpColumnVisibility();
}

// 根据当前选择的日志来源切换 IP 列是否显示（设备日志不显示IP）
function updateIpColumnVisibility() {
    const selectedType = document.querySelector('input[name="deviceType"]:checked')?.value || '';
    const hideIp = selectedType === 'IFW';
    const table = document.getElementById('logTable');
    if (!table) return;
    // 表头第4列为IP
    const ipHeader = table.querySelector('thead tr th:nth-child(4)');
    if (ipHeader) {
        ipHeader.style.display = hideIp ? 'none' : '';
    }
    // 表体的第4列
    const rows = table.querySelectorAll('tbody tr');
    rows.forEach(row => {
        const ipCell = row.cells[3];
        if (ipCell) {
            ipCell.style.display = hideIp ? 'none' : '';
        }
    });
}

// 获取日志类型显示文本
function getLogTypeDisplay(type) {
    const typeMap = {
        'login': '登录事件',
        'logout': '登出事件',
        'user_management': '用户管理',
        'config_change': '配置变更',
        'system_config': '配置变更',
        'sys_config': '配置变更',
        'configuration': '配置变更',
        'config': '配置变更',
        'system': '系统事件',
        'security': '安全事件',
        'operation': '操作事件',
        'alert_management':'操作事件'
    };
    // 先尝试精确映射；若失败，进行前缀容错（修复 user_mana 截断显示）
    const mapped = typeMap[type];
    if (mapped) return mapped;
    if (!type) return type;
    const t = String(type).toLowerCase();
    if (t.startsWith('user_mana') || t.startsWith('user_manage')) return '用户管理';
    // 配置变更的容错映射（处理后端可能的截断，如 system_co）
    if (
        t.startsWith('system_co') ||
        t.startsWith('system_conf') ||
        t.startsWith('sys_conf') ||
        t.startsWith('config_ch') ||
        t.includes('config')
    ) {
        return '配置变更';
    }
    return type;
}

// 规范化日志类型用于筛选（与显示解耦，保证严格匹配）
function normalizeTypeKey(type) {
    if (!type) return '';
    const t = String(type).toLowerCase();
    // 优先归类到配置变更组，避免将 system_config 误计入 system
    if (
        t === 'system_config' ||
        t === 'sys_config' ||
        t === 'config_change' ||
        t === 'configuration' ||
        t === 'config' ||
        t.startsWith('system_co') ||
        t.startsWith('system_conf') ||
        t.startsWith('sys_conf') ||
        t.startsWith('config_ch') ||
        t.includes('config')
    ) {
        return 'system_config';
    }
    if (t === 'user_management' || t.startsWith('user_mana') || t.startsWith('user_manage')) return 'user_management';
    if (t === 'login') return 'login';
    if (t === 'logout') return 'logout';
    if (t === 'system') return 'system';
    if (t === 'security') return 'security';
    // 将告警管理归入操作事件以保证筛选一致性
    if (t === 'operation' || t === 'alert_management') return 'operation';
    return t;
}

// 获取结果显示文本
function getResultDisplay(result) {
    const resultMap = {
        'success': '成功',
        'failure': '失败',
        'error': '错误',
        'warning': '警告'
    };
    return resultMap[result] || result;
}

// 格式化日期时间
function formatDateTime(timestamp) {
    if (!timestamp) return '-';
    
    try {
        const date = new Date(timestamp);
        return date.toLocaleString('zh-CN', {
            year: 'numeric',
            month: '2-digit',
            day: '2-digit',
            hour: '2-digit',
            minute: '2-digit',
            second: '2-digit'
        });
    } catch (e) {
        return timestamp;
    }
}

// 处理日志内容，过滤掉error-code以及前面部分
function processLogContent(content) {
    if (!content) return content;

    // 先提取 error-code(87):X; 后面的有效内容（如果存在）
    const errorCodePattern = /.*error-code\(87\):[01];(.*)$/;
    const match = content.match(errorCodePattern);
    let text = match && match[1] ? match[1].trim() : content;

    // 过滤掉 result 以及后面的部分（兼容中英文冒号和空格）
    const resultPattern = /\s*result\s*[:：]\s*[^;]*.*$/;
    text = text.replace(resultPattern, '');

    // 过滤掉 msg: 以及前面的部分（兼容中英文冒号和空格）
    const msgPattern = /.*msg\s*[:：]\s*/;
    text = text.replace(msgPattern, '');

    // 清理多余空格
    text = text.replace(/\s{2,}/g, ' ').trim();
    return text;
}

// 执行搜索
function performSearch() {
    const searchParams = {
        startTime: document.getElementById('startTime')?.value || '',
        endTime: document.getElementById('endTime')?.value || '',
        logType: document.getElementById('logType')?.value || '',
        username: document.getElementById('username')?.value || '',
        ip: document.getElementById('ip')?.value || '',
        content: document.getElementById('content')?.value || '',
        // 设备/平台日志来源：IFW（设备）或 ISM（平台）
        deviceType: document.querySelector('input[name="deviceType"]:checked')?.value || ''
    };
    
    // 移除空值
    Object.keys(searchParams).forEach(key => {
        if (!searchParams[key]) {
            delete searchParams[key];
        }
    });
    
    loadAuditLogs(1, searchParams);
}

// 重置搜索
function resetSearch() {
    // 清空所有搜索输入框
    const startTimeEl = document.getElementById('startTime');
    const endTimeEl = document.getElementById('endTime');
    const logTypeEl = document.getElementById('logType');
    const usernameEl = document.getElementById('username');
    const ipEl = document.getElementById('ip');
    const contentEl = document.getElementById('content');

    if (startTimeEl) startTimeEl.value = '';
    if (endTimeEl) endTimeEl.value = '';
    if (logTypeEl) logTypeEl.value = '';
    if (usernameEl) usernameEl.value = '';
    if (ipEl) ipEl.value = '';
    if (contentEl) contentEl.value = '';

    // 与告警查询一致：清空后重新加载日志
    const deviceType = document.querySelector('input[name="deviceType"]:checked')?.value || '';
    const params = deviceType ? { deviceType } : {};
    loadAuditLogs(1, params);
}

// 刷新日志
function refreshLogs() {
    loadAuditLogs(currentPage, currentSearchParams);
}

// 更新分页
function updatePagination(data) {
    const totalRecords = data.total || 0;
    // 根据总记录数和每页大小计算总页数
    totalPages = totalRecords > 0 ? Math.ceil(totalRecords / pageSize) : 0;
    currentPage = data.page || 1;
    
    // 确保当前页不超过总页数
    if (totalPages > 0 && currentPage > totalPages) {
        currentPage = totalPages;
    } else if (totalPages === 0) {
        currentPage = 0;
    }
    
    // 更新分页信息显示
    const paginationInfo = document.getElementById('paginationInfo');
    if (paginationInfo) {
        const pageSizeSelect = document.getElementById('pageSizeSelect');
        const currentPageSize = pageSizeSelect ? pageSizeSelect.value : pageSize;
        paginationInfo.innerHTML = `共 ${totalRecords} 条记录，每页显示 <select class="select-input" style="width: auto; display: inline-block; margin: 0 5px;" id="pageSizeSelect"><option value="5"${currentPageSize == 5 ? ' selected' : ''}>5</option><option value="15"${currentPageSize == 15 ? ' selected' : ''}>15</option><option value="25"${currentPageSize == 25 ? ' selected' : ''}>25</option></select> 条`;
    }
    
    // 更新总页数显示
    const totalPagesSpan = document.getElementById('totalPagesSpan');
    if (totalPagesSpan) {
        totalPagesSpan.textContent = totalPages;
    }
    
    // 更新当前页输入框
    const currentPageInput = document.getElementById('currentPageInput');
    if (currentPageInput) {
        currentPageInput.value = currentPage;
        currentPageInput.max = totalPages;
    }
    
    // 更新分页按钮状态
    const firstBtn = document.getElementById('firstPage');
    const prevBtn = document.getElementById('prevPage');
    const nextBtn = document.getElementById('nextPage');
    const lastBtn = document.getElementById('lastPage');
    
    if (firstBtn) firstBtn.disabled = currentPage <= 1;
    if (prevBtn) prevBtn.disabled = currentPage <= 1;
    if (nextBtn) nextBtn.disabled = currentPage >= totalPages;
    if (lastBtn) lastBtn.disabled = currentPage >= totalPages;
}

// 设置分页监听器
function setupPaginationListeners() {
    // 首页按钮
    const firstBtn = document.getElementById('firstPage');
    if (firstBtn) {
        firstBtn.addEventListener('click', () => {
            if (currentPage > 1) {
                loadAuditLogs(1, currentSearchParams);
            }
        });
    }
    
    // 上一页按钮
    const prevBtn = document.getElementById('prevPage');
    if (prevBtn) {
        prevBtn.addEventListener('click', () => {
            if (currentPage > 1) {
                loadAuditLogs(currentPage - 1, currentSearchParams);
            }
        });
    }
    
    // 下一页按钮
    const nextBtn = document.getElementById('nextPage');
    if (nextBtn) {
        nextBtn.addEventListener('click', () => {
            if (currentPage < totalPages) {
                loadAuditLogs(currentPage + 1, currentSearchParams);
            }
        });
    }
    
    // 末页按钮
    const lastBtn = document.getElementById('lastPage');
    if (lastBtn) {
        lastBtn.addEventListener('click', () => {
            if (currentPage < totalPages) {
                loadAuditLogs(totalPages, currentSearchParams);
            }
        });
    }
    
    // 跳转按钮
    const pageJumpBtn = document.getElementById('pageJumpBtn');
    if (pageJumpBtn) {
        pageJumpBtn.addEventListener('click', () => {
            const pageInput = document.getElementById('currentPageInput');
            if (pageInput) {
                const targetPage = parseInt(pageInput.value);
                if (targetPage >= 1 && targetPage <= totalPages && targetPage !== currentPage) {
                    loadAuditLogs(targetPage, currentSearchParams);
                }
            }
        });
    }
    
    // 页面大小选择变更
    document.addEventListener('change', function(e) {
        if (e.target && e.target.id === 'pageSizeSelect') {
            pageSize = parseInt(e.target.value);
            loadAuditLogs(1, currentSearchParams); // 重新从第一页开始
        }
    });
}

// 显示导出模态框
function showExportModal() {
    const modal = document.getElementById('exportModal');
    if (modal) {
        modal.classList.add('show');
    }
}

// 设置导出模态框
function setupExportModal() {
    const modal = document.getElementById('exportModal');
    const closeBtn = modal?.querySelector('.close-btn');
    const cancelBtn = document.getElementById('cancelExport');
    const confirmBtn = document.getElementById('confirmExport');
    
    // 关闭模态框
    const closeModal = () => {
        if (modal) {
            modal.classList.remove('show');
        }
    };
    
    if (closeBtn) {
        closeBtn.addEventListener('click', closeModal);
    }
    
    if (cancelBtn) {
        cancelBtn.addEventListener('click', closeModal);
    }
    
    // 点击模态框外部关闭
    if (modal) {
        modal.addEventListener('click', (e) => {
            if (e.target === modal) {
                closeModal();
            }
        });
    }
    
    // 确认导出
    if (confirmBtn) {
        confirmBtn.addEventListener('click', performExport);
    }
}

// 执行导出
function performExport() {
    const format = document.querySelector('input[name="exportFormat"]:checked')?.value || 'csv';
    
    const requestData = {
        command: 'export_logs',
        format: format,
        ...currentSearchParams
    };
    
    // 显示加载状态
    showLoading(true);
    
    fetch('/cgi-bin/audit.cgi', {
        method: 'POST',
        headers: {
            'Content-Type': 'application/json',
        },
        body: JSON.stringify(requestData)
    })
    .then(response => {
        console.log('导出响应状态:', response.status, response.statusText);
        
        if (!response.ok) {
            throw new Error(`HTTP错误: ${response.status} ${response.statusText}`);
        }
        
        // 检查响应内容类型
        const contentType = response.headers.get('content-type');
        if (!contentType || !contentType.includes('application/json')) {
            // 如果不是JSON，先获取文本内容查看错误信息
            return response.text().then(text => {
                console.log('导出非JSON响应内容:', text);
                throw new Error('服务器返回非JSON响应: ' + text.substring(0, 200));
            });
        }
        
        return response.json();
    })
    .then(data => {
        showLoading(false);
        
        if (data.success) {
            downloadFile(data.data, format);
            
            // 关闭模态框
            const modal = document.getElementById('exportModal');
            if (modal) {
                modal.classList.remove('show');
            }
            
            showSuccess('导出成功！');
        } else {
            showError('导出失败: ' + (data.message || '未知错误'));
        }
    })
    .catch(error => {
        showLoading(false);
        showError('导出失败: ' + error.message);
        console.error('Export error:', error);
    });
}

// 下载文件
function downloadFile(data, format) {
    let content, mimeType, filename;
    
    switch (format) {
        case 'csv':
            // 添加UTF-8 BOM以解决中文乱码问题
            content = '\uFEFF' + data;
            mimeType = 'text/csv;charset=utf-8;';
            filename = 'audit_logs_' + new Date().toISOString().slice(0, 10) + '.csv';
            break;
        case 'json':
            content = JSON.stringify(data, null, 2);
            mimeType = 'application/json;charset=utf-8;';
            filename = 'audit_logs_' + new Date().toISOString().slice(0, 10) + '.json';
            break;
        default:
            showError('不支持的导出格式');
            return;
    }
    
    // 创建下载链接
    const blob = new Blob([content], { type: mimeType });
    const link = document.createElement('a');
    
    if (link.download !== undefined) {
        const url = URL.createObjectURL(blob);
        link.setAttribute('href', url);
        link.setAttribute('download', filename);
        link.style.visibility = 'hidden';
        document.body.appendChild(link);
        link.click();
        document.body.removeChild(link);
    }
}

// 显示加载状态
function showLoading(show) {
    const loadingEl = document.getElementById('loading');
    if (loadingEl) {
        loadingEl.style.display = show ? 'block' : 'none';
    }
}

// 显示错误信息
function showError(message) {
    console.error(message);
    alert('错误: ' + message);
}

// 显示成功信息
function showSuccess(message) {
    console.log(message);
    alert(message);
}

// 添加日志记录函数（供其他模块调用）
function addAuditLog(logType, result, username, ip, content, source, timestamp) {
    const requestData = {
        command: 'add_log',
        logType: logType,
        result: result,
        username: username,
        ip: ip,
        content: content,
        source: source,
        timestamp: timestamp
    };
    
    fetch('/cgi-bin/audit.cgi', {
        method: 'POST',
        headers: {
            'Content-Type': 'application/json',
        },
        body: JSON.stringify(requestData)
    })
    .then(response => {
        console.log('添加日志响应状态:', response.status, response.statusText);
        
        if (!response.ok) {
            throw new Error(`HTTP错误: ${response.status} ${response.statusText}`);
        }
        
        // 检查响应内容类型
        const contentType = response.headers.get('content-type');
        if (!contentType || !contentType.includes('application/json')) {
            // 如果不是JSON，先获取文本内容查看错误信息
            return response.text().then(text => {
                console.log('添加日志非JSON响应内容:', text);
                throw new Error('服务器返回非JSON响应: ' + text.substring(0, 200));
            });
        }
        
        return response.json();
    })
    .then(data => {
        if (!data.success) {
            console.error('添加日志失败:', data.message);
        }
    })
    .catch(error => {
        console.error('添加日志错误:', error);
    });
}

// 导出函数供全局使用
window.AuditLog = {
    add: addAuditLog,
    refresh: refreshLogs
};
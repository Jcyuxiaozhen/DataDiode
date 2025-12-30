// 告警管理前端交互脚本

// 全局变量
let currentPage = 1;
let pageSize = 15;
let totalPages = 1;
let totalRecords = 0;
let alerts = [];
let selectedAlerts = new Set();
let currentSearchParams = {};

// 初始化页面
document.addEventListener('DOMContentLoaded', function() {
    loadAlerts();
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
    
    // 刷新按钮
    const refreshBtn = document.getElementById('refreshBtn');
    if (refreshBtn) {
        refreshBtn.addEventListener('click', refreshAlerts);
    }
    
    // 全选复选框
    const selectAllCheckbox = document.getElementById('selectAll');
    if (selectAllCheckbox) {
        selectAllCheckbox.addEventListener('change', function() {
            const checkboxes = document.querySelectorAll('.alert-checkbox');
            const isChecked = this.checked;
            
            checkboxes.forEach(checkbox => {
                checkbox.checked = isChecked;
                const alertId = checkbox.getAttribute('data-alert-id');
                if (isChecked) {
                    selectedAlerts.add(alertId);
                } else {
                    selectedAlerts.delete(alertId);
                }
            });
            
            updateHandleButtonsState();
        });
    }
    
    // 处理选中告警按钮
    const handleSelectedBtn = document.getElementById('handleSelectedBtn');
    if (handleSelectedBtn) {
        handleSelectedBtn.addEventListener('click', handleSelectedAlerts);
    }
    
    // 处理全部告警按钮
    // const handleAllBtn = document.getElementById('handleAllBtn');
    // if (handleAllBtn) {
    //     handleAllBtn.addEventListener('click', handleAllAlerts);
    // }
    
    // 分页按钮
    setupPaginationListeners();
    
    // 页面大小选择器
    const pageSizeSelect = document.getElementById('pageSizeSelect');
    if (pageSizeSelect) {
        pageSizeSelect.addEventListener('change', function() {
            pageSize = parseInt(this.value);
            currentPage = 1;
            loadAlerts(1, currentSearchParams);
        });
    }
    

}

// 加载告警数据
// 加载告警数据（修改后，新增后端数据打印逻辑）
function loadAlerts(page = 1, searchParams = {}) {
    currentPage = page;
    currentSearchParams = searchParams;
    
    const requestData = {
        command: 'query_alerts',
        page: page,
        pageSize: pageSize,
        ...searchParams  // 将搜索参数传递给后端
    };
    
    // 添加调试信息：打印发送给后端的请求参数
    console.log('📤 发送给后端的请求参数:', JSON.stringify(requestData, null, 2));
    
    // 显示加载状态
    showLoading(true);
    
    fetch('/cgi-bin/alert.cgi', {
        method: 'POST',
        headers: {
            'Content-Type': 'application/json',
        },
        body: JSON.stringify(requestData)
    })
    .then(response => {
        console.log('📥 后端响应状态:', response.status, response.statusText);
        
        if (!response.ok) {
            // 尝试获取错误响应的详细内容（非JSON时）
            return response.text().then(errorText => {
                console.error('❌ 后端返回错误响应（非JSON）:', errorText);
                throw new Error(`HTTP错误: ${response.status} ${response.statusText}. 服务器响应: ${errorText.substring(0, 500)}`);
            });
        }
        
        // 检查响应内容类型
        const contentType = response.headers.get('content-type');
        if (!contentType || !contentType.includes('application/json')) {
            // 非JSON响应：打印完整文本内容
            return response.text().then(text => {
                console.error('❌ 后端返回非JSON数据:', text);
                throw new Error('服务器返回非JSON响应: ' + text.substring(0, 200));
            });
        }
        
        return response.json();
    })
    .then(data => {
        showLoading(false);
        
        // 🌟 新增：打印后端返回的完整数据（格式化后更易读）
        console.log('📦 后端返回的完整数据:', JSON.stringify(data, null, 2));
        
        // 🌟 新增：单独打印告警列表数据（方便查看具体条目）
        if (data.data && data.data.alerts) {
            console.log('📋 后端返回的告警列表:', JSON.stringify(data.data.alerts, null, 2));
        }
        
        if (data.success) {
            alerts = data.data.alerts || [];
            totalRecords = data.data.total || 0;
            displayAlerts(alerts);
            updatePagination(data.data);
            
            // 原有调试信息：打印后端可能返回的debug字段
            if (data.debug && data.debug.length > 0) {
                console.log('🔧 后端调试信息:', data.debug);
            }
        } else {
            // 打印后端返回的错误信息（若有）
            console.error('❌ 后端返回业务错误:', data.message || '未知业务错误');
            showError('加载告警数据失败: ' + (data.message || '未知错误'));
        }
    })
    .catch(error => {
        showLoading(false);
        showError('网络错误: ' + error.message);
        console.error('💥 网络请求异常:', error);
        // 清空数据
        alerts = [];
        totalRecords = 0;
        displayAlerts([]);
        updatePagination({ total: 0, page: 1, pageSize: pageSize, totalPages: 0 });
    });
}

// 显示告警数据
function displayAlerts(alertList) {
    const tbody = document.querySelector('#alertTable tbody');
    if (!tbody) return;
    
    tbody.innerHTML = '';
    selectedAlerts.clear();
    
    if (!alertList || alertList.length === 0) {
        tbody.innerHTML = '<tr><td colspan="7" class="text-center">暂无告警数据</td></tr>';
        updateHandleButtonsState();
        return;
    }
    
    alertList.forEach(alert => {
        const row = createAlertRow(alert);
        tbody.appendChild(row);
    });
    
    bindCheckboxEvents();
    updateHandleButtonsState();
}

// 绑定复选框事件
function bindCheckboxEvents() {
    const checkboxes = document.querySelectorAll('.alert-checkbox');
    const selectAllCheckbox = document.getElementById('selectAll');
    
    checkboxes.forEach(checkbox => {
        checkbox.addEventListener('change', function() {
            const alertId = this.getAttribute('data-alert-id');
            
            if (this.checked) {
                selectedAlerts.add(alertId);
            } else {
                selectedAlerts.delete(alertId);
            }
            
            // 更新全选复选框状态
            if (selectAllCheckbox) {
                const totalCheckboxes = checkboxes.length;
                const checkedCheckboxes = document.querySelectorAll('.alert-checkbox:checked').length;
                
                selectAllCheckbox.checked = totalCheckboxes > 0 && checkedCheckboxes === totalCheckboxes;
                selectAllCheckbox.indeterminate = checkedCheckboxes > 0 && checkedCheckboxes < totalCheckboxes;
            }
            
            updateHandleButtonsState();
        });
    });
}

// 创建告警行
// 统一维护风险等级的配置映射
const riskLevelConfig = {
  critical: { class: 'critical', text: '严重警告' },
  medium: { class: 'medium', text: '中等警告' },
  low: { class: 'low', text: '一般警告' }
};

// 获取风险等级对应的配置（类名和文本）
function getRiskLevelConfig(level) {
  const key = (level || '').toLowerCase();
  // 找不到对应配置时，默认使用low等级
  return riskLevelConfig[key] || riskLevelConfig.low;
}

function createAlertRow(alert) {
  const row = document.createElement('tr');
  // 获取当前风险等级的配置
  const riskConfig = getRiskLevelConfig(alert.riskLevel);
  
  row.innerHTML = `
      <td><input type="checkbox" class="alert-checkbox" data-alert-id="${alert.id}"></td>
      <td>${alert.content}</td>
      <td><span class="risk-level ${riskConfig.class}">${riskConfig.text}</span></td>
      <td>${alert.count || 1}</td>
      <td>${formatDateTime(alert.firstOccurTime)}</td>
      <td>${formatDateTime(alert.lastOccurTime)}</td>
      <td><span class="status ${getStatusClass(alert.status)}">${getStatusText(alert.status)}</span></td>
  `;
  
  return row;
}

// 获取状态样式类
function getStatusClass(status) {
    // 支持中文和英文状态值
    return (status === '已处理' || status === 'handled') ? 'handled' : 'pending';
}

// 获取状态文本
function getStatusText(status) {
    // 支持中文和英文状态值，统一显示为中文
    return (status === '已处理' || status === 'handled') ? '已处理' : '待处理';
}

// 格式化日期时间
function formatDateTime(timestamp) {
    if (!timestamp) return '-';
    
    try {
        const date = new Date(timestamp);
        if (isNaN(date.getTime())) {
            return timestamp; // 如果无法解析，返回原始值
        }
        
        const year = date.getFullYear();
        const month = String(date.getMonth() + 1).padStart(2, '0');
        const day = String(date.getDate()).padStart(2, '0');
        const hours = String(date.getHours()).padStart(2, '0');
        const minutes = String(date.getMinutes()).padStart(2, '0');
        const seconds = String(date.getSeconds()).padStart(2, '0');
        
        return `${year}-${month}-${day} ${hours}:${minutes}:${seconds}`;
    } catch (error) {
        return timestamp;
    }
}

// 执行搜索
function performSearch() {
    const searchParams = {
        startTime: document.getElementById('start-time')?.value || '',
        endTime: document.getElementById('end-time')?.value || '',
        riskLevel: document.getElementById('risk-level')?.value || '',
        riskType: document.getElementById('risk-type')?.value || ''
    };
    
    // 添加前端调试信息
    console.log('🔍 获取到的表单值:', searchParams);
    
    // 验证和修正风险类型值
    if (searchParams.riskType) {
        const riskTypeElement = document.getElementById('risk-type');
        const selectedOption = riskTypeElement.options[riskTypeElement.selectedIndex];
        
        // 确保使用正确的选项值
        if (selectedOption && selectedOption.value !== searchParams.riskType) {
            console.log('⚠️ 风险类型值不匹配，修正中...', {
                原值: searchParams.riskType,
                正确值: selectedOption.value
            });
            searchParams.riskType = selectedOption.value;
        }
        
        // 额外验证：如果值是'cpu'，强制修正为'CPU利用率告警'
        if (searchParams.riskType === 'cpu') {
            console.log('⚠️ 检测到错误的风险类型值"cpu"，修正为"CPU利用率告警"');
            searchParams.riskType = 'CPU利用率告警';
        }
    }
    
    // 移除空值
    Object.keys(searchParams).forEach(key => {
        if (!searchParams[key]) {
            delete searchParams[key];
        }
    });
    
    // 添加前端调试信息
    console.log('🔍 处理后的参数:', searchParams);
    
    loadAlerts(1, searchParams);
}

// 重置搜索条件
function resetSearch() {
    document.getElementById('start-time').value = '';
    document.getElementById('end-time').value = '';
    document.getElementById('risk-level').value = '';
    document.getElementById('risk-type').value = '';
    
    loadAlerts(1, {});
}

// 刷新告警数据
function refreshAlerts() {
    loadAlerts(currentPage, currentSearchParams);
}

// 处理选中的告警
// 在文件开头添加日志记录函数
function logAttempt(module, username, success, message) {
    const logData = {
        command: 'write_log',
        username: username || localStorage.getItem('username') || 'unknown',
        device_type: 'ISM',
        module: module,
        log_type: 'OPERLOG(1)',
        content: message,
        result: success ? 'success' : 'failure',
        pri: 10
    };

    // 发送日志到平台日志接口
    fetch('/cgi-bin/F_writelog.cgi', {
        method: 'POST',
        headers: {
            'Content-Type': 'application/json',
        },
        body: JSON.stringify(logData)
    })
    .then(response => {
        if (response.ok) {
            console.log('告警处理日志写入成功');
        } else {
            console.warn('告警处理日志写入失败');
        }
    })
    .catch(error => {
        console.warn('告警处理日志写入异常:', error);
    });
}

// 修改handleSelectedAlerts函数，在成功处理后添加日志记录
function handleSelectedAlerts() {
    if (selectedAlerts.size === 0) {
        showError('请先选择要处理的告警');
        return;
    }
    
    // 获取选中告警的状态信息
    const pendingAlerts = [];
    const handledAlerts = [];
    
    selectedAlerts.forEach(alertId => {
        // 查找对应的告警行
        const checkbox = document.querySelector(`input[data-alert-id="${alertId}"]`);
        if (checkbox) {
            const row = checkbox.closest('tr');
            const statusElement = row.querySelector('.status');
            const statusText = statusElement ? statusElement.textContent.trim() : '';
            
            if (statusText === '已处理') {
                handledAlerts.push(alertId);
            } else {
                pendingAlerts.push(alertId);
            }
        }
    });
    
    // 如果所有选中的告警都已经是"已处理"状态
    if (pendingAlerts.length === 0) {
        // 已处理的无需重复写日志，直接提示并返回
        showError('选中的告警都已经是"已处理"状态，无需重复处理');
        return;
    }
    
    // 如果有部分告警已经是"已处理"状态，给出提示
    let confirmMessage = '';
    if (handledAlerts.length > 0) {
        confirmMessage = `选中的告警中有 ${handledAlerts.length} 个已经是"已处理"状态，将只处理剩余的 ${pendingAlerts.length} 个待处理告警。\n\n确定要继续吗？`;
    } else {
        confirmMessage = `确定要将选中的 ${pendingAlerts.length} 个告警设置为已处理吗？`;
    }
    
    // 确认操作
    if (!confirm(confirmMessage)) {
        return;
    }
    
    const requestData = {
        command: 'handle_selected_alerts',
        alertIds: pendingAlerts  // 只发送待处理的告警ID
    };
    
    showLoading(true);
    
    fetch('/cgi-bin/alert.cgi', {
        method: 'POST',
        headers: {
            'Content-Type': 'application/json'
        },
        body: JSON.stringify(requestData)
    })
    .then(response => {
        if (!response.ok) {
            throw new Error(`HTTP错误: ${response.status}`);
        }
        return response.json();
    })
    .then(data => {
        if (data.success) {
            let successMessage = `成功处理 ${pendingAlerts.length} 个告警`;
            if (handledAlerts.length > 0) {
                successMessage += `（跳过了 ${handledAlerts.length} 个已处理的告警）`;
            }
            
            // 记录成功日志
            logAttempt('operation', null, true, `告警处理成功: 处理${pendingAlerts.length}个告警`);
            
            showSuccess(successMessage);
            selectedAlerts.clear();
            refreshAlerts();
        } else {
            // 记录失败日志
            logAttempt('operation', null, false, `告警处理失败: ${data.message}`);
            showError(data.message || '处理告警失败');
        }
    })
    .catch(error => {
        console.error('处理告警失败:', error);
        // 记录异常日志
        logAttempt('operation', null, false, '处理告警异常: ' + error.message);
        showError('处理告警失败: ' + error.message);
    })
    .finally(() => {
        showLoading(false);
    });
}

// 处理全部告警
/*
function handleAllAlerts() {
    if (confirm('确定要处理所有告警吗？')) {
        const requestData = {
            command: 'handle_all_alerts'
        };
        
        showLoading(true);
        
        fetch('/cgi-bin/alert.cgi', {
            method: 'POST',
            headers: {
                'Content-Type': 'application/json',
            },
            body: JSON.stringify(requestData)
        })
        .then(response => {
            if (!response.ok) {
                throw new Error(`HTTP错误: ${response.status} ${response.statusText}`);
            }
            return response.json();
        })
        .then(data => {
            showLoading(false);
            
            if (data.success) {
                showSuccess('全部告警处理成功');
                refreshAlerts();
            } else {
                showError('处理告警失败: ' + (data.message || '未知错误'));
            }
        })
        .catch(error => {
            showLoading(false);
            showError('网络错误: ' + error.message);
            console.error('Error:', error);
        });
    }
}
*/

// 更新分页信息
function updatePagination(data) {
    totalPages = data.totalPages || Math.ceil((data.total || 0) / pageSize);
    totalRecords = data.total || 0;
    
    // 更新总记录数显示
    const totalRecordsSpan = document.getElementById('totalRecords');
    if (totalRecordsSpan) {
        totalRecordsSpan.textContent = totalRecords;
    }
    
    // 更新总页数显示
    const totalPagesSpan = document.getElementById('totalPages');
    if (totalPagesSpan) {
        totalPagesSpan.textContent = totalPages;
    }
    
    // 更新当前页输入框
    const pageInput = document.getElementById('pageInput');
    if (pageInput) {
        pageInput.value = currentPage;
        pageInput.max = totalPages;
    }
    
    // 更新分页按钮状态
    const prevBtn = document.getElementById('prevPageBtn');
    const nextBtn = document.getElementById('nextPageBtn');
    const firstBtn = document.getElementById('firstPageBtn');
    const lastBtn = document.getElementById('lastPageBtn');
    
    if (prevBtn) prevBtn.disabled = currentPage <= 1;
    if (nextBtn) nextBtn.disabled = currentPage >= totalPages;
    if (firstBtn) firstBtn.disabled = currentPage <= 1;
    if (lastBtn) lastBtn.disabled = currentPage >= totalPages;
}

// 设置分页事件监听器
function setupPaginationListeners() {
    // 首页
    const firstBtn = document.getElementById('firstPageBtn');
    if (firstBtn) {
        firstBtn.addEventListener('click', () => {
            if (currentPage > 1) {
                loadAlerts(1, currentSearchParams);
            }
        });
    }
    
    // 上一页
    const prevBtn = document.getElementById('prevPageBtn');
    if (prevBtn) {
        prevBtn.addEventListener('click', () => {
            if (currentPage > 1) {
                loadAlerts(currentPage - 1, currentSearchParams);
            }
        });
    }
    
    // 下一页
    const nextBtn = document.getElementById('nextPageBtn');
    if (nextBtn) {
        nextBtn.addEventListener('click', () => {
            if (currentPage < totalPages) {
                loadAlerts(currentPage + 1, currentSearchParams);
            }
        });
    }
    
    // 末页
    const lastBtn = document.getElementById('lastPageBtn');
    if (lastBtn) {
        lastBtn.addEventListener('click', () => {
            if (currentPage < totalPages) {
                loadAlerts(totalPages, currentSearchParams);
            }
        });
    }
    
    // 跳转到指定页
    const pageInput = document.getElementById('pageInput');
    const goBtn = document.getElementById('jumpBtn');
    
    if (pageInput && goBtn) {
        goBtn.addEventListener('click', () => {
            const targetPage = parseInt(pageInput.value);
            if (targetPage >= 1 && targetPage <= totalPages && targetPage !== currentPage) {
                loadAlerts(targetPage, currentSearchParams);
            }
        });
        
        pageInput.addEventListener('keypress', (e) => {
            if (e.key === 'Enter') {
                goBtn.click();
            }
        });
    }
}

// 绑定复选框事件
// 更新处理按钮状态
function updateHandleButtonsState() {
    const handleSelectedBtn = document.getElementById('handleSelectedBtn');
    if (handleSelectedBtn) {
        if (selectedAlerts.size === 0) {
            handleSelectedBtn.disabled = true;
            handleSelectedBtn.title = '请先选择要处理的告警';
        } else {
            // 检查选中的告警中是否有待处理的
            let hasPendingAlerts = false;
            
            selectedAlerts.forEach(alertId => {
                const checkbox = document.querySelector(`input[data-alert-id="${alertId}"]`);
                if (checkbox) {
                    const row = checkbox.closest('tr');
                    const statusElement = row.querySelector('.status');
                    const statusText = statusElement ? statusElement.textContent.trim() : '';
                    
                    if (statusText !== '已处理') {
                        hasPendingAlerts = true;
                    }
                }
            });
            
            if (hasPendingAlerts) {
                handleSelectedBtn.disabled = false;
                handleSelectedBtn.title = '设置选中的告警为已处理';
            } else {
                handleSelectedBtn.disabled = true;
                handleSelectedBtn.title = '选中的告警都已经是"已处理"状态';
            }
        }
    }
}

// 显示加载状态
function showLoading(show) {
    // 可以在这里添加加载动画的显示/隐藏逻辑
    console.log(show ? '加载中...' : '加载完成');
}

// 显示错误信息
function showError(message) {
    console.error('错误:', message);
    alert('错误: ' + message);
}

// 显示成功信息
function showSuccess(message) {
    console.log('成功:', message);
    alert('成功: ' + message);
}

// 导出全局函数供其他脚本使用
window.AlertManager = {
    refresh: refreshAlerts,
    loadAlerts: loadAlerts
};
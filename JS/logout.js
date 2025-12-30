// 统一的登出处理函数
function handleLogout() {
    console.log('=== handleLogout函数被调用 ===');
    
    // 记录登出日志
    const username = getCurrentUsername();
    console.log('获取到的用户名:', username);

    // 记录登出日志到平台日志（IP与时间由后端获取）
    const logData = {
        command: 'write_log',
        username: username,
        module: 'logout',          // 模块标识
        device_type: 'ISM',        // 平台规范设备类型
        log_type: 'OPERLOG(1)',    // 操作日志类型
        result: 'success',         // 登出一般视为成功
        // 后端会自动补充 host-ip(86)，这里按规范拼接其余字段
        content: 'client-type(84):web;user-name(85):' + username + ';error-code(87):0;用户登出:登出成功。result:成功',
        pri: 51                    // 默认PRI
    };
    console.log('准备发送的请求数据:', logData);

    fetch('/cgi-bin/F_writelog.cgi', {
        method: 'POST',
        headers: {
            'Content-Type': 'application/json'
        },
        body: JSON.stringify(logData)
    })
    .then(response => {
        console.log('收到响应:', response.status, response.statusText);
        if (!response.ok) {
            throw new Error(`HTTP错误: ${response.status} ${response.statusText}`);
        }
        return response.text();
    })
    .then(data => {
        console.log('响应内容:', data);
        console.log('平台日志记录成功，准备执行登出操作');
        // 日志记录成功后再执行登出操作
        performLogout();
    })
    .catch(error => {
        console.error('记录平台登出日志失败:', error);
        console.error('错误详情:', error.message, error.stack);
        // 即使日志记录失败，也要执行登出操作
        performLogout();
    })
    .finally(() => {
        console.log('=== handleLogout函数执行完成 ===');
    });
}

// 执行实际的登出操作
function performLogout() {
    // 清除本地存储的用户信息
    localStorage.removeItem('username');  // 修正键名
    localStorage.removeItem('userRole');
    localStorage.removeItem('loginTime');
    
    // 跳转到首页登录页
    window.location.href = 'index.html';
}

// 获取当前用户名的函数
function getCurrentUsername() {
    console.log('=== getCurrentUsername函数被调用 ===');
    
    // 检查所有 localStorage 内容
    console.log('localStorage 所有内容:');
    for (let i = 0; i < localStorage.length; i++) {
        const key = localStorage.key(i);
        console.log(`${key}: ${localStorage.getItem(key)}`);
    }
    
    // 从localStorage获取用户名（登录时保存的是'username'）
    const username = localStorage.getItem('username');
    console.log('localStorage中的username:', username);
    
    const result = username || 'unknown';
    console.log('返回的用户名:', result);
    return result;
}

// 获取客户端IP地址
function getClientIP() {
    console.log('=== 开始获取客户端IP地址 ===');
    
    return new Promise((resolve) => {
        // 方法1: 尝试通过WebRTC获取本地IP
        try {
            const pc = new RTCPeerConnection({
                iceServers: [{ urls: 'stun:stun.l.google.com:19302' }]
            });
            
            let ipFound = false;
            
            pc.createDataChannel('');
            pc.createOffer().then(offer => {
                pc.setLocalDescription(offer);
                console.log('WebRTC offer创建成功');
            }).catch(err => {
                console.error('WebRTC offer创建失败:', err);
            });
            
            pc.onicecandidate = (ice) => {
                if (ice && ice.candidate && ice.candidate.candidate && !ipFound) {
                    const candidate = ice.candidate.candidate;
                    console.log('ICE candidate:', candidate);
                    
                    // 匹配IPv4地址
                    const ipMatch = candidate.match(/([0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3})/);
                    if (ipMatch && !ipMatch[1].startsWith('127.') && !ipMatch[1].startsWith('169.254.')) {
                        console.log('通过WebRTC获取到IP:', ipMatch[1]);
                        ipFound = true;
                        pc.close();
                        resolve(ipMatch[1]);
                        return;
                    }
                }
            };
            
            pc.onicecandidateerror = (error) => {
                console.error('ICE candidate错误:', error);
            };
            
            // 超时处理
            setTimeout(() => {
                if (!ipFound) {
                    console.log('WebRTC获取IP超时，尝试备用方法');
                    pc.close();
                    
                    // 方法2: 使用外部服务获取IP
                    fetch('https://api.ipify.org?format=json')
                        .then(response => response.json())
                        .then(data => {
                            console.log('通过外部服务获取到IP:', data.ip);
                            resolve(data.ip);
                        })
                        .catch(err => {
                            console.error('外部服务获取IP失败:', err);
                            // 方法3: 返回本地IP作为备用
                            resolve('127.0.0.1');
                        });
                }
            }, 2000);
            
        } catch (error) {
            console.error('WebRTC初始化失败:', error);
            resolve('获取失败');
        }
    });
}

// 为所有登出按钮绑定事件
function bindLogoutButtons() {
    console.log('=== bindLogoutButtons函数被调用 ===');
    // 查找所有登出按钮并绑定事件
    const logoutButtons = document.querySelectorAll('.logout-btn, [onclick*="logout"], [onclick*="登出"], [onclick*="login.html"], [onclick*="index.html"]');
    console.log('找到的潜在登出按钮数量:', logoutButtons.length);
    
    logoutButtons.forEach((button, index) => {
        console.log(`检查按钮 ${index + 1}:`, button.textContent.trim(), button.className);
        // 检查是否是登出按钮（通过类名或按钮文本）
        const isLogoutButton = button.classList.contains('logout-btn') || 
                              button.textContent.includes('退出') || 
                              button.textContent.includes('登出') ||
                              button.innerHTML.includes('fa-sign-out-alt');
        
        console.log(`按钮 ${index + 1} 是否为登出按钮:`, isLogoutButton);
        
        if (isLogoutButton && !button.hasAttribute('data-logout-bound')) {
            console.log(`为按钮 ${index + 1} 绑定登出事件`);
            // 移除原有的onclick事件
            button.removeAttribute('onclick');
            
            // 标记已绑定，防止重复绑定
            button.setAttribute('data-logout-bound', 'true');
            
            // 绑定新的点击事件
            button.addEventListener('click', function(e) {
                console.log('登出按钮被点击!');
                e.preventDefault();
                handleLogout();
            });
        }
    });
    console.log('=== bindLogoutButtons函数执行完成 ===');
}
// 页面加载完成后绑定登出按钮
if (document.readyState === 'loading') {
    console.log('文档正在加载中，等待DOMContentLoaded事件');
    document.addEventListener('DOMContentLoaded', function() {
        console.log('DOM内容加载完成，开始绑定登出按钮');
        bindLogoutButtons();
    });
} else {
    console.log('文档已加载完成，立即绑定登出按钮');
    bindLogoutButtons();
}
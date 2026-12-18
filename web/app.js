/* Cutty Sark — Web interface JavaScript */

// Navigation
const navLinks = document.querySelectorAll('.nav-link');
const pages = document.querySelectorAll('.page');

navLinks.forEach(link => {
    link.addEventListener('click', (e) => {
        e.preventDefault();
        const targetId = link.getAttribute('href').substring(1);

        navLinks.forEach(l => l.classList.remove('active'));
        pages.forEach(p => p.classList.remove('active'));

        link.classList.add('active');
        document.getElementById(targetId).classList.add('active');

        if (targetId === 'diag') loadDiagnostics();
    });
});

// API helper
async function api(endpoint, method = 'GET') {
    try {
        const response = await fetch(`/api${endpoint}`, { method });
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        return await response.json();
    } catch (err) {
        console.error(`API error (${endpoint}):`, err);
        return { error: err.message };
    }
}

// Player controls
document.getElementById('btn-play').addEventListener('click', async () => {
    showNotice('Starting playback — Wi-Fi will disconnect shortly.');
    const result = await api('/play', 'POST');
    if (!result.error) {
        document.getElementById('btn-play').disabled = true;
        document.getElementById('btn-stop').disabled = false;
        // Browser will disconnect; show reconnection notice
        showNotice('Playback started. Wi-Fi disconnected — this page will reconnect automatically after playback.');
        // Attempt to detect disconnection and schedule reconnect
        scheduleReconnectCheck();
    }
});

document.getElementById('btn-stop').addEventListener('click', async () => {
    await api('/stop', 'POST');
    document.getElementById('btn-play').disabled = false;
    document.getElementById('btn-stop').disabled = true;
    hideNotice();
});

document.getElementById('btn-update').addEventListener('click', async () => {
    const result = await api('/update', 'POST');
    if (!result.error) {
        alert('Manual update started. Check the OLED for progress.');
    } else {
        alert('Update failed: ' + result.error);
    }
});

document.getElementById('btn-backup').addEventListener('click', async () => {
    showNotice('Starting backup playback…');
    // Backup play uses the same play endpoint — device decides
    const result = await api('/play', 'POST');
    if (result.error) alert('Backup playback failed: ' + result.error);
});

// Diagnostics
function loadDiagnostics() {
    fetch('/api/diag')
        .then(r => r.text())
        .then(text => {
            document.getElementById('diag-output').textContent = text;
        })
        .catch(err => {
            document.getElementById('diag-output').textContent = 'Error: ' + err.message;
        });
}

document.getElementById('btn-refresh-diag').addEventListener('click', loadDiagnostics);

document.getElementById('btn-download-logs').addEventListener('click', () => {
    fetch('/api/logs')
        .then(r => r.text())
        .then(text => {
            const blob = new Blob([text], { type: 'text/plain' });
            const url = URL.createObjectURL(blob);
            const a = document.createElement('a');
            a.href = url;
            a.download = 'cutty-sark-logs.txt';
            a.click();
            URL.revokeObjectURL(url);
        });
});

document.getElementById('btn-clear-logs').addEventListener('click', () => {
    if (confirm('Clear all logs?')) {
        fetch('/api/logs/clear', { method: 'POST' })
            .then(() => loadDiagnostics());
    }
});

// Settings form
document.getElementById('settings-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const settings = {
        rss_url: document.getElementById('set-rss-url').value,
        rss_interval: parseInt(document.getElementById('set-rss-interval').value),
        wifi_ssid: document.getElementById('set-wifi-ssid').value,
        wifi_password: document.getElementById('set-wifi-password').value,
        oled_brightness: parseInt(document.getElementById('set-oled-brightness').value),
        timezone: document.getElementById('set-timezone').value,
    };
    const result = await api('/settings', 'POST');
    // Note: settings endpoint would need to be implemented on the device
    alert('Settings save requested.');
});

document.getElementById('btn-reboot').addEventListener('click', () => {
    if (confirm('Reboot the device?')) {
        fetch('/api/reboot', { method: 'POST' });
    }
});

document.getElementById('btn-setup-mode').addEventListener('click', () => {
    if (confirm('Enter Wi-Fi setup mode? The device will start a configuration access point.')) {
        fetch('/api/setup-mode', { method: 'POST' });
    }
});

// Notice helpers
function showNotice(message) {
    const notice = document.getElementById('playback-notice');
    notice.textContent = message;
    notice.classList.remove('hidden');
}

function hideNotice() {
    document.getElementById('playback-notice').classList.add('hidden');
}

// Reconnection check: after playback, Wi-Fi restarts; poll until reachable
function scheduleReconnectCheck() {
    let attempts = 0;
    const maxAttempts = 30;  // ~60 seconds

    const check = setInterval(() => {
        attempts++;
        fetch('/api/status', { cache: 'no-store' })
            .then(() => {
                clearInterval(check);
                hideNotice();
                showNotice('Reconnected! Playback services restored.');
                setTimeout(hideNotice, 3000);
                // Refresh status
                loadStatus();
            })
            .catch(() => {
                if (attempts >= maxAttempts) {
                    clearInterval(check);
                    showNotice('Could not reconnect. Please refresh the page manually.');
                }
            });
    }, 2000);
}

// Load current status
function loadStatus() {
    api('/status').then(data => {
        if (data.status === 'ok') {
            // Update UI with status data
            console.log('Status:', data);
        }
    });
}

// Image zoom for shipping areas
document.getElementById('areas-map').addEventListener('click', function() {
    window.open(this.src, '_blank');
});

// Initial load
loadStatus();

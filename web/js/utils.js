
function escHtml(s) {
    return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
}

function setStatus(msg) {
    statusEl.textContent = msg;
    if (!statusDot) return;
    const lower = msg.toLowerCase();
    if (lower.includes("connected") || lower.includes("ready") || lower.includes("saved") || lower.includes("selected") || lower.includes("ok")) {
        statusDot.style.backgroundColor = "var(--color-primary)";
        statusDot.style.boxShadow = "0 0 6px var(--color-primary-glow)";
    } else if (lower.includes("dialing") || lower.includes("saving") || lower.includes("connecting") || lower.includes("thread")) {
        statusDot.style.backgroundColor = "#f59e0b";
        statusDot.style.boxShadow = "0 0 6px rgba(245, 158, 11, 0.4)";
    } else {
        statusDot.style.backgroundColor = "#ef4444";
        statusDot.style.boxShadow = "0 0 6px rgba(239, 68, 68, 0.4)";
    }
}


const BELL_ON_SVG = `
  <path d="M18 8A6 6 0 0 0 6 8c0 7-3 9-3 9h18s-3-2-3-9"></path>
  <path d="M13.73 21a2 2 0 0 1-3.46 0"></path>
`;

const BELL_OFF_SVG = `
  <path d="M13.73 21a2 2 0 0 1-3.46 0"></path>
  <path d="M18.63 13A17.89 17.89 0 0 1 18 8"></path>
  <path d="M6.26 6.26A5.86 5.86 0 0 0 6 8c0 7-3 9-3 9h14"></path>
  <path d="M18 8a6 6 0 0 0-9.33-5"></path>
  <line x1="1" y1="1" x2="23" y2="23"></line>
`;

function selectPeerBySender(sender) {
    const contact = contacts.find(c => c.name === sender || c.onion === sender);
    if (contact) {
        selectPeer(contact.onion, contact.name);
    } else if (sender.endsWith(".onion")) {
        selectPeer(sender, sender.slice(0, 12) + "…");
    }
}

function showNotification(title, options = {}, sender = null) {
    if (!("Notification" in window)) return;
    if (Notification.permission !== "granted") return;
    if (localStorage.getItem("notificationsEnabled") === "false") return;
    
    try {
        const notification = new Notification(title, options);
        notification.onclick = () => {
            window.focus();
            if (sender) {
                selectPeerBySender(sender);
            }
            notification.close();
        };
    } catch (e) {
        console.error("Failed to show notification:", e);
    }
}

function updateNotificationButtonUI() {
    const notifBtn = document.getElementById("toggle-notifications");
    if (!notifBtn) return;
    
    const svg = notifBtn.querySelector("svg");
    if (!svg) return;

    if (Notification.permission === "denied") {
        notifBtn.className = "action-icon-btn muted";
        notifBtn.title = "Notifications Blocked (Enable in settings)";
        svg.innerHTML = BELL_OFF_SVG;
    } else if (Notification.permission === "granted") {
        const enabled = localStorage.getItem("notificationsEnabled") !== "false";
        if (enabled) {
            notifBtn.className = "action-icon-btn active";
            notifBtn.title = "Notifications Enabled";
            svg.innerHTML = BELL_ON_SVG;
        } else {
            notifBtn.className = "action-icon-btn";
            notifBtn.title = "Notifications Muted";
            svg.innerHTML = BELL_OFF_SVG;
        }
    } else {
        notifBtn.className = "action-icon-btn";
        notifBtn.title = "Enable Notifications";
        svg.innerHTML = BELL_ON_SVG;
    }
}

function initNotifications() {
    const notifBtn = document.getElementById("toggle-notifications");
    if (!notifBtn) return;
    
    if (!("Notification" in window)) {
        notifBtn.style.display = "none";
        return;
    }
    
    updateNotificationButtonUI();
    
    notifBtn.addEventListener("click", () => {
        if (Notification.permission === "default") {
            Notification.requestPermission().then(permission => {
                if (permission === "granted") {
                    localStorage.setItem("notificationsEnabled", "true");
                    setStatus("Notifications enabled.");
                } else if (permission === "denied") {
                    setStatus("Notifications blocked. Enable them in site settings.");
                }
                updateNotificationButtonUI();
            });
        } else if (Notification.permission === "granted") {
            const currentlyEnabled = localStorage.getItem("notificationsEnabled") !== "false";
            const newState = !currentlyEnabled;
            localStorage.setItem("notificationsEnabled", newState ? "true" : "false");
            setStatus(newState ? "Notifications enabled." : "Notifications muted.");
            updateNotificationButtonUI();
        } else if (Notification.permission === "denied") {
            setStatus("Notifications blocked. Please change site permissions in browser settings.");
            updateNotificationButtonUI();
        }
    });
}

initNotifications();

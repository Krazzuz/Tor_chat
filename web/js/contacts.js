
function findContact(onion) {
    return contacts.find(c => c.onion === onion);
}

function renderContacts() {
    contactsList.innerHTML = "";
    contacts.forEach(({ name, onion }) => {
        const li = document.createElement("li");
        li.dataset.onion = onion;
        if (onion === activePeerOnion) li.classList.add("active");

        const dot = document.createElement("span");
        const status = onlineStatuses[onion] || "checking";
        dot.className = `contact-status-dot ${status}`;
        dot.title = `Status: ${status}`;

        const nameSpan = document.createElement("span");
        nameSpan.className = "contact-name";
        nameSpan.textContent = name;

        const settingsBtn = document.createElement("button");
        settingsBtn.className = "contact-settings-btn";
        settingsBtn.title = "Manage Contact";
        settingsBtn.innerHTML = `
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
                <circle cx="12" cy="12" r="3"></circle>
                <path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 0 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 0 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 0 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 0 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"></path>
            </svg>
        `;
        settingsBtn.addEventListener("click", (e) => {
            e.stopPropagation();
            openManageContactModal(name, onion);
        });

        li.appendChild(dot);
        li.appendChild(nameSpan);
        li.appendChild(settingsBtn);

        li.addEventListener("click", () => selectPeer(onion, name));
        contactsList.appendChild(li);
    });
}

function openManageContactModal(name, onion) {
    currentManagingOnion = onion;
    manageContactName.value = name;
    manageContactOnion.textContent = onion;
    contactModal.style.display = "flex";
    manageContactName.focus();
}

function queryAllContactsOnlineStatus() {
    const now = Date.now();
    contacts.forEach(c => {
        const lastPing = lastPingTimes[c.onion] || 0;
        const interval = pingIntervals[c.onion] || 30000;
        
        if (now - lastPing >= interval) {
            if (ws && ws.readyState === WebSocket.OPEN) {
                ws.send("CHECK_ONLINE:" + c.onion);
                lastPingTimes[c.onion] = now;
            }
        }
    });
}

setInterval(queryAllContactsOnlineStatus, 10000);

function selectPeer(onion, name) {
    activePeerOnion = onion;
    activeGroupId = null;
    chatHeader.textContent = "Chat with " + name;
    inputRow.style.display = "flex";
    renderContacts();
    if (typeof renderGroups === 'function') renderGroups();
    setStatus("Selected: " + name);
    updateCharCounter();
    messagesEl.innerHTML = "";
    if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send("HISTORY:" + onion);
    }
    
    setTimeout(() => {
        if (activePeerOnion !== onion) return;
        let cached = JSON.parse(localStorage.getItem("unsentMsgs") || "{}");
        if (cached[onion] && cached[onion].length > 0) {
            cached[onion].forEach(text => {
                appendMsg("You", text, true, "unacknowledged");
            });
        }
    }, 500);
}

manageCloseBtn.addEventListener("click", () => {
    contactModal.style.display = "none";
});

manageCopyBtn.addEventListener("click", () => {
    if (currentManagingOnion) {
        navigator.clipboard.writeText(currentManagingOnion).then(() => {
            const originalText = manageCopyBtn.textContent;
            manageCopyBtn.textContent = "✓ Copied";
            setStatus("Onion address copied to clipboard!");
            setTimeout(() => {
                manageCopyBtn.textContent = originalText;
            }, 1500);
        }).catch(err => {
            setStatus("Failed to copy address: " + err);
        });
    }
});

manageSaveBtn.addEventListener("click", () => {
    const newName = manageContactName.value.trim();
    if (!newName || !currentManagingOnion) return;
    setStatus("Renaming contact...");
    if (ws && ws.readyState === WebSocket.OPEN) ws.send(`SAVE:${newName}:${currentManagingOnion}`);
    contactModal.style.display = "none";
});

manageReconnectBtn.addEventListener("click", () => {
    if (currentManagingOnion) {
        setStatus("Initiating reconnect handshake for " + currentManagingOnion + "...");
        if (ws && ws.readyState === WebSocket.OPEN) ws.send(`DIAL:${currentManagingOnion}`);
        contactModal.style.display = "none";
    }
});

managePingBtn.addEventListener("click", () => {
    if (currentManagingOnion) {
        setStatus("Pinging online status for " + currentManagingOnion + "...");
        onlineStatuses[currentManagingOnion] = "checking";
        renderContacts();
        if (ws && ws.readyState === WebSocket.OPEN) ws.send("CHECK_ONLINE:" + currentManagingOnion);
        contactModal.style.display = "none";
    }
});

manageDeleteBtn.addEventListener("click", () => {
    if (currentManagingOnion) {
        if (confirm("Are you sure you want to delete this contact?")) {
            setStatus("Deleting contact...");
            if (ws && ws.readyState === WebSocket.OPEN) ws.send(`DELETE:${currentManagingOnion}`);
            contactModal.style.display = "none";
        }
    }
});

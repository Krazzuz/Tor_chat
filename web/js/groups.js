
function selectGroup(id, name) {
    activeGroupId = id;
    activePeerOnion = null;
    chatHeader.textContent = "Group Chat: " + name;
    inputRow.style.display = "flex";
    renderContacts();
    renderGroups();
    setStatus("Selected Group: " + name);
    updateCharCounter();
    messagesEl.innerHTML = "";
    if (ws && ws.readyState === WebSocket.OPEN) {
        ws.send("HISTORY:group_" + id);
    }
}

function renderGroups() {
    if (!groupsList) return;
    groupsList.innerHTML = "";
    groups.forEach(({ id, name, admin, member_count, members }) => {
        const li = document.createElement("li");
        if (id === activeGroupId) li.classList.add("active");
        
        const dot = document.createElement("span");
        dot.className = "contact-status-dot online"; // visual only
        dot.title = "Group";

        const nameSpan = document.createElement("span");
        nameSpan.className = "contact-name";
        nameSpan.textContent = name;

        const settingsBtn = document.createElement("button");
        settingsBtn.className = "contact-settings-btn";
        settingsBtn.title = "Manage Group";
        settingsBtn.innerHTML = `
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
                <circle cx="12" cy="12" r="3"></circle>
                <path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 0 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 0 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 0 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 0 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"></path>
            </svg>
        `;
        settingsBtn.addEventListener("click", (e) => {
            e.stopPropagation();
            openManageGroupModal(id, name, admin, member_count, members);
        });

        li.appendChild(dot);
        li.appendChild(nameSpan);
        li.appendChild(settingsBtn);

        li.addEventListener("click", () => selectGroup(id, name));
        groupsList.appendChild(li);
    });
}

let currentManagingGroupId = null;

function openManageGroupModal(id, name, admin, member_count, members) {
    currentManagingGroupId = id;
    manageGroupName.textContent = name;
    manageGroupId.textContent = id;
    
    manageGroupMembersList.innerHTML = "";
    if (members && members.length > 0) {
        members.forEach(member => {
            const li = document.createElement("li");
            const contact = findContact(member);
            if (contact) {
                li.textContent = `${contact.name} (${member.substring(0, 12)}...)`;
            } else if (member === myOnion) {
                li.textContent = "You (" + member.substring(0, 12) + "...)";
            } else {
                li.textContent = member;
            }
            if (member === admin) {
                li.textContent += " [Admin]";
                li.style.fontWeight = "bold";
            }
            manageGroupMembersList.appendChild(li);
        });
    } else {
        const li = document.createElement("li");
        li.textContent = "No members loaded";
        manageGroupMembersList.appendChild(li);
    }
    
    const isAdmin = (admin === myOnion);
    addMemberOnion.parentElement.style.display = isAdmin ? "flex" : "none";
    kickMemberOnion.parentElement.style.display = isAdmin ? "flex" : "none";
    
    groupModal.style.display = "flex";
}

createGroupBtn.addEventListener("click", () => {
    const name = prompt("Enter Group Name:");
    if (name && name.trim()) {
        ws.send("GROUP_CREATE:" + name.trim());
    }
});

addMemberBtn.addEventListener("click", () => {
    const onion = addMemberOnion.value.trim();
    if (onion && currentManagingGroupId) {
        ws.send("GROUP_ADD_MEMBER:" + currentManagingGroupId + ":" + onion);
        addMemberOnion.value = "";
        groupModal.style.display = "none";
        setStatus("Adding member to group...");
    }
});

kickMemberBtn.addEventListener("click", () => {
    const onion = kickMemberOnion.value.trim();
    if (onion && currentManagingGroupId) {
        if (confirm("Are you sure you want to kick " + onion + "?")) {
            ws.send("GROUP_KICK:" + currentManagingGroupId + ":" + onion);
            kickMemberOnion.value = "";
            groupModal.style.display = "none";
            setStatus("Kicking member...");
        }
    }
});

leaveGroupBtn.addEventListener("click", () => {
    if (currentManagingGroupId) {
        if (confirm("Are you sure you want to leave this group?")) {
            ws.send("GROUP_LEAVE:" + currentManagingGroupId);
            groupModal.style.display = "none";
            setStatus("Leaving group...");
        }
    }
});

groupCloseBtn.addEventListener("click", () => {
    groupModal.style.display = "none";
});

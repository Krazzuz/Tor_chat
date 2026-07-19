
function checkTor() {
    fetch("/hostname")
        .then(r => r.text())
        .then(h => {
            myOnion = h.trim();

            if (myOnion && myOnion.startsWith("BOOTSTRAP:")) {
                const pct = myOnion.split(":")[1];
                if (bootstrapPercent) {
                    bootstrapPercent.style.display = "block";
                    bootstrapPercent.textContent = pct + "%";
                }
                setTimeout(checkTor, 1000);
            } else if (myOnion && myOnion !== "not available") {
                hostnameDisplay.textContent = "Your address: " + myOnion;
                copyBtn.disabled = false;
                showQrBtn.disabled = false;
                pulseIndicator?.classList.add("active");

                if (bootstrapPercent) {
                    bootstrapPercent.style.display = "none";
                }
                startWs();
            } else {
                setTimeout(checkTor, 1000);
            }
        })
        .catch(() => {
            setTimeout(checkTor, 1000);
        });
}

function startWs() {
    ws = new WebSocket("ws://" + window.location.host, "chat");
    ws.onopen = handleWsOpen;
    ws.onmessage = handleWsMessage;
    ws.onclose = handleWsClose;
    ws.onerror = () => setStatus("WebSocket error.");
}

function handleWsOpen() {
    setStatus("Connected to local node.");
    mainEl.style.display = "flex";

    if (connectText) connectText.textContent = "Connected";
    startScreen.classList.add("connected");

    ws.send("LIST");
    ws.send("LIST_GROUPS");

    const cached = JSON.parse(
        localStorage.getItem("unsentMsgs") || "{}"
    );

    let hasCached = false;
    for (const onion in cached) {
        if (cached[onion] && cached[onion].length > 0) {
            hasCached = true;
            cached[onion].forEach(text => {
                ws.send("SEND:" + onion + ":" + text);
            });
        }
    }

    if (hasCached) {
        localStorage.removeItem("unsentMsgs");
    }
}

function handleWsClose() {
    setStatus("Connection closed.");
    mainEl.style.display = "none";
    startScreen.classList.remove("connected", "connecting");
    if (connectText) connectText.textContent = "Connect to Tor";
    connectBtn.disabled = false;
}

function handleWsMessage({ data }) {
        if (data.startsWith("DIAL_REQUEST:")) {
            const onion = data.slice(13).trim();
            pendingOnion = onion;
            modalOnionAddress.textContent = onion;
            const known = findContact(onion);
            if (known) {
                modalContactName.value = known.name;
            } else {
                modalContactName.value = "";
            }
            incomingModal.style.display = "flex";
            modalContactName.focus();
            setStatus("Incoming chat request from " + (known ? known.name : "new peer"));

            const notifTitle = "Incoming Chat Request";
            const notifBody = known 
                ? `Connection request from ${known.name} (${onion})` 
                : `Connection request from new peer: ${onion}`;
            showNotification(notifTitle, {
                body: notifBody,
                tag: "dial_request_" + onion,
                requireInteraction: true
            }, onion);

        } else if (data.startsWith("HANDSHAKE_COMPLETE:")) {
            const rest = data.slice(19).trim();
            const colon = rest.indexOf(":");
            if (colon >= 0) {
                const onion = rest.slice(0, colon);
                const name = rest.slice(colon + 1);

                const existing = findContact(onion);
                if (existing) {
                    renderContacts();
                    selectPeer(onion, existing.name);
                    setStatus("Secure connection established with " + existing.name);
                } else if (name && name !== onion) {
                    contacts.push({ name, onion });
                    renderContacts();
                    selectPeer(onion, name);
                    setStatus("Secure connection established with " + name);
                } else {
                    pendingOnion = onion;
                    saveSection.style.display = "flex";
                    peerNameInput.focus();
                    selectPeer(onion, onion.slice(0, 12) + "…");
                    setStatus("Secure connection established! Save contact?");
                }

                ws.send("LIST");
            }

        } else if (data.startsWith("REJECTED:")) {
            const onion = data.slice(9).trim();
            setStatus("Connection request was rejected by peer.");
            if (activePeerOnion === onion) {
                activePeerOnion = null;
                chatHeader.textContent = "Select or dial a contact to start chatting";
                inputRow.style.display = "none";
            }

        } else if (data.startsWith("DIALING_PENDING:")) {
            const onion = data.slice(16).trim();
            setStatus("Dialing succeeded. Waiting for peer to accept...");

        } else if (data.startsWith("CONNECTED:")) {
            pendingOnion = data.slice(10).trim();
            const known = findContact(pendingOnion);
            if (known) {
                selectPeer(known.onion, known.name);
                setStatus("Reconnected to " + known.name);
            } else {
                saveSection.style.display = "flex";
                peerNameInput.focus();
                setStatus("Connected! Save this peer?");
            }

        } else if (data.startsWith("SAVED:")) {
            if (pendingOnion && pendingContactName) {
                const existing = findContact(pendingOnion);
                if (existing) {
                    existing.name = pendingContactName;
                } else {
                    contacts.push({
                        name: pendingContactName,
                        onion: pendingOnion
                    });
                }
                const savedOnion = pendingOnion;
                const savedName = pendingContactName;
                peerOnionInput.value = "";
                peerNameInput.value = "";
                saveSection.style.display = "none";
                pendingOnion = null;
                pendingContactName = null;
                renderContacts();
                selectPeer(savedOnion, savedName);
            } else {
                ws.send("LIST");
            }
            setStatus("Contact saved.");

        } else if (data.startsWith("DELETED:")) {
            const onion = data.slice(8).trim();
            if (activePeerOnion === onion) {
                activePeerOnion = null;
                chatHeader.textContent = "Select or dial a contact to start chatting";
                inputRow.style.display = "none";
                messagesEl.innerHTML = "";
            }
            ws.send("LIST");
            setStatus("Contact deleted.");
        } else if (data.startsWith("SENT:ok:")) {
            const text = data.slice(8);
            const msgs = Array.from(messagesEl.querySelectorAll(".msg.outgoing.unacknowledged, .msg.outgoing.failed"));
            const msg = msgs.find(m => m.dataset.text === text);
            if (msg) {
                msg.classList.remove("unacknowledged");
                msg.classList.remove("failed");
            }

        } else if (data.startsWith("SENT_FILE:ok")) {
            setStatus("File sent successfully.");

        } else if (data.startsWith("RECV:")) {
            const rest = data.slice(5);
            const colon = rest.indexOf(":");
            if (colon >= 0) {
                const sender = rest.slice(0, colon);
                const text   = rest.slice(colon + 1);
                
                if (text.startsWith("__TTT__: ") || text.startsWith("__TTT__:! ") || text.startsWith("__TTT__:")) {
                    if (typeof handleTttMessage === 'function') {
                        let senderOnion = contacts.find(c => c.name === sender)?.onion || sender;
                        handleTttMessage(senderOnion, text);
                    }
                } else {
                    appendMsg(sender, text, false);
                    setStatus("Message from " + sender);

                    const activeContact = findContact(activePeerOnion);
                    const isActiveSender = (activePeerOnion === sender) || (activeContact && activeContact.name === sender);
                    const isTabFocused = document.hasFocus() && !document.hidden;

                    if (!isTabFocused || !isActiveSender) {
                        showNotification(`New message from ${sender}`, {
                            body: text.length > 100 ? text.slice(0, 97) + "..." : text,
                            tag: "msg_" + sender,
                            renotify: true
                        }, sender);
                    }
                }
            }

        } else if (data.startsWith("RECV_FILE:")) {
            const parts = data.split(":");
            if (parts.length >= 4) {
                const sender = parts[1];
                const filename = parts[2];
                const size = parts[3];
                appendFileMsg(sender, filename, size, false);
                setStatus("File received from " + sender);

                const activeContact = findContact(activePeerOnion);
                const isActiveSender = (activePeerOnion === sender) || (activeContact && activeContact.name === sender);
                const isTabFocused = document.hasFocus() && !document.hidden;

                if (!isTabFocused || !isActiveSender) {
                    const mb = (size / 1024 / 1024).toFixed(2);
                    showNotification(`File received from ${sender}`, {
                        body: `${filename} (${mb} MB)`,
                        tag: "file_" + sender,
                        renotify: true
                    }, sender);
                }
            }
        } else if (data.startsWith("HISTORY_RECV:")) {
            const rest = data.slice(13);
            const colon = rest.indexOf(":");
            if (colon >= 0) {
                const sender = rest.slice(0, colon);
                const text   = rest.slice(colon + 1);
                if (!text.startsWith("__TTT__: ") && !text.startsWith("__TTT__:! ") && !text.startsWith("__TTT__:")) {
                    appendMsg(sender, text, false);
                }
            }
        } else if (data.startsWith("HISTORY_SENT:")) {
            const rest = data.slice(13);
            const colon = rest.indexOf(":");
            if (colon >= 0) {
                const sender = rest.slice(0, colon);
                const text   = rest.slice(colon + 1);
                if (!text.startsWith("__TTT__: ") && !text.startsWith("__TTT__:! ") && !text.startsWith("__TTT__:")) {
                    appendMsg(sender, text, true);
                }
            }
        } else if (data.startsWith("HISTORY_FAILED:")) {
            const rest = data.slice(15);
            const colon = rest.indexOf(":");
            if (colon >= 0) {
                const sender = rest.slice(0, colon);
                const text   = rest.slice(colon + 1);
                if (!text.startsWith("__TTT__: ") && !text.startsWith("__TTT__:! ") && !text.startsWith("__TTT__:")) {
                    appendMsg(sender, text, true, "failed");
                }
            }
        } else if (data.startsWith("HISTORY_RECV_FILE:")) {
            const parts = data.split(":");
            if (parts.length >= 4) {
                const sender = parts[1];
                const filename = parts[2];
                const size = parts[3];
                appendFileMsg(sender, filename, size, false);
            }
        } else if (data.startsWith("HISTORY_SENT_FILE:")) {
            const parts = data.split(":");
            if (parts.length >= 4) {
                const sender = parts[1];
                const filename = parts[2];
                const size = parts[3];
                appendFileMsg(sender, filename, size, true);
            }
        } else if (data.startsWith("GROUPS:")) {
            try {
                const arr = JSON.parse(data.slice(7));
                groups.length = 0;
                arr.forEach(g => groups.push(g));
                if (typeof renderGroups === 'function') renderGroups();
            } catch (e) { /* ignore */ }
        } else if (data.startsWith("GROUP_CREATED:")) {
            const parts = data.slice(14).split(":");
            if (parts.length >= 2) {
                const id = parts[0];
                const name = parts.slice(1).join(":");
                setStatus("Group created: " + name);
                ws.send("LIST_GROUPS");
                if (typeof selectGroup === 'function') selectGroup(id, name);
            }
        } else if (data.startsWith("GROUP_MEMBER_ADDED:ok") || data.startsWith("GROUP_MEMBER_LEFT:") || data.startsWith("GROUP_MEMBER_KICKED:")) {
            setStatus("Group membership updated.");
            ws.send("LIST_GROUPS");
        } else if (data.startsWith("GROUP_LEFT:")) {
            const id = data.slice(11);
            if (activeGroupId === id) {
                activeGroupId = null;
                chatHeader.textContent = "Select a contact or group to start chatting";
                inputRow.style.display = "none";
                messagesEl.innerHTML = "";
            }
            ws.send("LIST_GROUPS");
            setStatus("Left group.");
        } else if (data.startsWith("GROUP_SENT:ok:")) {
            const parts = data.slice(14).split(":");
            const id = parts[0];
            const text = parts.slice(1).join(":");
            if (activeGroupId === id) {
                const msgs = Array.from(messagesEl.querySelectorAll(".msg.outgoing.unacknowledged, .msg.outgoing.failed"));
                const msg = msgs.find(m => m.dataset.text === text);
                if (msg) {
                    msg.classList.remove("unacknowledged");
                    msg.classList.remove("failed");
                }
            }
        } else if (data.startsWith("RECV_GROUP:")) {
            const parts = data.slice(11).split(":");
            if (parts.length >= 3) {
                const id = parts[0];
                const sender = parts[1];
                const text = parts.slice(2).join(":");
                const group = groups.find(g => g.id === id);
                if (activeGroupId === id) {
                    appendMsg(sender, text, false);
                    setStatus("Group message from " + sender);
                } else {
                    const gname = group ? group.name : id;
                    showNotification(`New message in ${gname}`, {
                        body: `${sender}: ${text.length > 100 ? text.slice(0, 97) + "..." : text}`,
                        tag: "group_msg_" + id,
                        renotify: true
                    }, sender);
                }
            }
        } else if (data.startsWith("FILE_START_ACK")) {
            sendFileChunk();
        } else if (data.startsWith("FILE_CHUNK_ACK:")) {
            sendFileChunk();
        } else if (data.startsWith("PEERS:")) {
            try {
                const arr = JSON.parse(data.slice(6));
                contacts.length = 0;
                arr.forEach(p => contacts.push(p));
                renderContacts();
                queryAllContactsOnlineStatus();
            } catch (e) { /* ignore */ }

        } else if (data.startsWith("ONLINE_STATUS:")) {
            const rest = data.slice(14);
            const colon = rest.indexOf(":");
            if (colon >= 0) {
                const onion = rest.slice(0, colon);
                const isOnline = rest.slice(colon + 1) === "1";
                onlineStatuses[onion] = isOnline ? "online" : "offline";
                
                if (isOnline) {
                    pingIntervals[onion] = 30000;
                } else {
                    const currentInterval = pingIntervals[onion] || 30000;
                    if (currentInterval === 30000) {
                        pingIntervals[onion] = 60000;
                    } else {
                        pingIntervals[onion] = 120000;
                    }
                }

                renderContacts();
                
                const contact = contacts.find(c => c.onion === onion);
                const name = contact ? contact.name : onion;
                setStatus(name + " is " + (isOnline ? "online" : "offline"));
            }

        } else if (data.startsWith("ERROR:send failed:")) {
            const text = data.slice(18);
            const msgs = Array.from(messagesEl.querySelectorAll(".msg.outgoing.unacknowledged"));
            const msg = msgs.find(m => m.dataset.text === text);
            if (msg) {
                msg.classList.remove("unacknowledged");
                msg.classList.add("failed");
            }
            setStatus("Failed to send message. Will be sent automatically when peer is online.");
        } else if (data.startsWith("ERROR:")) {
            setStatus(data);

        } else if (data.startsWith("INCOMING:")) {
            setStatus(data);
        }
}


connectBtn.addEventListener("click", () => {
    connectBtn.disabled = true;
    if (connectText) connectText.textContent = "Connecting to Tor…";
    startScreen.classList.add("connecting");
    setStatus("Bootstrapping Tor...");
    checkTor();
});

modalAcceptBtn.onclick = () => {
    if (!pendingOnion) return;
    const name = modalContactName.value.trim();
    ws.send("ACCEPT:" + pendingOnion + ":" + name);
    incomingModal.style.display = "none";
    setStatus("Accepting connection...");
};

modalRejectBtn.onclick = () => {
    if (!pendingOnion) return;
    ws.send("REJECT:" + pendingOnion);
    incomingModal.style.display = "none";
    setStatus("Rejecting connection...");
};

dialBtn.addEventListener("click", () => {
    const onion = peerOnionInput.value.trim();
    if (!onion) return;
    saveSection.style.display = "none";
    setStatus("Dialing " + onion + " …");
    ws.send("DIAL:" + onion);
});

savePeerBtn.addEventListener("click", () => {
    const name = peerNameInput.value.trim();
    if (!name || !pendingOnion)
        return;
    pendingContactName = name;
    setStatus("Saving contact …");
    ws.send("SAVE:" + name + ":" + pendingOnion);
});

skipSaveBtn.addEventListener("click", () => {
    if (pendingOnion) selectPeer(pendingOnion, pendingOnion.slice(0, 12) + "…");
    saveSection.style.display = "none";
    peerOnionInput.value = "";
    pendingOnion = null;
});

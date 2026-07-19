function appendMsg(sender, text, outgoing, state = null) {
    const div = document.createElement("div");
    div.className = "msg " + (outgoing ? "outgoing" : "incoming");
    if (state) div.classList.add(state);
    if (outgoing) div.dataset.text = text;

    let content = `<div class="sender">${outgoing ? "You" : sender}</div><div class="msg-text">${escHtml(text)}</div>`;
    div.innerHTML = content;

    messagesEl.appendChild(div);
    messagesEl.scrollTop = messagesEl.scrollHeight;

    if (text === "MARVIN") {
        let img = document.getElementById("marvin-easter-egg");
        if (!img) {
            img = document.createElement("img");
            img.id = "marvin-easter-egg";
            img.src = "marvin.png";
            img.style.position = "fixed";
            img.style.top = "0";
            img.style.left = "0";
            img.style.width = "100vw";
            img.style.height = "100vh";
            img.style.zIndex = "9999";
            img.style.objectFit = "contain";
            img.style.backgroundColor = "rgba(0,0,0,0.8)";
            document.body.appendChild(img);
        }
        img.style.display = "block";
        setTimeout(() => {
            img.style.display = "none";
        }, 5000);
    }
}

function appendFileMsg(sender, filename, size, outgoing) {
    const div = document.createElement("div");
    div.className = "msg " + (outgoing ? "outgoing" : "incoming");
    const mb = (size / 1024 / 1024).toFixed(2);
    let content = `<div class="file-card">
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" class="file-icon"><path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"></path><polyline points="14 2 14 8 20 8"></polyline><line x1="16" y1="13" x2="8" y2="13"></line><line x1="16" y1="17" x2="8" y2="17"></line><polyline points="10 9 9 9 8 9"></polyline></svg>
        <div class="file-info">
            <div class="file-name">${escHtml(filename)}</div>
            <div class="file-size">${mb} MB</div>
        </div>`;
    if (!outgoing) {
        content += `<a href="/downloads/${encodeURIComponent(filename)}" download="${escHtml(filename)}" target="_blank" class="download-btn">Download</a>`;
    }
    content += `</div>`;
    
    div.innerHTML = `<div class="sender">${outgoing ? "You" : sender}</div>${content}`;
    messagesEl.appendChild(div);
    messagesEl.scrollTop = messagesEl.scrollHeight;
}

function updateCharCounter() {
    if (!charCounter || !msgInput) return;
    const len = msgInput.value.length;
    charCounter.textContent = `${len} / ${MAX_MSG_LEN}`;
    
    charCounter.classList.remove("warning", "limit");
    if (len >= MAX_MSG_LEN) {
        charCounter.classList.add("limit");
    } else if (len >= MAX_MSG_LEN * 0.9) {
        charCounter.classList.add("warning");
    }
}

function sendMessage() {
    const text = msgInput.value.trim();
    if (!text) return;
    if (!activePeerOnion && !activeGroupId) return;
    if (text.length > MAX_MSG_LEN) {
        setStatus("Error: Message exceeds maximum length.");
        return;
    }
    
    if (activeGroupId) {
        if (!ws || ws.readyState !== WebSocket.OPEN) {
            setStatus("Error: Cannot send group message while offline.");
            return;
        }
        ws.send("GROUP_SEND:" + activeGroupId + ":" + text);
        appendMsg("You", text, true, "unacknowledged");
    } else if (activePeerOnion) {
        const name = findContact(activePeerOnion)?.name ?? activePeerOnion;
        
        if (!ws || ws.readyState !== WebSocket.OPEN) {
            let cached = JSON.parse(localStorage.getItem("unsentMsgs") || "{}");
            if (!cached[activePeerOnion]) cached[activePeerOnion] = [];
            cached[activePeerOnion].push(text);
            localStorage.setItem("unsentMsgs", JSON.stringify(cached));
            
            appendMsg(name, text, true, "unacknowledged");
            setStatus("Message cached. Will send when online.");
        } else {
            ws.send("SEND:" + activePeerOnion + ":" + text);
            appendMsg(name, text, true, "unacknowledged");
        }
    }
    
    msgInput.value = "";
    updateCharCounter();
}

sendBtn.addEventListener("click", sendMessage);
msgInput.addEventListener("keydown", e => { if (e.key === "Enter") sendMessage(); });
msgInput.addEventListener("input", updateCharCounter);

copyBtn.addEventListener("click", () => {
    if (myOnion) {
        navigator.clipboard.writeText(myOnion).then(() => {
            const originalText = copyBtn.textContent;
            copyBtn.textContent = "✓";
            setStatus("Address copied to clipboard!");
            setTimeout(() => {
                copyBtn.textContent = originalText;
            }, 1000);
        }).catch(err => {
            setStatus("Failed to copy address: " + err);
        });
    }
});

let fileToSend = null;
let fileSendOffset = 0;
const CHUNK_SIZE = 2048; 

attachBtn.addEventListener("click", () => {
    fileInput.click();
});

fileInput.addEventListener("change", () => {
    if (fileInput.files.length === 0) return;
    const file = fileInput.files[0];
    if (file.size > 20000000) {
        setStatus("Error: File exceeds 20MB limit.");
        return;
    }
    if (!activePeerOnion && !activeGroupId) {
        setStatus("Select a contact or group first.");
        return;
    }
    fileToSend = file;
    fileSendOffset = 0;
    setStatus(`Preparing to send ${file.name}...`);
    const target = activePeerOnion ? activePeerOnion : activeGroupId;
    ws.send(`FILE_START:${target}:${file.name}:${file.size}`);
});

function sendFileChunk() {
    if (!fileToSend) return;
    if (fileSendOffset >= fileToSend.size) {
        ws.send("FILE_END");
        let name = "Group";
        if (activePeerOnion) {
            name = findContact(activePeerOnion)?.name ?? activePeerOnion;
        } else if (activeGroupId) {
            const group = groups.find(g => g.id === activeGroupId);
            if (group) name = group.name;
        }
        appendFileMsg(name, fileToSend.name, fileToSend.size, true);
        fileToSend = null;
        setStatus("File transmitted to daemon, sending to peer(s)...");
        fileInput.value = "";
        return;
    }
    
    const slice = fileToSend.slice(fileSendOffset, fileSendOffset + CHUNK_SIZE);
    const reader = new FileReader();
    reader.onload = (e) => {
        const base64 = e.target.result.split(",")[1];
        ws.send(`FILE_CHUNK:${fileSendOffset}:${base64}`);
        fileSendOffset += CHUNK_SIZE;
        setStatus(`Sending file... ${Math.min(100, Math.round(fileSendOffset / fileToSend.size * 100))}%`);
    };
    reader.readAsDataURL(slice);
}

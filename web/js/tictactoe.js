// web/js/tictactoe.js

const TTT_PREFIX = "__TTT__:";

let tttState = {
    active: false,
    peer: null,
    role: null, // 'X' or 'O'
    board: ["", "", "", "", "", "", "", "", ""],
    turn: null, // 'X' or 'O'
    modal: null
};

document.addEventListener("DOMContentLoaded", () => {
    const tttBtn = document.getElementById("ttt-btn");
    if (tttBtn) {
        tttBtn.addEventListener("click", () => {
            if (!activePeerOnion) {
                setStatus("Select a contact to invite them to Tic Tac Toe.");
                return;
            }
            if (tttState.active) {
                setStatus("You are already playing Tic Tac Toe.");
                return;
            }
            
            // Initiate game
            const role = Math.random() < 0.5 ? 'X' : 'O';
            const firstTurn = Math.random() < 0.5 ? 'X' : 'O';
            const peerRole = role === 'X' ? 'O' : 'X';
            
            tttState.active = true;
            tttState.peer = activePeerOnion;
            tttState.role = role;
            tttState.turn = firstTurn;
            tttState.board = ["", "", "", "", "", "", "", "", ""];
            
            openTttWindow();
            sendTttMessage(`INVITE:${peerRole}:${firstTurn}`);
            setStatus("Invited peer to Tic Tac Toe.");
        });
    }
});

function sendTttMessage(payload) {
    if (ws && ws.readyState === WebSocket.OPEN && tttState.peer) {
        ws.send(`SEND:${tttState.peer}:${TTT_PREFIX}${payload}`);
    }
}

function handleTttMessage(sender, text) {
    const payload = text.substring(TTT_PREFIX.length);
    const parts = payload.split(":");
    const cmd = parts[0];

    if (cmd === "INVITE") {
        if (tttState.active) {
            // Already in a game, reject
            if (ws && ws.readyState === WebSocket.OPEN) {
                ws.send(`SEND:${sender}:${TTT_PREFIX}REJECT`);
            }
            return;
        }
        
        const myRole = parts[1];
        const firstTurn = parts[2];
        const peerName = findContact(sender)?.name || sender;
        
        // Show incoming invitation
        if (confirm(`Incoming Tic Tac Toe invitation from ${peerName}. Accept?`)) {
            tttState.active = true;
            tttState.peer = sender;
            tttState.role = myRole;
            tttState.turn = firstTurn;
            tttState.board = ["", "", "", "", "", "", "", "", ""];
            openTttWindow();
            sendTttMessage("ACCEPT");
        } else {
            if (ws && ws.readyState === WebSocket.OPEN) {
                ws.send(`SEND:${sender}:${TTT_PREFIX}REJECT`);
            }
        }
    } else if (cmd === "ACCEPT") {
        if (tttState.active && tttState.peer === sender) {
            const peerName = findContact(sender)?.name || sender;
            setStatus(`${peerName} accepted your invitation!`);
            renderTttBoard();
        }
    } else if (cmd === "REJECT") {
        if (tttState.active && tttState.peer === sender) {
            const peerName = findContact(sender)?.name || sender;
            setStatus(`${peerName} rejected your invitation.`);
            closeTttWindow(false);
        }
    } else if (cmd === "MOVE") {
        if (tttState.active && tttState.peer === sender) {
            const index = parseInt(parts[1], 10);
            const moveRole = parts[2];
            
            if (tttState.board[index] === "") {
                tttState.board[index] = moveRole;
                tttState.turn = moveRole === 'X' ? 'O' : 'X';
                renderTttBoard();
                checkTttWinner();
            }
        }
    } else if (cmd === "CLOSE") {
        if (tttState.active && tttState.peer === sender) {
            const peerName = findContact(sender)?.name || sender;
            setStatus(`${peerName} left the Tic Tac Toe game.`);
            closeTttWindow(false);
        }
    }
}

function openTttWindow() {
    if (tttState.modal) return;

    tttState.modal = document.createElement("div");
    tttState.modal.className = "modal-overlay";
    
    const content = document.createElement("div");
    content.className = "modal-content";
    content.style.maxWidth = "350px";
    content.style.textAlign = "center";

    const header = document.createElement("div");
    header.className = "modal-header";
    header.style.justifyContent = "center";
    
    const title = document.createElement("h3");
    title.textContent = "Tic Tac Toe";
    header.appendChild(title);
    content.appendChild(header);

    const statusDisplay = document.createElement("div");
    statusDisplay.id = "ttt-status";
    statusDisplay.className = "modal-desc";
    statusDisplay.style.fontSize = "16px";
    statusDisplay.style.fontWeight = "bold";
    statusDisplay.style.color = "var(--text-primary)";
    content.appendChild(statusDisplay);

    const board = document.createElement("div");
    board.id = "ttt-board";
    board.style.display = "grid";
    board.style.gridTemplateColumns = "repeat(3, 1fr)";
    board.style.gridTemplateRows = "repeat(3, 1fr)";
    board.style.gap = "8px";
    board.style.margin = "20px auto";
    board.style.width = "220px";
    board.style.height = "220px";

    for (let i = 0; i < 9; i++) {
        const cell = document.createElement("div");
        cell.className = "ttt-cell";
        cell.style.backgroundColor = "var(--bg-lighter)";
        cell.style.border = "1px solid var(--border-glass)";
        cell.style.display = "flex";
        cell.style.justifyContent = "center";
        cell.style.alignItems = "center";
        cell.style.fontSize = "50px";
        cell.style.fontWeight = "bold";
        cell.style.cursor = "pointer";
        cell.style.borderRadius = "8px";
        cell.style.transition = "all 0.2s ease";
        cell.style.boxSizing = "border-box";
        cell.style.overflow = "hidden";
        cell.style.lineHeight = "1";
        
        cell.addEventListener("mouseenter", () => {
            if (tttState.board[i] === "" && tttState.turn === tttState.role) {
                cell.style.backgroundColor = "rgba(255, 255, 255, 0.1)";
            }
        });
        cell.addEventListener("mouseleave", () => {
            cell.style.backgroundColor = "var(--bg-lighter)";
        });

        cell.dataset.index = i;
        cell.addEventListener("click", () => handleCellClick(i));
        board.appendChild(cell);
    }
    content.appendChild(board);

    const footer = document.createElement("div");
    footer.className = "modal-footer";
    footer.style.justifyContent = "center";

    const closeBtn = document.createElement("button");
    closeBtn.textContent = "Close Game";
    closeBtn.className = "action-btn danger";
    closeBtn.addEventListener("click", () => {
        closeTttWindow(true);
    });
    footer.appendChild(closeBtn);
    content.appendChild(footer);

    tttState.modal.appendChild(content);
    document.body.appendChild(tttState.modal);

    renderTttBoard();
}

function handleCellClick(index) {
    if (!tttState.active) return;
    if (tttState.turn !== tttState.role) return;
    if (tttState.board[index] !== "") return;

    tttState.board[index] = tttState.role;
    tttState.turn = tttState.role === 'X' ? 'O' : 'X';
    renderTttBoard();
    
    sendTttMessage(`MOVE:${index}:${tttState.role}`);
    
    checkTttWinner();
}

function renderTttBoard() {
    if (!tttState.modal) return;
    
    const statusDisplay = tttState.modal.querySelector("#ttt-status");
    if (statusDisplay) {
        if (tttState.turn === tttState.role) {
            statusDisplay.textContent = `Your turn (${tttState.role})`;
            statusDisplay.style.color = "var(--color-primary)";
        } else {
            statusDisplay.textContent = `Waiting for peer (${tttState.role === 'X' ? 'O' : 'X'})`;
            statusDisplay.style.color = "var(--text-secondary)";
        }
    }

    const cells = tttState.modal.querySelectorAll(".ttt-cell");
    cells.forEach((cell, i) => {
        cell.textContent = tttState.board[i];
        if (tttState.board[i] === 'X') {
            cell.style.color = "#ff6b6b";
        } else if (tttState.board[i] === 'O') {
            cell.style.color = "#4dabf7";
        } else {
            cell.style.color = "transparent";
        }
    });
}

function checkTttWinner() {
    const lines = [
        [0, 1, 2], [3, 4, 5], [6, 7, 8], // rows
        [0, 3, 6], [1, 4, 7], [2, 5, 8], // cols
        [0, 4, 8], [2, 4, 6]             // diagonals
    ];

    let winner = null;
    for (const line of lines) {
        const [a, b, c] = line;
        if (tttState.board[a] && tttState.board[a] === tttState.board[b] && tttState.board[a] === tttState.board[c]) {
            winner = tttState.board[a];
            break;
        }
    }

    if (winner) {
        setTimeout(() => {
            alert(winner === tttState.role ? "You won!" : "You lost!");
            closeTttWindow(false); // Both sides compute this, no need to send CLOSE
        }, 100);
    } else if (!tttState.board.includes("")) {
        setTimeout(() => {
            alert("It's a draw!");
            closeTttWindow(false);
        }, 100);
    }
}

function closeTttWindow(notifyPeer) {
    if (notifyPeer && tttState.active && tttState.peer) {
        sendTttMessage("CLOSE");
    }
    
    if (tttState.modal) {
        tttState.modal.remove();
        tttState.modal = null;
    }
    
    tttState.active = false;
    tttState.peer = null;
    tttState.role = null;
    tttState.turn = null;
    tttState.board = ["", "", "", "", "", "", "", "", ""];
}

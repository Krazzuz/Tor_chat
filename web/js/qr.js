
showQrBtn.addEventListener("click", () => {
    if (!myOnion || myOnion === "not available") return;
    
    qrcodeDiv.innerHTML = "";
    
    new QRCode(qrcodeDiv, {
        text: myOnion,
        width: 160,
        height: 160,
        colorDark : "#0a0b10",
        colorLight : "#ffffff",
        correctLevel : QRCode.CorrectLevel.M
    });
    
    qrOnionText.textContent = myOnion;
    qrModal.style.display = "flex";
});

qrcodeContainer.addEventListener("click", () => {
    qrcodeContainer.classList.toggle("zoomed");
});

qrCloseBtn.addEventListener("click", () => {
    qrModal.style.display = "none";
    qrcodeContainer.classList.remove("zoomed");
});

window.addEventListener("click", (e) => {
    if (e.target === qrModal) {
        qrModal.style.display = "none";
        qrcodeContainer.classList.remove("zoomed");
    }
    if (e.target === scanModal) {
        closeScanModal();
    }
    if (e.target === contactModal) {
        contactModal.style.display = "none";
    }
    if (groupModal && e.target === groupModal) {
        groupModal.style.display = "none";
    }
});

scanQrBtn.addEventListener("click", () => {
    scanModal.style.display = "flex";
    switchScanTab("camera");
});

scanCloseBtn.addEventListener("click", closeScanModal);

function closeScanModal() {
    scanModal.style.display = "none";
    stopCameraScan();
}

function switchScanTab(tab) {
    if (tab === "camera") {
        tabCameraBtn.classList.add("active");
        tabFileBtn.classList.remove("active");
        cameraArea.style.display = "flex";
        fileArea.style.display = "none";
        startCameraScan();
    } else {
        tabCameraBtn.classList.remove("active");
        tabFileBtn.classList.add("active");
        cameraArea.style.display = "none";
        fileArea.style.display = "flex";
        
        qrFileInput.value = "";
        fileScanError.style.display = "none";
        
        stopCameraScan();
    }
}

tabCameraBtn.addEventListener("click", () => switchScanTab("camera"));
tabFileBtn.addEventListener("click", () => switchScanTab("file"));

function getValidOnionAddress(text) {
    if (!text) return null;
    let clean = text.trim().toLowerCase();
    clean = clean.replace(/^(https?:\/\/)/i, "");
    clean = clean.split("/")[0];
    clean = clean.split(":")[0];
    
    const v2Regex = /^[a-z2-7]{16}\.onion$/;
    const v3Regex = /^[a-z2-7]{56}\.onion$/;
    
    if (v2Regex.test(clean) || v3Regex.test(clean)) {
        return clean;
    }
    return null;
}

function handleScannedQr(decodedText, isFromFile) {
    const scannedText = decodedText.trim();
    const onion = getValidOnionAddress(scannedText);
    if (onion) {
        peerOnionInput.value = onion;
        saveSection.style.display = "none";
        setStatus("Dialing " + onion + " …");
        if (ws && ws.readyState === WebSocket.OPEN) {
            ws.send("DIAL:" + onion);
        } else {
            setStatus("Websocket not connected. Onion address: " + onion);
        }
    } else {
        peerOnionInput.value = scannedText;
        setStatus("Scanned address: " + scannedText);
    }
    closeScanModal();
}

let isScanning = false;

function startCameraScan() {
    cameraStatus.textContent = "Requesting camera access...";
    if (!html5QrCode) {
        html5QrCode = new Html5Qrcode("interactive-reader");
    }
    
    const startScanningWithConstraints = (constraints) => {
        return html5QrCode.start(
            constraints,
            {
                fps: 10,
                qrbox: (width, height) => {
                    const minDim = Math.min(width, height);
                    const size = Math.floor(minDim * 0.65);
                    return { width: size, height: size };
                }
            },
            (decodedText) => {
                handleScannedQr(decodedText, false);
            },
            (errorMessage) => {
            }
        );
    };

    stopCameraScan().then(() => {
        setTimeout(() => {
            if (scanModal.style.display !== "flex") return;
            
            startScanningWithConstraints({ facingMode: "environment" })
                .then(() => {
                    isScanning = true;
                    cameraStatus.textContent = "Camera active. Align the QR code inside the box.";
                })
                .catch(err => {
                    console.warn("Rear camera start failed, trying user camera (webcam)...", err);
                    
                    if (scanModal.style.display !== "flex") return;
                    
                    startScanningWithConstraints({ facingMode: "user" })
                        .then(() => {
                            isScanning = true;
                            cameraStatus.textContent = "Webcam active. Align the QR code inside the box.";
                        })
                        .catch(err2 => {
                            console.warn("User camera start failed, trying any available camera...", err2);
                            
                            if (scanModal.style.display !== "flex") return;
                            
                            startScanningWithConstraints({})
                                .then(() => {
                                    isScanning = true;
                                    cameraStatus.textContent = "Camera active. Align the QR code inside the box.";
                                })
                                .catch(err3 => {
                                    isScanning = false;
                                    cameraStatus.textContent = "Unable to access camera. Please upload an image instead.";
                                    console.error("All camera initialization attempts failed:", err3);
                                });
                        });
                });
        }, 150);
    });
}

function stopCameraScan() {
    if (html5QrCode && isScanning) {
        return html5QrCode.stop()
            .then(() => {
                isScanning = false;
            })
            .catch(err => {
                console.warn("Failed to stop scanner cleanly:", err);
                isScanning = false;
            });
    }
    return Promise.resolve();
}

qrFileInput.addEventListener("change", (e) => {
    if (e.target.files.length === 0) return;
    const file = e.target.files[0];
    fileScanError.style.display = "none";
    
    if (!html5QrCode) {
        html5QrCode = new Html5Qrcode("interactive-reader");
    }
    
    stopCameraScan().then(() => {
        html5QrCode.scanFile(file, false)
            .then(decodedText => {
                handleScannedQr(decodedText, true);
            })
            .catch(err => {
                console.error("File scanning error: ", err);
                fileScanError.textContent = "Could not find a QR Code in this image. Try another.";
                fileScanError.style.display = "block";
            });
    });
});

const dropZone = document.querySelector(".drop-zone");
if (dropZone) {
    dropZone.addEventListener("dragover", (e) => {
        e.preventDefault();
        dropZone.style.borderColor = "var(--color-primary)";
        dropZone.style.background = "rgba(16, 185, 129, 0.05)";
    });
    
    ["dragleave", "dragend", "drop"].forEach(type => {
        dropZone.addEventListener(type, () => {
            dropZone.style.borderColor = "";
            dropZone.style.background = "";
        });
    });
    
    dropZone.addEventListener("drop", (e) => {
        e.preventDefault();
        if (e.dataTransfer.files.length > 0) {
            qrFileInput.files = e.dataTransfer.files;
            const event = new Event("change");
            qrFileInput.dispatchEvent(event);
        }
    });
}
